#pragma once
#include "tilefuse/memory_budget.hpp"
#include "tilefuse/output_sink.hpp"
#include "tilefuse/types.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <string>

namespace tf {

struct TiledRenderOptions {
    int tileSize{1024};                       // output tile edge in pixels
    int halo{0};                              // extra processing margin around each tile (for future filters)
    std::array<std::uint8_t, 4> background{0, 0, 0, 0}; // BGRA; alpha 0 = transparent (as RenderOptions)
    std::uint64_t maxOutputPixels{200'000'000};
    MemoryBudget memory{};                    // total, per-tile and encoder budgets; the source cache gets the rest
    // Called after each completed output row band with progress in [0,1].
    // Returning false cancels the render; the sink is aborted and no output is kept.
    std::function<bool(double progress)> progress;
};

struct TiledRenderResult {
    bool success{false};
    int width{0};
    int height{0};
    int tilesRendered{0};
    std::string diagnostic;
    MemoryPlan memory{};                      // planned bounds; set once the plan is computed
    std::uint64_t peakSourceCacheBytes{0};    // highest retained source bytes; set on success
};

// Renders a project at full resolution in tiles, streaming finished row bands to an OutputSink.
// Produces the same pixels as OpenCvRenderer::render(project, {Final}) up to the tolerance
// documented in render/tests/render_tests.cpp. Never allocates a full-canvas buffer.
// The memory plan is checked before the sink is opened, so an infeasible budget creates no file.
// Each source is decoded whole (see docs/RENDERING.md) and kept in an LRU cache within the plan.
class TileRenderer {
public:
    TiledRenderResult render(const PanoramaProject& project, OutputSink& sink,
                             const TiledRenderOptions& options = {}) const;
};

} // namespace tf
