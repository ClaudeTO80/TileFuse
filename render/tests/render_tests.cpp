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

} // namespace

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

    fs::remove_all(g_dir, ec);
    if (g_failures) { std::cerr << g_failures << " check(s) failed\n"; return 1; }
    std::cout << "TileFuse render tests passed\n";
    return 0;
}
