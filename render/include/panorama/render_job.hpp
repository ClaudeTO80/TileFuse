#pragma once
#include "panorama/tile_renderer.hpp"
#include "panorama/types.hpp"
#include <atomic>
#include <mutex>
#include <string>
#include <utility>

namespace pf {

// One tiled export. Cancellation and progress may be read or set from any thread while
// runTiledPng() is executing on another. A job object may be used for a single run.
class RenderJob {
public:
    // Requests cancellation. The running export stops at the next row-band boundary.
    void cancel() noexcept { cancelled_.store(true, std::memory_order_relaxed); }
    bool cancelled() const noexcept { return cancelled_.load(std::memory_order_relaxed); }

    // Progress in per-mille (0..1000) of output rows written. Lock-free.
    int progressPerMille() const noexcept { return progress_.load(std::memory_order_relaxed); }

    // Records a failure that happened before rendering started (for example invalid input).
    void setDiagnostic(std::string message) {
        std::lock_guard<std::mutex> lock(mutex_);
        diagnostic_ = std::move(message);
    }

    std::string diagnostic() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return diagnostic_;
    }

    // Renders the project to a PNG file at outputPath. Blocking.
    // Options other than progress and cancellation are taken from `options`.
    bool runTiledPng(const PanoramaProject& project, const std::string& outputPath,
                     TiledRenderOptions options = {});

private:
    std::atomic<bool> cancelled_{false};
    std::atomic<int> progress_{0};
    mutable std::mutex mutex_;
    std::string diagnostic_;
};

} // namespace pf
