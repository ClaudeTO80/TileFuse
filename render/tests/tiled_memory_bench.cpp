// Peak-memory benchmark: 4 layers of 2000x1500 composed onto a 4000x3000 (12 MP) canvas.
// Usage: tilefuse_tiled_bench full|tiled <output-dir>
// Each mode runs in its own process so the reported peak RSS is not shared between modes.
#include "tilefuse/png_file_sink.hpp"
#include "tilefuse/renderer.hpp"
#include "tilefuse/tile_renderer.hpp"
#include "test_support.hpp"
#include <sys/resource.h>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>

using namespace tf;
using namespace tf::testsupport;
namespace fs = std::filesystem;

static long peakRssMb() {
    rusage u{};
    getrusage(RUSAGE_SELF, &u);
    return u.ru_maxrss / 1024;  // Linux reports kilobytes
}

int main(int argc, char** argv) {
    if (argc != 3) { std::fprintf(stderr, "usage: %s full|tiled <output-dir>\n", argv[0]); return 2; }
    const std::string mode = argv[1];
    const fs::path dir = argv[2];
    fs::create_directories(dir);

    PanoramaProject project;
    project.id = "bench";
    const double offsets[4][2] = {{0, 0}, {2000, 0}, {0, 1500}, {2000, 1500}};
    for (int i = 0; i < 4; ++i) {
        const std::string uri = (dir / ("src" + std::to_string(i) + ".png")).string();
        if (!fs::exists(uri)) cv::imwrite(uri, makePattern(2000, 1500, i + 1));
        project.images.push_back(layer("l" + std::to_string(i), uri, 2000, 1500, offsets[i][0], offsets[i][1], i));
    }

    const long before = peakRssMb();
    const auto t0 = std::chrono::steady_clock::now();
    bool ok = false;
    int width = 0, height = 0;
    MemoryPlan budget{};
    std::uint64_t peakCache = 0;
    if (mode == "full") {
        RenderOptions opt;
        opt.quality = RenderQuality::Final;
        const RenderResult r = OpenCvRenderer{}.render(project, opt);  // render only; no file write
        ok = r.success;
        width = r.image.cols;
        height = r.image.rows;
    } else {
        const fs::path out = dir / "tiled_out.png";
        PngFileSink sink(out.string());
        const TiledRenderResult r = TileRenderer{}.render(project, sink);
        ok = r.success;
        width = r.width;
        height = r.height;
        budget = r.memory;
        peakCache = r.peakSourceCacheBytes;
        if (!ok) std::fprintf(stderr, "tiled render failed: %s\n", r.diagnostic.c_str());
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("mode=%s ok=%d canvas=%dx%d time=%.2fs peakRSS=%ldMB (before render %ldMB)\n",
                mode.c_str(), ok ? 1 : 0, width, height, seconds, peakRssMb(), before);
    if (mode == "tiled" && ok) {
        // Planned worst-case bounds in MB, and the source cache high-water mark actually reached.
        const auto mb = [](std::uint64_t b) { return static_cast<double>(b) / (1024.0 * 1024.0); };
        std::printf("budget: total=%.1fMB sink=%.1fMB band=%.1fMB decode=%.1fMB tile=%.1fMB cache=%.1fMB peakCache=%.1fMB\n",
                    mb(budget.sinkBytes + budget.bandBytes + budget.decodeBytes + budget.tileBytes + budget.sourceCacheBytes),
                    mb(budget.sinkBytes), mb(budget.bandBytes), mb(budget.decodeBytes), mb(budget.tileBytes),
                    mb(budget.sourceCacheBytes), mb(peakCache));
    }
    return ok ? 0 : 1;
}
