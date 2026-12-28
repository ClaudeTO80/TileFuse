#pragma once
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
    std::uint64_t sourceCacheBytes{256ull * 1024 * 1024}; // budget for decoded BGRA sources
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
};

// Renders a project at full resolution in tiles, streaming finished row bands to an OutputSink.
// Produces the same pixels as OpenCvRenderer::render(project, {Final}) up to the tolerance
// documented in render/tests/render_tests.cpp. Never allocates a full-canvas buffer;
// each source is decoded once (full image, see docs/RENDERING.md) and kept under sourceCacheBytes.
class TileRenderer {
public:
    TiledRenderResult render(const PanoramaProject& project, OutputSink& sink,
                             const TiledRenderOptions& options = {}) const;
};

} // namespace tf
