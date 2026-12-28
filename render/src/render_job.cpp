#include "panorama/render_job.hpp"
#include "panorama/png_file_sink.hpp"

namespace pf {

bool RenderJob::runTiledPng(const PanoramaProject& project, const std::string& outputPath,
                            TiledRenderOptions options) {
    progress_.store(0, std::memory_order_relaxed);
    options.progress = [this](double fraction) {
        progress_.store(static_cast<int>(fraction * 1000.0), std::memory_order_relaxed);
        return !cancelled();
    };
    PngFileSink sink(outputPath);
    const TiledRenderResult result = TileRenderer{}.render(project, sink, options);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        diagnostic_ = result.diagnostic;
    }
    if (result.success) progress_.store(1000, std::memory_order_relaxed);
    return result.success;
}

} // namespace pf
