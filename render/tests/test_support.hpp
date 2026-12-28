// Shared fixtures for render tests and benchmarks. Synthetic images only; no user photographs.
#pragma once
#include "panorama/types.hpp"
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <cstdint>
#include <filesystem>
#include <string>

namespace pf::testsupport {

// BGRA8 test pattern: colour gradients, a high-frequency checker and a semi-transparent disc,
// so interpolation, premultiplication and alpha compositing all influence the result.
inline cv::Mat makePattern(int width, int height, int seed) {
    cv::Mat img(height, width, CV_8UC4);
    const int cx = width / 2, cy = height / 2, radius = std::min(width, height) / 3;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int checker = ((((x + seed * 7) / 12) + ((y + seed * 3) / 12)) & 1) ? 230 : 25;
            const bool inDisc = (x - cx) * (x - cx) + (y - cy) * (y - cy) < radius * radius;
            img.at<cv::Vec4b>(y, x) = cv::Vec4b(
                static_cast<std::uint8_t>((x * 255) / std::max(1, width - 1)),           // B
                static_cast<std::uint8_t>((y * 255) / std::max(1, height - 1)),          // G
                static_cast<std::uint8_t>(checker),                                       // R
                static_cast<std::uint8_t>(inDisc ? 140 : 255));                           // A
        }
    }
    return img;
}

inline PanoramaImage layer(const std::string& id, const std::string& uri, int w, int h,
                           double ox, double oy, int z) {
    PanoramaImage im;
    im.id = id;
    im.sourceUri = uri;
    im.sourceSize = {w, h};
    im.transform.offsetX = ox;
    im.transform.offsetY = oy;
    im.zOrder = z;
    return im;
}

} // namespace pf::testsupport
