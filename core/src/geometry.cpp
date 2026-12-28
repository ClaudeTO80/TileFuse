#include "tilefuse/geometry.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace tf {
Vec2 transformPoint(const Matrix3& m, Vec2 p) {
    const auto& a = m.v;
    const double w = a[6]*p.x + a[7]*p.y + a[8];
    if (std::abs(w) < 1e-12) return {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN()};
    return {(a[0]*p.x + a[1]*p.y + a[2])/w, (a[3]*p.x + a[4]*p.y + a[5])/w};
}
Matrix3 multiply(const Matrix3& a, const Matrix3& b) {
    Matrix3 out; out.v.fill(0.0);
    for (int r=0;r<3;++r) for (int c=0;c<3;++c) for (int k=0;k<3;++k)
        out.v[r*3+c] += a.v[r*3+k] * b.v[k*3+c];
    return out;
}
bool isValidCrop(const CropRegion& c) {
    return std::isfinite(c.left) && std::isfinite(c.top) && std::isfinite(c.right) && std::isfinite(c.bottom)
        && c.left >= 0.0 && c.top >= 0.0 && c.right <= 1.0 && c.bottom <= 1.0
        && c.right > c.left && c.bottom > c.top;
}
std::optional<CanvasBounds> calculateCanvasBounds(const std::vector<PanoramaImage>& images) {
    CanvasBounds b{std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
                   std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    bool found = false;
    for (const auto& image : images) {
        if (!image.visible || !isValidImage(image)) continue;
        // Pixel-aligned crop edges: the same floor/ceil rule that selects the pixels in the renderers,
        // so the canvas origin coincides with the first kept pixel even for fractional crop edges.
        const double x0 = std::floor(image.crop.left * image.sourceSize.width);
        const double y0 = std::floor(image.crop.top * image.sourceSize.height);
        const double x1 = std::ceil(image.crop.right * image.sourceSize.width);
        const double y1 = std::ceil(image.crop.bottom * image.sourceSize.height);
        const auto transform = effectiveTransformMatrix(image);
        const Vec2 corners[] = {{x0,y0},{x1,y0},{x1,y1},{x0,y1}};
        for (const auto corner : corners) {
            const auto p = transformPoint(transform, corner);
            if (!std::isfinite(p.x) || !std::isfinite(p.y)) continue;
            b.minX = std::min(b.minX, p.x); b.maxX = std::max(b.maxX, p.x);
            b.minY = std::min(b.minY, p.y); b.maxY = std::max(b.maxY, p.y);
            found = true;
        }
    }
    if (!found || !(b.maxX > b.minX) || !(b.maxY > b.minY)) return std::nullopt;
    return b;
}

Matrix3 userTransformMatrix(const PanoramaImage& image) {
    const double rad = image.transform.rotationDegrees * 3.14159265358979323846 / 180.0;
    const double c = std::cos(rad), sn = std::sin(rad);
    const double sx = image.transform.scaleX, sy = image.transform.scaleY;
    const double cx = image.sourceSize.width * 0.5, cy = image.sourceSize.height * 0.5;
    Matrix3 toOrigin; toOrigin.v = {1,0,-cx, 0,1,-cy, 0,0,1};
    Matrix3 linear; linear.v = {c*sx,-sn*sy,0, sn*sx,c*sy,0, 0,0,1};
    Matrix3 toCanvas; toCanvas.v = {1,0,image.transform.offsetX, 0,1,image.transform.offsetY, 0,0,1};
    return multiply(toCanvas, multiply(linear, toOrigin));
}
Matrix3 effectiveTransformMatrix(const PanoramaImage& image) {
    return multiply(userTransformMatrix(image), image.transform.registration);
}
std::optional<RectD> sourceCropPixels(const PanoramaImage& image) {
    if (!isValidImage(image)) return std::nullopt;
    return RectD{image.crop.left * image.sourceSize.width,
                 image.crop.top * image.sourceSize.height,
                 (image.crop.right-image.crop.left) * image.sourceSize.width,
                 (image.crop.bottom-image.crop.top) * image.sourceSize.height};
}
bool isValidImage(const PanoramaImage& image) {
    return image.sourceSize.width > 0 && image.sourceSize.height > 0 && isValidCrop(image.crop)
        && std::isfinite(image.transform.offsetX) && std::isfinite(image.transform.offsetY)
        && std::isfinite(image.transform.scaleX) && std::isfinite(image.transform.scaleY)
        && image.transform.scaleX > 0.0 && image.transform.scaleY > 0.0
        && std::isfinite(image.transform.rotationDegrees)
        && std::isfinite(image.opacity) && image.opacity >= 0.0 && image.opacity <= 1.0
        && std::all_of(image.transform.registration.v.begin(), image.transform.registration.v.end(),
                       [](double value) { return std::isfinite(value); });
}

}
