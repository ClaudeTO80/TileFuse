#include "tilefuse/tile_renderer.hpp"
#include "tilefuse/geometry.hpp"
#include "tilefuse/tile_plan.hpp"
#include "render_common.hpp"
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <string>
#include <stdexcept>

namespace tf {
using namespace detail;
namespace {

cv::Matx33d translation(double x, double y) { return {1, 0, x, 0, 1, y, 0, 0, 1}; }

// Decoded BGRA8 sources kept under a byte budget; least recently used entries are evicted first.
class SourceCache {
public:
    explicit SourceCache(std::uint64_t budget) : budget_(budget) {}

    // Returns the decoded source, or nullptr with error set. The pointer is valid until the next call.
    const cv::Mat* get(const PanoramaImage& layer, std::string& error) {
        auto it = entries_.find(layer.sourceUri);
        if (it == entries_.end()) {
            cv::Mat source = cv::imread(layer.sourceUri, cv::IMREAD_UNCHANGED);
            if (source.empty()) { error = "Cannot read image: " + layer.sourceUri; return nullptr; }
            cv::Mat bgra = toBgra(source);
            if (bgra.empty()) { error = "Unsupported channel count: " + layer.sourceUri; return nullptr; }
            if (bgra.cols != layer.sourceSize.width || bgra.rows != layer.sourceSize.height) {
                error = "Decoded dimensions differ from project metadata: " + layer.sourceUri;
                return nullptr;
            }
            const std::uint64_t bytes = static_cast<std::uint64_t>(bgra.total()) * bgra.elemSize();
            // A single source larger than the budget cannot be retained; refuse rather than exceed the cap.
            if (bytes > budget_) {
                error = "Decoded source of " + std::to_string(bytes) + " bytes exceeds the source cache budget of " +
                        std::to_string(budget_) + " bytes: " + layer.sourceUri;
                return nullptr;
            }
            evictFor(bytes);
            used_ += bytes;
            peak_ = std::max(peak_, used_);
            it = entries_.emplace(layer.sourceUri, Entry{std::move(bgra), bytes, 0}).first;
        }
        it->second.lastUse = ++clock_;
        return &it->second.bgra;
    }

    std::uint64_t peakBytes() const { return peak_; }

private:
    struct Entry { cv::Mat bgra; std::uint64_t bytes; std::uint64_t lastUse; };

    void evictFor(std::uint64_t incoming) {
        while (!entries_.empty() && used_ + incoming > budget_) {
            auto victim = std::min_element(entries_.begin(), entries_.end(),
                [](const auto& a, const auto& b) { return a.second.lastUse < b.second.lastUse; });
            used_ -= victim->second.bytes;
            entries_.erase(victim);
        }
    }

    std::uint64_t budget_;
    std::uint64_t used_{0};
    std::uint64_t peak_{0};
    std::uint64_t clock_{0};
    std::map<std::string, Entry> entries_;
};

// One composited layer, prepared once for the whole render.
struct PreparedLayer {
    PanoramaImage image;
    cv::Matx33d toGlobal;    // full-source pixel -> canvas grid (relative to canvas minimum)
    cv::Rect cropRect;       // crop region in full-source pixels (as in OpenCvRenderer)
    double minX, minY, maxX, maxY; // bounding box of the cropped layer in canvas-grid coordinates
};

// Source region that can influence the destination rectangle [x0,x1]x[y0,y1] (inclusive corners),
// clipped to the crop. Falls back to the whole crop when the mapping is not bounded.
cv::Rect sourceRegionFor(const PreparedLayer& layer, double x0, double y0, double x1, double y1) {
    const cv::Matx33d inv = layer.toGlobal.inv();
    const double corners[4][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    double minX = std::numeric_limits<double>::max(), minY = minX;
    double maxX = std::numeric_limits<double>::lowest(), maxY = maxX;
    int sign = 0;
    for (const auto& c : corners) {
        const double w = inv(2, 0) * c[0] + inv(2, 1) * c[1] + inv(2, 2);
        if (!std::isfinite(w) || std::abs(w) < 1e-12) return layer.cropRect;
        const int s = w > 0 ? 1 : -1;
        if (sign != 0 && s != sign) return layer.cropRect;  // destination crosses the horizon of the homography
        sign = s;
        const double sx = (inv(0, 0) * c[0] + inv(0, 1) * c[1] + inv(0, 2)) / w;
        const double sy = (inv(1, 0) * c[0] + inv(1, 1) * c[1] + inv(1, 2)) / w;
        minX = std::min(minX, sx); maxX = std::max(maxX, sx);
        minY = std::min(minY, sy); maxY = std::max(maxY, sy);
    }
    constexpr double margin = 3.0; // covers bilinear taps and rounding
    const int rx0 = static_cast<int>(std::floor(minX - margin));
    const int ry0 = static_cast<int>(std::floor(minY - margin));
    const int rx1 = static_cast<int>(std::ceil(maxX + margin)) + 1;
    const int ry1 = static_cast<int>(std::ceil(maxY + margin)) + 1;
    const int x0c = std::max(rx0, layer.cropRect.x), y0c = std::max(ry0, layer.cropRect.y);
    const int x1c = std::min(rx1, layer.cropRect.x + layer.cropRect.width);
    const int y1c = std::min(ry1, layer.cropRect.y + layer.cropRect.height);
    if (x1c <= x0c || y1c <= y0c) return cv::Rect();
    return cv::Rect(x0c, y0c, x1c - x0c, y1c - y0c);
}

} // namespace

TiledRenderResult TileRenderer::render(const PanoramaProject& project, OutputSink& sink,
                                       const TiledRenderOptions& options) const {
    TiledRenderResult result;
    try {
        std::vector<PanoramaImage> layers;
        for (const auto& image : project.images) if (image.visible && isValidImage(image)) layers.push_back(image);
        if (layers.empty()) { result.diagnostic = "Project contains no valid visible images"; return result; }
        const auto bounds = calculateCanvasBounds(layers);
        if (!bounds) { result.diagnostic = "Unable to calculate composition bounds"; return result; }
        const double widthD = bounds->maxX - bounds->minX, heightD = bounds->maxY - bounds->minY;
        if (!std::isfinite(widthD) || !std::isfinite(heightD) || widthD < 1 || heightD < 1 ||
            widthD > std::numeric_limits<int>::max() || heightD > std::numeric_limits<int>::max()) {
            result.diagnostic = "Composition dimensions are invalid or too large"; return result;
        }
        const int canvasW = static_cast<int>(std::ceil(widthD)), canvasH = static_cast<int>(std::ceil(heightD));

        // Final crop, computed exactly as OpenCvRenderer does at full resolution (scale 1).
        int cropX = 0, cropY = 0, outW = canvasW, outH = canvasH;
        if (isValidCrop({project.finalCrop.x, project.finalCrop.y,
                         project.finalCrop.x + project.finalCrop.width,
                         project.finalCrop.y + project.finalCrop.height})) {
            const int cx = std::clamp(static_cast<int>(std::floor(project.finalCrop.x * canvasW)), 0, canvasW - 1);
            const int cy = std::clamp(static_cast<int>(std::floor(project.finalCrop.y * canvasH)), 0, canvasH - 1);
            const int cr = std::clamp(static_cast<int>(std::ceil((project.finalCrop.x + project.finalCrop.width) * canvasW)), cx + 1, canvasW);
            const int cb = std::clamp(static_cast<int>(std::ceil((project.finalCrop.y + project.finalCrop.height) * canvasH)), cy + 1, canvasH);
            cropX = cx; cropY = cy; outW = cr - cx; outH = cb - cy;
        }
        const auto pixels = static_cast<std::uint64_t>(outW) * static_cast<std::uint64_t>(outH);
        if (pixels > options.maxOutputPixels) {
            result.diagnostic = "Requested output exceeds maxOutputPixels"; return result;
        }

        const TilePlan plan = makeTilePlan(outW, outH, options.tileSize, options.halo);

        std::stable_sort(layers.begin(), layers.end(), [](const auto& a, const auto& b) { return a.zOrder < b.zOrder; });
        std::vector<PreparedLayer> prepared;
        prepared.reserve(layers.size());
        for (const auto& image : layers) {
            PreparedLayer pl;
            pl.image = image;
            const int x0 = static_cast<int>(std::floor(image.crop.left * image.sourceSize.width));
            const int y0 = static_cast<int>(std::floor(image.crop.top * image.sourceSize.height));
            const int x1 = static_cast<int>(std::ceil(image.crop.right * image.sourceSize.width));
            const int y1 = static_cast<int>(std::ceil(image.crop.bottom * image.sourceSize.height));
            pl.cropRect = cv::Rect(x0, y0, std::max(1, x1 - x0), std::max(1, y1 - y0));
            pl.toGlobal = toCv(effectiveTransformMatrix(image), 1.0, -bounds->minX, -bounds->minY);
            // Bounding box of the cropped layer in canvas-grid coordinates, used to skip non-overlapping tiles.
            const Matrix3 effective = effectiveTransformMatrix(image);
            pl.minX = pl.minY = std::numeric_limits<double>::max();
            pl.maxX = pl.maxY = std::numeric_limits<double>::lowest();
            const double dx0 = x0, dy0 = y0;
            const double dx1 = x0 + pl.cropRect.width, dy1 = y0 + pl.cropRect.height;
            const Vec2 corners[4] = {{dx0, dy0}, {dx1, dy0}, {dx1, dy1}, {dx0, dy1}};
            for (const auto& c : corners) {
                const Vec2 p = transformPoint(effective, c);
                if (!std::isfinite(p.x) || !std::isfinite(p.y)) continue;
                pl.minX = std::min(pl.minX, p.x - bounds->minX); pl.maxX = std::max(pl.maxX, p.x - bounds->minX);
                pl.minY = std::min(pl.minY, p.y - bounds->minY); pl.maxY = std::max(pl.maxY, p.y - bounds->minY);
            }
            prepared.push_back(std::move(pl));
        }

        // Worst-case sizes across the whole render, so the plan covers every tile and source.
        std::uint64_t maxProcArea = 0, maxOutArea = 0, maxSourceBytes = 0;
        for (const auto& tile : plan.tiles) {
            maxProcArea = std::max<std::uint64_t>(maxProcArea, static_cast<std::uint64_t>(tile.processing.width) * tile.processing.height);
            maxOutArea = std::max<std::uint64_t>(maxOutArea, static_cast<std::uint64_t>(tile.output.width) * tile.output.height);
        }
        for (const auto& layer : prepared) {
            maxSourceBytes = std::max<std::uint64_t>(maxSourceBytes,
                static_cast<std::uint64_t>(layer.image.sourceSize.width) * layer.image.sourceSize.height * 4);
        }
        const int bandHeight = std::min(options.tileSize, outH);
        result.memory = planTiledMemory(options.memory, outW, bandHeight, maxProcArea, maxOutArea, maxSourceBytes);
        if (!result.memory.feasible) { result.diagnostic = result.memory.diagnostic; return result; }

        // Checked before the sink opens, so an infeasible budget never creates an output file.
        if (!sink.begin(outW, outH)) { result.diagnostic = "Output sink: " + sink.lastError(); return result; }

        SourceCache cache(result.memory.sourceCacheBytes);
        cv::Mat band;                 // BGRA8 band of one tile row, outW x bandHeight
        cv::Mat rgba;
        std::size_t index = 0;
        int rowsDone = 0;
        while (index < plan.tiles.size()) {
            const int bandY = plan.tiles[index].output.y;
            const int bandH = plan.tiles[index].output.height;
            band.create(bandH, outW, CV_8UC4);
            std::size_t end = index;
            while (end < plan.tiles.size() && plan.tiles[end].output.y == bandY) {
                const RenderTile& tile = plan.tiles[end];
                const TileRect& proc = tile.processing;
                // Processing rectangle in global output coordinates: crop origin included.
                const double gx0 = cropX + proc.x, gy0 = cropY + proc.y;
                const double gx1 = gx0 + proc.width - 1, gy1 = gy0 + proc.height - 1;
                cv::Mat accum(proc.height, proc.width, CV_32FC4);
                // Same premultiplied background as OpenCvRenderer (BGRA order, alpha in [0,1]).
                const double bgA = std::clamp(options.background[3] / 255.0, 0.0, 1.0);
                accum.setTo(cv::Scalar(options.background[0] / 255.0 * bgA, options.background[1] / 255.0 * bgA,
                                       options.background[2] / 255.0 * bgA, bgA));

                for (const auto& layer : prepared) {
                    // Conservative rejection: a layer that cannot reach this tile contributes nothing.
                    const double lx0 = cropX + proc.x, ly0 = cropY + proc.y;
                    if (layer.maxX < lx0 - 2 || layer.minX > lx0 + proc.width + 2 ||
                        layer.maxY < ly0 - 2 || layer.minY > ly0 + proc.height + 2) continue;

                    std::string error;
                    const cv::Mat* full = cache.get(layer.image, error);
                    if (!full) { sink.abort(); result.diagnostic = error; return result; }
                    const cv::Rect sub = sourceRegionFor(layer, gx0, gy0, gx1, gy1);
                    if (sub.width <= 0 || sub.height <= 0) continue;

                    // The per-tile budget covers this layer's float temporaries as well as the tile itself.
                    const std::uint64_t tileNeed =
                        tileFixedBytes(static_cast<std::uint64_t>(proc.width) * proc.height,
                                       static_cast<std::uint64_t>(tile.output.width) * tile.output.height) +
                        layerRegionBytes(static_cast<std::uint64_t>(sub.width) * sub.height);
                    if (tileNeed > result.memory.tileBytes) {
                        sink.abort();
                        result.diagnostic = "Tile working memory of " + std::to_string(tileNeed) +
                            " bytes exceeds the per-tile budget of " + std::to_string(result.memory.tileBytes) +
                            " bytes for " + layer.image.sourceUri + "; reduce the tile size or raise perTileBytes";
                        return result;
                    }

                    cv::Mat region = (*full)(sub).clone();
                    const cv::Mat srcFloat = premultipliedFloat(region, layer.image.opacity);
                    // Source-region pixel -> full source -> canvas grid -> local tile coordinates.
                    cv::Matx33d H = translation(-(cropX + proc.x), -(cropY + proc.y)) * layer.toGlobal * translation(sub.x, sub.y);
                    cv::Mat warped;
                    cv::warpPerspective(srcFloat, warped, cv::Mat(H), cv::Size(proc.width, proc.height),
                                        cv::INTER_LINEAR, cv::BORDER_CONSTANT, cv::Scalar(0, 0, 0, 0));
                    compositeOver(accum, warped);
                }

                // Copy only the output rectangle of this tile (drops the halo).
                const int ox = tile.output.x - proc.x, oy = tile.output.y - proc.y;
                cv::Mat out8 = unpremultiplyToBgra8(accum(cv::Rect(ox, oy, tile.output.width, tile.output.height)));
                out8.copyTo(band(cv::Rect(tile.output.x, 0, tile.output.width, bandH)));
                ++result.tilesRendered;
                ++end;
            }
            cv::cvtColor(band, rgba, cv::COLOR_BGRA2RGBA);
            if (!sink.writeRows(rgba.ptr<std::uint8_t>(), bandH)) {
                result.diagnostic = "Output sink: " + sink.lastError();
                sink.abort();
                return result;
            }
            rowsDone += bandH;
            index = end;
            if (options.progress && !options.progress(static_cast<double>(rowsDone) / outH)) {
                sink.abort();
                result.diagnostic = "Render cancelled";
                return result;
            }
        }
        if (!sink.finish()) { result.diagnostic = "Output sink: " + sink.lastError(); return result; }
        result.peakSourceCacheBytes = cache.peakBytes();
        result.success = true;
        result.width = outW;
        result.height = outH;
        result.diagnostic = "Tiled render completed";
        return result;
    } catch (const std::exception& e) {
        result.diagnostic = std::string("Tiled render failed: ") + e.what();
        sink.abort();
        return result;
    }
}

} // namespace tf
