// Render tests. CHECK is always evaluated, independently of NDEBUG.
#include "tilefuse/png_file_sink.hpp"
#include "tilefuse/render_job.hpp"
#include "tilefuse/renderer.hpp"
#include "tilefuse/tile_renderer.hpp"
#include "test_support.hpp"
#include <opencv2/imgcodecs.hpp>
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <string>
#include <array>
#include <cmath>
#include <map>
#include <vector>
#include "tilefuse/geometry.hpp"
#include "tilefuse/memory_budget.hpp"

namespace fs = std::filesystem;
using namespace tf;
using namespace tf::testsupport;

namespace {
int g_failures = 0;
#define CHECK(...) do { if (!(__VA_ARGS__)) { \
    std::cerr << __FILE__ << ':' << __LINE__ << ": CHECK failed: " #__VA_ARGS__ "\n"; \
    ++g_failures; } } while (0)

fs::path g_dir;

// Scenario with rotation, scale, crop, opacity, a homography, z-order and a final crop.
PanoramaProject makeScenario() {
    PanoramaProject p;
    p.id = "render-tests";
    const std::string texA = (g_dir / "texA.png").string();
    const std::string texB = (g_dir / "texB.png").string();
    p.images.push_back(layer("a", texA, 320, 240, 0, 0, 0));
    auto b = layer("b", texB, 200, 300, 250, -30, 2);
    b.transform.rotationDegrees = 17.5;
    b.transform.scaleX = 0.9;
    b.transform.scaleY = 0.9;
    b.transform.registration.v = {1, 0.02, 0, 0.01, 1, 0, 0.0003, 0, 1};
    b.crop = {0.1, 0.05, 0.95, 0.9};
    b.opacity = 0.7;
    p.images.push_back(b);
    auto c = layer("c", texA, 320, 240, 120, 150, 1);  // same file: exercises the source cache
    c.transform.scaleX = 1.3;
    c.transform.scaleY = 1.3;
    c.transform.rotationDegrees = -8.0;
    c.opacity = 0.5;
    p.images.push_back(c);
    p.finalCrop = {0.05, 0.03, 0.9, 0.94};
    return p;
}

// Largest per-channel difference between two BGRA8 images of equal size; -1 if sizes differ.
int maxDiff(const cv::Mat& a, const cv::Mat& b, long& countAboveOne) {
    if (a.size() != b.size() || a.type() != b.type()) return -1;
    int worst = 0;
    countAboveOne = 0;
    for (int y = 0; y < a.rows; ++y) {
        for (int x = 0; x < a.cols; ++x) {
            const auto pa = a.at<cv::Vec4b>(y, x), pb = b.at<cv::Vec4b>(y, x);
            for (int c = 0; c < 4; ++c) {
                const int d = std::abs(int(pa[c]) - int(pb[c]));
                worst = std::max(worst, d);
                if (d > 1) ++countAboveOne;
            }
        }
    }
    return worst;
}

bool fileExists(const fs::path& p) { std::error_code ec; return fs::exists(p, ec); }

void testTiledMatchesFullFrame() {
    const PanoramaProject project = makeScenario();
    OpenCvRenderer full;
    RenderOptions opt;
    opt.quality = RenderQuality::Final;
    const RenderResult reference = full.render(project, opt);
    CHECK(reference.success);
    if (!reference.success) return;

    // Tolerance: at most 1 LSB per channel. Tile boundaries shift the homography by integer
    // offsets, which can change float rounding and flip the last 8-bit digit of a few pixels.
    for (int tileSize : {7, 64, 100, 1024}) {
        for (int halo : {0, 3}) {
            const fs::path out = g_dir / ("tiled_" + std::to_string(tileSize) + "_" + std::to_string(halo) + ".png");
            PngFileSink sink(out.string());
            TiledRenderOptions to;
            to.tileSize = tileSize;
            to.halo = halo;
            const TiledRenderResult r = TileRenderer{}.render(project, sink, to);
            const std::string label = "tile " + std::to_string(tileSize) + " halo " + std::to_string(halo);
            CHECK(r.success);
            if (!r.success) { std::cerr << "  diagnostic: " << r.diagnostic << "\n"; continue; }
            CHECK(r.width == reference.image.cols && r.height == reference.image.rows);
            const cv::Mat tiled = cv::imread(out.string(), cv::IMREAD_UNCHANGED);
            long above = 0;
            const int worst = maxDiff(reference.image, tiled, above);
            std::cout << "INFO: " << label << " max diff " << worst << ", values above 1 LSB: " << above
                      << ", tiles " << r.tilesRendered << "\n";
            CHECK(worst >= 0 && worst <= 1);
            CHECK(!fileExists(out.string() + ".partial"));
        }
    }
}

void testSinkFailureLeavesNothing() {
    const PanoramaProject project = makeScenario();
    const fs::path bad = g_dir / "no_such_dir" / "out.png";
    PngFileSink sink(bad.string());
    const TiledRenderResult r = TileRenderer{}.render(project, sink);
    CHECK(!r.success);
    CHECK(!r.diagnostic.empty());
    CHECK(!fileExists(bad));
}

void testCancellationRemovesPartialOutput() {
    const PanoramaProject project = makeScenario();
    const fs::path out = g_dir / "cancelled.png";
    PngFileSink sink(out.string());
    TiledRenderOptions to;
    to.tileSize = 64;
    to.progress = [](double) { return false; };  // cancel after the first band
    const TiledRenderResult r = TileRenderer{}.render(project, sink, to);
    CHECK(!r.success);
    CHECK(r.diagnostic == "Render cancelled");
    CHECK(!fileExists(out));
    CHECK(!fileExists(out.string() + ".partial"));
}

void testInvalidTileSizeIsReported() {
    const PanoramaProject project = makeScenario();
    const fs::path out = g_dir / "invalid_tile.png";
    PngFileSink sink(out.string());
    TiledRenderOptions to;
    to.tileSize = 0;
    const TiledRenderResult r = TileRenderer{}.render(project, sink, to);
    CHECK(!r.success);
    CHECK(!fileExists(out));
    CHECK(!fileExists(out.string() + ".partial"));
}

void testMissingSourceFailsCleanly() {
    PanoramaProject project = makeScenario();
    project.images[1].sourceUri = (g_dir / "missing.png").string();
    const fs::path out = g_dir / "missing_source.png";
    PngFileSink sink(out.string());
    const TiledRenderResult r = TileRenderer{}.render(project, sink);
    CHECK(!r.success);
    CHECK(r.diagnostic.find("Cannot read image") != std::string::npos);
    CHECK(!fileExists(out));
    CHECK(!fileExists(out.string() + ".partial"));
}

void testPngSinkRejectsIncompleteOrOverflowingRows() {
    const fs::path out = g_dir / "rows.png";
    std::vector<std::uint8_t> row(4 * 8, 128);
    {
        PngFileSink sink(out.string());
        CHECK(sink.begin(8, 2));
        CHECK(sink.writeRows(row.data(), 1));
        CHECK(!sink.writeRows(row.data(), 2));      // would exceed height
        CHECK(!sink.finish());                       // only 1 of 2 rows written
        CHECK(!fileExists(out));
        CHECK(!fileExists(out.string() + ".partial"));
    }
    {
        PngFileSink sink(out.string());
        CHECK(sink.begin(8, 2));
        CHECK(sink.writeRows(row.data(), 2));
        CHECK(sink.finish());
        CHECK(fileExists(out));
        const cv::Mat back = cv::imread(out.string(), cv::IMREAD_UNCHANGED);
        CHECK(back.cols == 8 && back.rows == 2 && back.channels() == 4);
    }
}

void testRenderJobCancelAndProgress() {
    const PanoramaProject project = makeScenario();
    const fs::path ok = g_dir / "job_ok.png";
    RenderJob done;
    CHECK(done.runTiledPng(project, ok.string(), TiledRenderOptions{}));
    CHECK(done.progressPerMille() == 1000);
    CHECK(fileExists(ok));

    const fs::path cancelled = g_dir / "job_cancelled.png";
    RenderJob job;
    job.cancel();                       // cancelled before the first band
    CHECK(!job.runTiledPng(project, cancelled.string(), TiledRenderOptions{}));
    CHECK(job.diagnostic() == "Render cancelled");
    CHECK(!fileExists(cancelled));
    CHECK(!fileExists(cancelled.string() + ".partial"));
}

// ---- P1.6: exact expectations and an independent reference renderer -------------------------
// ImageTransform offsets are the centre of the source (userTransformMatrix rotates and scales about
// the centre, then translates by the offset). placeTopLeft() converts a top-left position to that.

using Bgra = std::array<double, 4>; // BGRA order
constexpr std::array<std::uint8_t, 4> kTransparent{0, 0, 0, 0};
// Tolerance against the reference. The reference mirrors OpenCV's warpPerspective, which samples at
// 1/32 px (INTER_BITS = 5); with that mirrored, the remaining difference is 8-bit rounding (0.5 LSB).
constexpr double kTolerance = 1.0;

PanoramaImage placeTopLeft(const std::string& id, const std::string& uri, int w, int h,
                           double x, double y, int z) {
    return layer(id, uri, w, h, x + w * 0.5, y + h * 0.5, z);
}

cv::Mat makeOpaque(int width, int height, int seed) {
    std::vector<cv::Mat> ch;
    cv::split(makePattern(width, height, seed), ch);
    ch[3].setTo(cv::Scalar(255));
    cv::Mat out;
    cv::merge(ch, out);
    return out;
}

std::string writeFixture(const std::string& name, const cv::Mat& img) {
    const std::string uri = (g_dir / name).string();
    CHECK(cv::imwrite(uri, img));
    return uri;
}

cv::Matx33d toMatx(const Matrix3& m) {
    cv::Matx33d out;
    for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) out(r, c) = m.v[r * 3 + c];
    return out;
}

cv::Mat renderFull(const PanoramaProject& project, const std::array<std::uint8_t, 4>& bg) {
    RenderOptions opt;
    opt.quality = RenderQuality::Final;
    opt.background = cv::Scalar(bg[0], bg[1], bg[2], bg[3]);
    const RenderResult r = OpenCvRenderer{}.render(project, opt);
    CHECK(r.success);
    return r.image;
}

cv::Mat renderTiled(const PanoramaProject& project, int tileSize, int halo,
                    const std::array<std::uint8_t, 4>& bg, const std::string& name) {
    const fs::path out = g_dir / name;
    PngFileSink sink(out.string());
    TiledRenderOptions to;
    to.tileSize = tileSize;
    to.halo = halo;
    to.background = bg;
    const TiledRenderResult r = TileRenderer{}.render(project, sink, to);
    CHECK(r.success);
    if (!r.success) { std::cerr << "  diagnostic: " << r.diagnostic << "\n"; return {}; }
    return cv::imread(out.string(), cv::IMREAD_UNCHANGED);
}

struct RefLayer {
    cv::Mat src;          // decoded BGRA8 source
    int x0, y0, x1, y1;   // cropped pixels: [x0,x1) x [y0,y1)
    double opacity;
    cv::Matx33d toSource; // canvas grid -> source index coordinates
};

// Premultiplied, opacity-weighted value of one source pixel; zero outside the crop.
Bgra premulPixel(const RefLayer& L, int x, int y) {
    if (x < L.x0 || x >= L.x1 || y < L.y0 || y >= L.y1) return {0, 0, 0, 0};
    const cv::Vec4b p = L.src.at<cv::Vec4b>(y, x);
    const double a = p[3] / 255.0 * L.opacity;
    return {p[0] / 255.0 * a, p[1] / 255.0 * a, p[2] / 255.0 * a, a};
}

// Bilinear sample at source index coordinates (u,v); neighbours outside the crop contribute zero.
Bgra sampleAt(const RefLayer& L, double u, double v) {
    // OpenCV's warpPerspective quantises sample positions to 1/32 px (INTER_BITS = 5); mirror it here.
    u = std::round(u * 32.0) / 32.0;
    v = std::round(v * 32.0) / 32.0;
    const int iu = static_cast<int>(std::floor(u)), iv = static_cast<int>(std::floor(v));
    const double fu = u - iu, fv = v - iv;
    Bgra out{0, 0, 0, 0};
    for (int dy = 0; dy < 2; ++dy)
        for (int dx = 0; dx < 2; ++dx) {
            const double w = (dx ? fu : 1 - fu) * (dy ? fv : 1 - fv);
            const Bgra p = premulPixel(L, iu + dx, iv + dy);
            for (int c = 0; c < 4; ++c) out[c] += w * p[c];
        }
    return out;
}

// True when the sample lies within one pixel of a crop edge, where the edge convention matters.
bool nearCropEdge(const RefLayer& L, double u, double v) {
    const bool inside = u > L.x0 - 1 && u < L.x1 && v > L.y0 - 1 && v < L.y1;
    return inside && (u < L.x0 + 1 || u > L.x1 - 2 || v < L.y0 + 1 || v > L.y1 - 2);
}

// Reference composition on the final (cropped) output grid, values in [0,255].
// edge is set to 255 where any layer sample lies near a crop edge.
cv::Mat referenceRender(const PanoramaProject& project, const std::map<std::string, cv::Mat>& sources,
                        const std::array<std::uint8_t, 4>& bg, cv::Mat& edge) {
    std::vector<PanoramaImage> layers;
    for (const auto& im : project.images) if (im.visible && isValidImage(im)) layers.push_back(im);
    std::stable_sort(layers.begin(), layers.end(), [](const auto& a, const auto& b) { return a.zOrder < b.zOrder; });
    const auto bounds = calculateCanvasBounds(layers);
    if (!bounds) return {};
    const int W = static_cast<int>(std::ceil(bounds->maxX - bounds->minX));
    const int H = static_cast<int>(std::ceil(bounds->maxY - bounds->minY));

    int cx = 0, cy = 0, outW = W, outH = H;
    const RectD& f = project.finalCrop;
    if (isValidCrop({f.x, f.y, f.x + f.width, f.y + f.height})) {
        cx = std::clamp(static_cast<int>(std::floor(f.x * W)), 0, W - 1);
        cy = std::clamp(static_cast<int>(std::floor(f.y * H)), 0, H - 1);
        const int cr = std::clamp(static_cast<int>(std::ceil((f.x + f.width) * W)), cx + 1, W);
        const int cb = std::clamp(static_cast<int>(std::ceil((f.y + f.height) * H)), cy + 1, H);
        outW = cr - cx;
        outH = cb - cy;
    }

    const cv::Matx33d toCanvas(1, 0, -bounds->minX, 0, 1, -bounds->minY, 0, 0, 1);
    std::vector<RefLayer> refs;
    for (const auto& im : layers) {
        RefLayer L;
        L.src = sources.at(im.sourceUri);
        L.x0 = static_cast<int>(std::floor(im.crop.left * im.sourceSize.width));
        L.y0 = static_cast<int>(std::floor(im.crop.top * im.sourceSize.height));
        L.x1 = static_cast<int>(std::ceil(im.crop.right * im.sourceSize.width));
        L.y1 = static_cast<int>(std::ceil(im.crop.bottom * im.sourceSize.height));
        L.opacity = im.opacity;
        L.toSource = (toCanvas * toMatx(effectiveTransformMatrix(im))).inv();
        refs.push_back(L);
    }

    const double bgA = bg[3] / 255.0;
    cv::Mat out(outH, outW, CV_64FC4);
    edge = cv::Mat(outH, outW, CV_8UC1, cv::Scalar(0));
    for (int y = 0; y < outH; ++y)
        for (int x = 0; x < outW; ++x) {
            Bgra acc{bg[0] / 255.0 * bgA, bg[1] / 255.0 * bgA, bg[2] / 255.0 * bgA, bgA};
            const cv::Vec3d p(cx + x, cy + y, 1.0);
            for (const RefLayer& L : refs) {
                const cv::Vec3d s = L.toSource * p;
                const double u = s[0] / s[2], v = s[1] / s[2];
                if (nearCropEdge(L, u, v)) edge.at<std::uint8_t>(y, x) = 255;
                const Bgra w = sampleAt(L, u, v);
                for (int c = 0; c < 4; ++c) acc[c] = w[c] + acc[c] * (1.0 - w[3]);
            }
            const double a = std::max(acc[3], 1e-6);
            out.at<cv::Vec4d>(y, x) = cv::Vec4d(acc[0] / a * 255.0, acc[1] / a * 255.0,
                                                acc[2] / a * 255.0, acc[3] * 255.0);
        }
    return out;
}

std::map<std::string, cv::Mat> loadSources(const PanoramaProject& project) {
    std::map<std::string, cv::Mat> out;
    for (const auto& im : project.images) {
        if (out.count(im.sourceUri)) continue;
        cv::Mat m = cv::imread(im.sourceUri, cv::IMREAD_UNCHANGED);
        CHECK(!m.empty() && m.channels() == 4);
        out[im.sourceUri] = m;
    }
    return out;
}

// Compares an 8-bit render with the reference. Returns the worst error over all pixels (-1 if the
// sizes differ). edgeWorst is the worst error among pixels near a crop edge, reported separately.
double worstAgainst(const cv::Mat& got, const cv::Mat& ref, const cv::Mat& edge, double& edgeWorst) {
    edgeWorst = 0.0;
    if (got.size() != ref.size() || got.type() != CV_8UC4) {
        std::cerr << "  size mismatch: got " << got.cols << "x" << got.rows << ", reference "
                  << ref.cols << "x" << ref.rows << "\n";
        return -1.0;
    }
    double worst = 0.0;
    cv::Point where(-1, -1);
    for (int y = 0; y < got.rows; ++y)
        for (int x = 0; x < got.cols; ++x) {
            const cv::Vec4b g = got.at<cv::Vec4b>(y, x);
            const cv::Vec4d r = ref.at<cv::Vec4d>(y, x);
            const bool nearEdge = edge.at<std::uint8_t>(y, x) != 0;
            for (int c = 0; c < 4; ++c) {
                const double d = std::abs(double(g[c]) - r[c]);
                if (nearEdge) edgeWorst = std::max(edgeWorst, d);
                if (d > worst) { worst = d; where = cv::Point(x, y); }
            }
        }
    if (worst > kTolerance && where.x >= 0) {
        const cv::Vec4b g = got.at<cv::Vec4b>(where.y, where.x);
        const cv::Vec4d r = ref.at<cv::Vec4d>(where.y, where.x);
        std::cerr << "  worst interior pixel (" << where.x << "," << where.y << ") got BGRA "
                  << int(g[0]) << "," << int(g[1]) << "," << int(g[2]) << "," << int(g[3])
                  << "  reference " << r[0] << "," << r[1] << "," << r[2] << "," << r[3] << "\n";
    }
    return worst;
}

// Full-frame and tiled renders must both agree with the reference within kTolerance.
void checkAgainstReference(const std::string& label, const PanoramaProject& project,
                           const std::array<std::uint8_t, 4>& bg, const std::vector<int>& tileSizes,
                           const std::vector<int>& halos) {
    cv::Mat edge;
    const cv::Mat ref = referenceRender(project, loadSources(project), bg, edge);
    CHECK(!ref.empty());
    if (ref.empty()) return;
    double edgeErr = 0.0;
    const double fullErr = worstAgainst(renderFull(project, bg), ref, edge, edgeErr);
    std::cout << "INFO: " << label << " full frame: max error " << fullErr
              << ", near-edge max error " << edgeErr << "\n";
    CHECK(fullErr >= 0.0 && fullErr <= kTolerance);
    for (int tile : tileSizes)
        for (int halo : halos) {
            const std::string name = label + "_" + std::to_string(tile) + "_" + std::to_string(halo) + ".png";
            const double err = worstAgainst(renderTiled(project, tile, halo, bg, name), ref, edge, edgeErr);
            std::cout << "INFO: " << label << " tile " << tile << " halo " << halo
                      << ": max error " << err << ", near-edge max error " << edgeErr << "\n";
            CHECK(err >= 0.0 && err <= kTolerance);
        }
}

// Checks an 8-bit render pixel by pixel against analytically known values (tolerance 1 LSB).
template <class F>
void checkPixels(const std::string& label, const cv::Mat& got, cv::Size size, F expected) {
    if (got.size() != size) {
        std::cerr << "  " << label << ": size " << got.cols << "x" << got.rows
                  << ", expected " << size.width << "x" << size.height << "\n";
        CHECK(false);
        return;
    }
    double worst = 0.0;
    for (int y = 0; y < size.height; ++y)
        for (int x = 0; x < size.width; ++x) {
            const cv::Vec4b g = got.at<cv::Vec4b>(y, x);
            const cv::Vec4d e = expected(x, y);
            for (int c = 0; c < 4; ++c) worst = std::max(worst, std::abs(double(g[c]) - e[c]));
        }
    std::cout << "INFO: " << label << " max error " << worst << "\n";
    CHECK(worst <= 1.0);
}

// Identity transform and integer crops are pure copies: they must be bit-exact in both renderers.
void checkExact(const std::string& label, const PanoramaProject& project, const cv::Mat& expected,
                const std::vector<int>& tileSizes) {
    long above = 0;
    const cv::Mat full = renderFull(project, kTransparent);
    std::cout << "INFO: " << label << " full: size " << full.cols << "x" << full.rows
              << " expected " << expected.cols << "x" << expected.rows
              << ", max diff " << maxDiff(expected, full, above) << "\n";
    CHECK(maxDiff(expected, full, above) == 0);
    for (int tile : tileSizes) {
        const cv::Mat tiled = renderTiled(project, tile, 0, kTransparent, label + ".png");
        std::cout << "INFO: " << label << " tile " << tile << ": max diff " << maxDiff(expected, tiled, above) << "\n";
        CHECK(maxDiff(expected, tiled, above) == 0);
    }
}

void testIdentityAndCropAreExact() {
    const cv::Mat src = makeOpaque(64, 48, 3);
    PanoramaProject p;
    p.id = "identity";
    p.images.push_back(placeTopLeft("o", writeFixture("opaque64.png", src), 64, 48, -20, 13, 0));
    // Negative position, no crop: the output is the source itself.
    checkExact("identity", p, src, {7, 1024});
    // Crop on integer edges: the output is exactly the cropped pixels.
    p.images[0].crop = {0.25, 0.5, 0.75, 1.0};
    checkExact("crop", p, src(cv::Rect(16, 24, 32, 24)).clone(), {7, 1024});
}

// Crop edge at a fractional pixel (0.1 * 45 = 4.5). The kept pixels start at column 4, so with the
// identity transform the output must still be exactly those pixels. This is expected to FAIL: the canvas
// origin comes from the fractional edge (4.5), while the pixels start at column 4, so the output is
// resampled half a pixel off (first output pixel = (src4 + src5) / 2, measured).
void testFractionalCropEdgeIsExact() {
    const cv::Mat src = makeOpaque(45, 20, 8);
    PanoramaProject p;
    p.id = "fractional-crop";
    p.images.push_back(placeTopLeft("f", writeFixture("frac45.png", src), 45, 20, 0, 0, 0));
    p.images[0].crop = {0.1, 0.0, 1.0, 1.0};
    checkExact("fractional_crop", p, src(cv::Rect(4, 0, 41, 20)).clone(), {1024});
}

// Opacity over transparent and opaque backgrounds, plus a gap that only the background covers.
void testOpacityAndBackgrounds() {
    const cv::Mat sa = makeOpaque(64, 48, 4), sb = makeOpaque(16, 16, 5);
    PanoramaProject p;
    p.id = "opacity";
    auto a = placeTopLeft("a", writeFixture("opA.png", sa), 64, 48, 0, 0, 0);
    a.opacity = 0.5;
    p.images.push_back(a);
    p.images.push_back(placeTopLeft("b", writeFixture("opB.png", sb), 16, 16, 100, 0, 1));
    // Canvas 116x48: A covers x<64, B covers x in [100,116) and y<16, the rest is a gap.
    for (const std::array<std::uint8_t, 4> bg : {kTransparent, std::array<std::uint8_t, 4>{10, 20, 30, 255}}) {
        const double bgA = bg[3] / 255.0;
        auto expected = [&](int x, int y) -> cv::Vec4d {
            if (x < 64) {  // A at 50% over the background: premultiplied source-over
                const cv::Vec4b s = sa.at<cv::Vec4b>(y, x);
                const double aTot = 0.5 + 0.5 * bgA;
                cv::Vec4d e;
                for (int c = 0; c < 3; ++c) e[c] = (0.5 * s[c] + 0.5 * bgA * bg[c]) / aTot;
                e[3] = 255.0 * aTot;
                return e;
            }
            if (x >= 100 && y < 16) {
                const cv::Vec4b s = sb.at<cv::Vec4b>(y, x - 100);
                return cv::Vec4d(s[0], s[1], s[2], 255);
            }
            return cv::Vec4d(bg[0], bg[1], bg[2], bg[3]);
        };
        const std::string tag = "opacity_bg" + std::to_string(bg[3]);
        checkPixels(tag + " full", renderFull(p, bg), cv::Size(116, 48), expected);
        checkPixels(tag + " tiled", renderTiled(p, 7, 0, bg, tag + ".png"), cv::Size(116, 48), expected);
    }
}

// Two overlapping opaque layers: the one with the higher zOrder wins, even when listed first.
void testZOrderDecidesOverlap() {
    const cv::Mat sa = makeOpaque(64, 48, 1), sb = makeOpaque(64, 48, 2);
    PanoramaProject p;
    p.id = "zorder";
    p.images.push_back(placeTopLeft("a", writeFixture("zA.png", sa), 64, 48, 0, 0, 5));
    p.images.push_back(placeTopLeft("b", writeFixture("zB.png", sb), 64, 48, 20, 10, 1));
    // Canvas 84x58. Inside A: A. Else inside B: B. Else transparent.
    auto expected = [&](int x, int y) -> cv::Vec4d {
        if (x < 64 && y < 48) { const cv::Vec4b s = sa.at<cv::Vec4b>(y, x); return cv::Vec4d(s[0], s[1], s[2], 255); }
        if (x >= 20 && y >= 10) { const cv::Vec4b s = sb.at<cv::Vec4b>(y - 10, x - 20); return cv::Vec4d(s[0], s[1], s[2], 255); }
        return cv::Vec4d(0, 0, 0, 0);
    };
    checkPixels("zorder full", renderFull(p, kTransparent), cv::Size(84, 58), expected);
    checkPixels("zorder tiled", renderTiled(p, 7, 0, kTransparent, "zorder.png"), cv::Size(84, 58), expected);
}

// Negative fractional positions, rotation, scale, homography and opacity, over tiles smaller than the
// layers and with sizes that do not divide the canvas. Tile borders are where errors would appear.
void testNegativeOffsetsAndTileBorders() {
    PanoramaProject p;
    p.id = "negative";
    auto a = placeTopLeft("a", writeFixture("negA.png", makePattern(40, 30, 6)), 40, 30, -37.5, -19.25, 0);
    a.transform.rotationDegrees = 10;
    a.transform.scaleX = 1.1;
    a.transform.scaleY = 1.1;
    a.opacity = 0.8;
    auto b = placeTopLeft("b", writeFixture("negB.png", makePattern(30, 40, 7)), 30, 40, -5, 12, 1);
    b.transform.registration.v = {1, 0.01, 0, -0.01, 1, 0, 0.0002, 0, 1};
    p.images = {a, b};
    checkAgainstReference("negative_transparent", p, kTransparent, {1, 5, 16}, {0});
    checkAgainstReference("negative_transparent_halo", p, kTransparent, {16}, {3});
    checkAgainstReference("negative_opaque", p, {40, 40, 40, 255}, {5}, {0});
}

// The full scenario of the equivalence test, now compared with the independent reference.
void testGeometryAgainstReference() {
    const PanoramaProject p = makeScenario();
    checkAgainstReference("scenario_transparent", p, kTransparent, {7, 64, 1024}, {0, 3});
    checkAgainstReference("scenario_opaque", p, {20, 40, 60, 255}, {64}, {3});
}

} // namespace

// P1.5: memory budget. The planner is checked against exact arithmetic; the renderer must refuse
// infeasible budgets before creating any file, and must stay within the cache budget under eviction.
void testPlannerAccountingIsExact() {
    MemoryBudget b;
    b.totalBytes = 100ull * 1024 * 1024;
    b.perTileBytes = 16ull * 1024 * 1024;
    b.sinkReserveBytes = 4ull * 1024 * 1024;
    const std::uint64_t maxSource = 320ull * 240 * 4;
    const MemoryPlan p = planTiledMemory(b, 1000, 64, 64ull * 1000, 64ull * 1000, maxSource);
    CHECK(p.feasible);
    CHECK(p.bandBytes == 2ull * 1000 * 64 * 4);
    CHECK(p.decodeBytes == 2 * maxSource);
    CHECK(p.sinkBytes + p.bandBytes + p.decodeBytes + p.tileBytes + p.sourceCacheBytes == b.totalBytes);
    CHECK(p.sourceCacheBytes >= maxSource);
}

void testPlannerRejectsInfeasibleBudgets() {
    const std::uint64_t maxSource = 320ull * 240 * 4;
    MemoryBudget base;
    base.totalBytes = 64ull * 1024 * 1024;
    base.perTileBytes = 16ull * 1024 * 1024;
    base.sinkReserveBytes = 0;

    // Fixed needs above the total: rejected with a diagnostic naming the budget.
    MemoryBudget tooSmall = base;
    tooSmall.totalBytes = 8ull * 1024 * 1024;
    const MemoryPlan a = planTiledMemory(tooSmall, 320, 64, 4096, 4096, maxSource);
    CHECK(!a.feasible);
    CHECK(a.diagnostic.find("Memory budget") != std::string::npos);

    // Per-tile working memory above the per-tile budget (tile far too large for the cap).
    const MemoryPlan b = planTiledMemory(base, 4096, 4096, 4096ull * 4096, 4096ull * 4096, maxSource);
    CHECK(!b.feasible);
    CHECK(b.diagnostic.find("per-tile budget") != std::string::npos);

    // Overflowing estimates saturate and are rejected rather than wrapping to a small value.
    const MemoryPlan c = planTiledMemory(base, 1 << 30, 1 << 30, ~0ull, ~0ull, maxSource);
    CHECK(!c.feasible);

    // Cache boundary: exactly one largest source fits; one byte less does not.
    const MemoryPlan fit = planTiledMemory(base, 320, 64, 64 * 64, 64 * 64, maxSource);
    CHECK(fit.feasible);
    MemoryBudget minus = base;
    minus.totalBytes = base.totalBytes - (fit.sourceCacheBytes - maxSource) - 1;
    CHECK(!planTiledMemory(minus, 320, 64, 64 * 64, 64 * 64, maxSource).feasible);
}

// Renders to `out` and returns the result; the output is read back into `back` when it was written.
TiledRenderResult renderTiledFile(const PanoramaProject& project, const TiledRenderOptions& to,
                                  const fs::path& out, cv::Mat& back) {
    PngFileSink sink(out.string());
    const TiledRenderResult r = TileRenderer{}.render(project, sink, to);
    if (r.success) back = cv::imread(out.string(), cv::IMREAD_UNCHANGED);
    return r;
}

void testInfeasibleBudgetCreatesNoOutput() {
    const PanoramaProject project = makeScenario();
    const fs::path out = g_dir / "budget_rejected.png";

    TiledRenderOptions tight;
    tight.tileSize = 64;
    tight.memory.totalBytes = 8ull * 1024 * 1024;
    tight.memory.perTileBytes = 16ull * 1024 * 1024;
    tight.memory.sinkReserveBytes = 0;
    cv::Mat unused;
    const TiledRenderResult a = renderTiledFile(project, tight, out, unused);
    CHECK(!a.success);
    CHECK(a.diagnostic.find("Memory budget") != std::string::npos);
    CHECK(!a.memory.feasible);
    CHECK(!fileExists(out));
    CHECK(!fileExists(out.string() + ".partial"));

    // Tile far larger than the per-tile budget allows: rejected before the sink opens.
    TiledRenderOptions bigTile;
    bigTile.tileSize = 2048;
    bigTile.memory.perTileBytes = 1ull * 1024 * 1024;
    const TiledRenderResult b = renderTiledFile(project, bigTile, out, unused);
    CHECK(!b.success);
    CHECK(b.diagnostic.find("per-tile budget") != std::string::npos);
    CHECK(!fileExists(out));
    CHECK(!fileExists(out.string() + ".partial"));
}

void testSourceCacheBoundary() {
    // Single 320x240 layer: the largest source is 307200 bytes of BGRA8.
    PanoramaProject project;
    project.id = "cache-boundary";
    project.images.push_back(layer("a", (g_dir / "texA.png").string(), 320, 240, 0, 0, 0));
    const std::uint64_t source = 320ull * 240 * 4;
    TiledRenderOptions probe;
    probe.tileSize = 64;
    cv::Mat back;
    const fs::path out = g_dir / "cache_boundary.png";
    const TiledRenderResult ok = renderTiledFile(project, probe, out, back);
    CHECK(ok.success);
    if (!ok.success) return;

    // Fixed parts are the same for any cache size; derive the total that leaves exactly `cache` bytes.
    const MemoryPlan fixed = ok.memory;
    const std::uint64_t fixedSum = fixed.sinkBytes + fixed.bandBytes + fixed.decodeBytes + fixed.tileBytes;

    TiledRenderOptions exact = probe;
    exact.memory.totalBytes = fixedSum + source;          // cache == largest source: accepted
    cv::Mat exactOut;
    CHECK(renderTiledFile(project, exact, g_dir / "cache_exact.png", exactOut).success);

    TiledRenderOptions shortBy = probe;
    shortBy.memory.totalBytes = fixedSum + source - 1;    // cache one byte short: rejected
    cv::Mat shortOut;
    const TiledRenderResult rejected = renderTiledFile(project, shortBy, g_dir / "cache_short.png", shortOut);
    CHECK(!rejected.success);
    CHECK(rejected.diagnostic.find("Source cache") != std::string::npos);
    CHECK(!fileExists(g_dir / "cache_short.png"));
}

void testEvictionStaysWithinBudgetAndKeepsPixels() {
    // makeScenario() uses texA twice and texB once. A cache holding only the largest source
    // (texA, 307200 bytes) cannot keep texA and texB together, so eviction must run.
    const PanoramaProject project = makeScenario();
    cv::Mat unlimited;
    const TiledRenderResult ref = renderTiledFile(project, TiledRenderOptions{}, g_dir / "evict_ref.png", unlimited);
    CHECK(ref.success);
    if (!ref.success) return;

    const MemoryPlan& p = ref.memory;
    const std::uint64_t fixedSum = p.sinkBytes + p.bandBytes + p.decodeBytes + p.tileBytes;
    const std::uint64_t largest = 320ull * 240 * 4;
    TiledRenderOptions tight;
    tight.memory.totalBytes = fixedSum + largest;
    cv::Mat tightOut;
    const TiledRenderResult r = renderTiledFile(project, tight, g_dir / "evict_tight.png", tightOut);
    CHECK(r.success);
    if (!r.success) { std::cerr << "  diagnostic: " << r.diagnostic << "\n"; return; }
    CHECK(r.memory.sourceCacheBytes == largest);
    CHECK(r.peakSourceCacheBytes <= r.memory.sourceCacheBytes);
    CHECK(r.peakSourceCacheBytes >= largest);
    long above = 0;
    CHECK(maxDiff(unlimited, tightOut, above) == 0);
}

int main() {
    g_dir = fs::temp_directory_path() / "tf_render_tests";
    std::error_code ec;
    fs::remove_all(g_dir, ec);
    fs::create_directories(g_dir);
    CHECK(cv::imwrite((g_dir / "texA.png").string(), makePattern(320, 240, 1)));
    CHECK(cv::imwrite((g_dir / "texB.png").string(), makePattern(200, 300, 2)));

    testTiledMatchesFullFrame();
    testSinkFailureLeavesNothing();
    testCancellationRemovesPartialOutput();
    testInvalidTileSizeIsReported();
    testMissingSourceFailsCleanly();
    testPngSinkRejectsIncompleteOrOverflowingRows();
    testRenderJobCancelAndProgress();

    // P1.6: expected values and independent reference.
    testIdentityAndCropAreExact();
    testFractionalCropEdgeIsExact();
    testOpacityAndBackgrounds();
    testZOrderDecidesOverlap();
    testNegativeOffsetsAndTileBorders();
    testGeometryAgainstReference();

    // P1.5: memory budget.
    testPlannerAccountingIsExact();
    testPlannerRejectsInfeasibleBudgets();
    testInfeasibleBudgetCreatesNoOutput();
    testSourceCacheBoundary();
    testEvictionStaysWithinBudgetAndKeepsPixels();

    fs::remove_all(g_dir, ec);
    if (g_failures) { std::cerr << g_failures << " check(s) failed\n"; return 1; }
    std::cout << "TileFuse render tests passed\n";
    return 0;
}
