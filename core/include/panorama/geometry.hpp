#pragma once
#include "panorama/types.hpp"
#include <optional>

namespace pf {
Vec2 transformPoint(const Matrix3& m, Vec2 p);
Matrix3 multiply(const Matrix3& a, const Matrix3& b);
bool isValidCrop(const CropRegion& crop);
std::optional<CanvasBounds> calculateCanvasBounds(const std::vector<PanoramaImage>& images);
Matrix3 userTransformMatrix(const PanoramaImage& image);
Matrix3 effectiveTransformMatrix(const PanoramaImage& image);
std::optional<RectD> sourceCropPixels(const PanoramaImage& image);
bool isValidImage(const PanoramaImage& image);
}
