#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace pf {

struct Vec2 { double x{0.0}; double y{0.0}; };
struct Size2i { int width{0}; int height{0}; };
struct RectD { double x{0.0}; double y{0.0}; double width{1.0}; double height{1.0}; };

// Row-major 3x3 projective transform. Coordinates are in canvas pixel units.
struct Matrix3 {
    std::array<double, 9> v{1,0,0, 0,1,0, 0,0,1};
    static Matrix3 identity() { return {}; }
};

struct ImageTransform {
    double offsetX{0.0};
    double offsetY{0.0};
    double scaleX{1.0};
    double scaleY{1.0};
    double rotationDegrees{0.0};
    Matrix3 registration{}; // estimated transform, kept separate from user controls
};

struct CropRegion {
    // Normalized source coordinates, [0,1]. Right/bottom are exclusive edges.
    double left{0.0};
    double top{0.0};
    double right{1.0};
    double bottom{1.0};
};

enum class LayoutType : std::uint8_t { Horizontal, Vertical, Mixed };
enum class ProjectionType : std::uint8_t { Affine, Perspective, Cylindrical };

struct PanoramaImage {
    std::string id;
    std::string sourceUri; // URI/path, never an Android Bitmap pointer
    Size2i sourceSize{};
    ImageTransform transform{};
    CropRegion crop{};
    int zOrder{0};
    double opacity{1.0};
    bool visible{true};
};

struct PanoramaProject {
    std::uint32_t schemaVersion{1};
    std::string id;
    LayoutType layout{LayoutType::Horizontal};
    ProjectionType preferredProjection{ProjectionType::Perspective};
    std::vector<PanoramaImage> images;
    RectD finalCrop{}; // normalized against computed canvas bounds
    bool autoCrop{false};
};

struct CanvasBounds { double minX{0}; double minY{0}; double maxX{0}; double maxY{0}; };

} // namespace pf
