#pragma once
#include <vector>
namespace tf {
struct TileRect { int x{0}; int y{0}; int width{0}; int height{0}; };
struct RenderTile {
    TileRect output;     // non-overlapping region to commit to the final image
    TileRect processing; // expanded region, clipped to canvas, for seam-safe filters
};
struct TilePlan { int canvasWidth{0}; int canvasHeight{0}; int tileSize{1024}; int overlap{0}; std::vector<RenderTile> tiles; };
TilePlan makeTilePlan(int canvasWidth, int canvasHeight, int tileSize, int overlap = 0);
} // namespace tf
