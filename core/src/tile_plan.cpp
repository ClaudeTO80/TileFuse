#include "tilefuse/tile_plan.hpp"
#include <algorithm>
#include <stdexcept>
#include <cstdint>
namespace tf {
TilePlan makeTilePlan(int width,int height,int tileSize,int overlap) {
    if(width<=0||height<=0) throw std::invalid_argument("Canvas dimensions must be positive");
    if(tileSize<=0) throw std::invalid_argument("Tile size must be positive");
    if(overlap<0||static_cast<std::int64_t>(overlap)*2>=tileSize) throw std::invalid_argument("Overlap must be non-negative and less than half the tile size");
    TilePlan p; p.canvasWidth=width;p.canvasHeight=height;p.tileSize=tileSize;p.overlap=overlap;
    for(std::int64_t y=0;y<height;y+=tileSize) for(std::int64_t x=0;x<width;x+=tileSize) {
        const int ix=static_cast<int>(x),iy=static_cast<int>(y);
        TileRect out{ix,iy,static_cast<int>(std::min<std::int64_t>(tileSize,width-x)),static_cast<int>(std::min<std::int64_t>(tileSize,height-y))};
        const int px=static_cast<int>(std::max<std::int64_t>(0,x-overlap));
        const int py=static_cast<int>(std::max<std::int64_t>(0,y-overlap));
        const int pr=static_cast<int>(std::min<std::int64_t>(width,x+out.width+overlap));
        const int pb=static_cast<int>(std::min<std::int64_t>(height,y+out.height+overlap));
        p.tiles.push_back({out,{px,py,pr-px,pb-py}});
    }
    return p;
}
} // namespace tf
