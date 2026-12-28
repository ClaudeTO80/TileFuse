#pragma once
#include "panorama/types.hpp"
#include <opencv2/core.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace pf {
enum class RenderQuality { Preview, Final };
struct RenderOptions {
    RenderQuality quality{RenderQuality::Preview};
    int previewMaxDimension{2048};
    std::uint64_t maxOutputPixels{12'000'000};
    cv::Scalar background{0, 0, 0, 0}; // BGRA; alpha=0 means transparent
};
struct RenderResult {
    bool success{false};
    cv::Mat image; // BGRA, owned by result
    CanvasBounds sourceBounds{};
    double renderScale{1.0};
    std::string diagnostic;
};
class OpenCvRenderer {
public:
    RenderResult render(const PanoramaProject& project, const RenderOptions& options = {}) const;
    static double previewScale(int canvasWidth, int canvasHeight, int maxDimension);
};
} // namespace pf
