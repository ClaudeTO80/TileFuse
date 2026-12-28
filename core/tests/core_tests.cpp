#include "tilefuse/geometry.hpp"
#include "tilefuse/project_io.hpp"
#include "tilefuse/project_history.hpp"
#include "tilefuse/tile_plan.hpp"
#include "tilefuse/version.hpp"
#include <string>
#include <cmath>
#include <iostream>
#include <cstdint>
#include <utility>
#include <stdexcept>
// Test checks are always evaluated, independently of NDEBUG (Release builds define it).
namespace {
int g_failures = 0;
}
#define CHECK(...) do { if (!(__VA_ARGS__)) { \
    std::cerr << __FILE__ << ':' << __LINE__ << ": CHECK failed: " #__VA_ARGS__ "\n"; \
    ++g_failures; } } while (0)
int main() {
    CHECK(std::string(tf::kVersion) == TF_EXPECTED_VERSION);
    tf::Matrix3 t; t.v = {1,0,12, 0,1,-4, 0,0,1};
    auto p = tf::transformPoint(t, {3,5});
    CHECK(std::abs(p.x-15)<1e-9 && std::abs(p.y-1)<1e-9);
    CHECK(tf::isValidCrop({0.1,0.1,0.9,0.9}));
    CHECK(!tf::isValidCrop({0.9,0.1,0.1,0.9}));
    tf::PanoramaImage a; a.sourceSize={100,50}; a.transform.offsetX=50; a.transform.offsetY=25;
    tf::PanoramaImage b=a; b.transform.offsetX=140;
    auto bounds=tf::calculateCanvasBounds({a,b});
    CHECK(bounds && std::abs(bounds->minX)<1e-9 && std::abs(bounds->maxX-190)<1e-9);
    auto m = tf::PanoramaImage{}; m.sourceSize={200,100}; m.transform.offsetX=100; m.transform.offsetY=50;
    m.transform.rotationDegrees=90.0; m.crop={0.1,0.2,0.9,0.8};
    CHECK(tf::isValidImage(m));
    auto center=tf::transformPoint(tf::userTransformMatrix(m), {100,50});
    CHECK(std::abs(center.x-100)<1e-9 && std::abs(center.y-50)<1e-9);
    auto crop=tf::sourceCropPixels(m);
    CHECK(crop && std::abs(crop->x-20)<1e-9 && std::abs(crop->y-20)<1e-9);
    m.opacity=1.5; CHECK(!tf::isValidImage(m));
    // Fractional crop edge: 0.1 * 45 = 4.5 px. The kept pixels start at column 4 and span 41 columns.
    // Offsets are the source centre (22.5, 10), so the left edge of column 4 lies at 4 - 22.5 = -18.5.
    tf::PanoramaImage fractional; fractional.sourceSize={45,20};
    fractional.crop={0.1,0.0,1.0,1.0};
    const auto fracBounds=tf::calculateCanvasBounds({fractional});
    CHECK(fracBounds && std::abs(fracBounds->minX-(-18.5))<1e-9 && std::abs(fracBounds->maxX-22.5)<1e-9);
    tf::PanoramaImage registered; registered.sourceSize={100,50};
    registered.transform.registration.v={1,0,25, 0,1,10, 0,0,1};
    const auto registeredBounds=tf::calculateCanvasBounds({registered});
    CHECK(registeredBounds);
    CHECK(std::abs(registeredBounds->minX-(-25.0))<1e-9);
    CHECK(std::abs(registeredBounds->maxX-75.0)<1e-9);
    CHECK(std::abs(registeredBounds->minY-(-15.0))<1e-9);
    CHECK(std::abs(registeredBounds->maxY-35.0)<1e-9);
    tf::PanoramaProject project; project.id="coast-01"; project.layout=tf::LayoutType::Mixed;
    project.preferredProjection=tf::ProjectionType::Cylindrical; project.autoCrop=true;
    tf::PanoramaImage layer; layer.id="image-1"; layer.sourceUri="/photos/coast one.jpg";
    layer.sourceSize={4000,3000}; layer.transform.offsetX=123.5; layer.transform.rotationDegrees=-1.25;
    layer.crop={0.05,0.1,0.95,0.9}; layer.opacity=0.85; layer.zOrder=3;
    layer.transform.registration.v={1,0,2,0,1,3,0,0,1}; project.images.push_back(layer);
    const auto json=tf::serializeProject(project);
    const auto loaded=tf::deserializeProject(json);
    CHECK(loaded.success && loaded.project.id==project.id);
    CHECK(loaded.project.images.size()==1);
    CHECK(loaded.project.images[0].sourceUri==layer.sourceUri);
    CHECK(std::abs(loaded.project.images[0].transform.offsetX-123.5)<1e-12);
    CHECK(std::abs(loaded.project.images[0].crop.bottom-0.9)<1e-12);
    CHECK(!tf::deserializeProject("{\"schemaVersion\":99}").success);
    CHECK(!tf::deserializeProject("not-json").success);
    auto unicodeJson=json; const auto uriPos=unicodeJson.find("/photos/coast one.jpg");
    unicodeJson.replace(uriPos,std::string("/photos/coast one.jpg").size(),"/foto/\\u00e8.jpg");
    const auto unicodeProject=tf::deserializeProject(unicodeJson);
    CHECK(unicodeProject.success && unicodeProject.project.images[0].sourceUri==u8"/foto/è.jpg");

    tf::ProjectHistory history(2); history.reset(project);
    auto edit=project; edit.images[0].transform.offsetX=200; history.commit(edit);
    CHECK(history.canUndo() && history.undo()); CHECK(history.current().images[0].transform.offsetX==123.5);
    CHECK(history.canRedo() && history.redo()); CHECK(history.current().images[0].transform.offsetX==200);
    auto edit2=history.current(); edit2.images[0].transform.offsetY=44; history.commit(edit2);
    auto edit3=history.current(); edit3.images[0].opacity=0.5; history.commit(edit3);
    auto edit4=history.current(); edit4.images[0].zOrder=9; history.commit(edit4);
    CHECK(history.undo()); CHECK(history.current().images[0].zOrder==3);
    auto branch=history.current(); branch.images[0].visible=false; history.commit(branch);
    CHECK(!history.canRedo());

    const auto tiles=tf::makeTilePlan(2500,1800,1024,64);
    CHECK(tiles.tiles.size()==6);
    CHECK(tiles.tiles.front().output.x==0 && tiles.tiles.front().processing.x==0);
    CHECK(tiles.tiles[1].output.x==1024 && tiles.tiles[1].processing.x==960);
    CHECK(tiles.tiles.back().output.width==452 && tiles.tiles.back().output.height==776);
    bool invalidTile=false; try { (void)tf::makeTilePlan(100,100,64,32); } catch(const std::invalid_argument&) { invalidTile=true; }
    CHECK(invalidTile);
    // Tile plans must cover the canvas exactly once in output space.
    for (const auto& dims : {std::pair<int,int>{1,1}, {1024,1024}, {2501,1801}, {4097,257}}) {
        const auto plan = tf::makeTilePlan(dims.first, dims.second, 512, 32);
        std::uint64_t area = 0;
        for (const auto& tile : plan.tiles) {
            CHECK(tile.output.x >= 0 && tile.output.y >= 0);
            CHECK(tile.output.width > 0 && tile.output.height > 0);
            CHECK(tile.output.x + tile.output.width <= dims.first);
            CHECK(tile.output.y + tile.output.height <= dims.second);
            CHECK(tile.processing.x <= tile.output.x && tile.processing.y <= tile.output.y);
            CHECK(tile.processing.x + tile.processing.width >= tile.output.x + tile.output.width);
            CHECK(tile.processing.y + tile.processing.height >= tile.output.y + tile.output.height);
            area += static_cast<std::uint64_t>(tile.output.width) * tile.output.height;
        }
        CHECK(area == static_cast<std::uint64_t>(dims.first) * dims.second);
    }
    // Exhaustive small-canvas coverage catches off-by-one errors at tile boundaries.
    for (int h = 1; h <= 37; ++h) {
        for (int w = 1; w <= 41; ++w) {
            for (int tileSize : {1, 2, 7, 16, 32}) {
                const int overlap = tileSize > 1 ? (tileSize - 1) / 2 : 0;
                const auto exhaustive = tf::makeTilePlan(w, h, tileSize, overlap);
                std::uint64_t covered = 0;
                for (std::size_t i = 0; i < exhaustive.tiles.size(); ++i) {
                    const auto& a = exhaustive.tiles[i].output;
                    covered += static_cast<std::uint64_t>(a.width) * a.height;
                    for (std::size_t j = i + 1; j < exhaustive.tiles.size(); ++j) {
                        const auto& b = exhaustive.tiles[j].output;
                        const bool separated = a.x + a.width <= b.x || b.x + b.width <= a.x ||
                                               a.y + a.height <= b.y || b.y + b.height <= a.y;
                        CHECK(separated);
                    }
                }
                CHECK(covered == static_cast<std::uint64_t>(w) * h);
            }
        }
    }
    bool invalidCanvas = false;
    try { (void)tf::makeTilePlan(0, 100, 64, 0); }
    catch (const std::invalid_argument&) { invalidCanvas = true; }
    CHECK(invalidCanvas);
    bool invalidOverlap = false;
    try { (void)tf::makeTilePlan(100, 100, 64, 32); }
    catch (const std::invalid_argument&) { invalidOverlap = true; }
    CHECK(invalidOverlap);
    if (g_failures) { std::cerr << g_failures << " check(s) failed\n"; return 1; }
    std::cout << "TileFuse core tests passed\n";
    return 0;
}
