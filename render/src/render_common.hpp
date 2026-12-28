// Internal helpers shared by the full-frame and tiled renderers.
// Keeping one definition guarantees both paths apply identical geometry and colour rules.
#pragma once
#include "tilefuse/geometry.hpp"
#include "tilefuse/types.hpp"
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>
#include <vector>

namespace tf::detail {

// Converts a decoded image to 4-channel BGRA. Returns an empty Mat for unsupported channel counts.
inline cv::Mat toBgra(const cv::Mat& src) {
    cv::Mat out;
    if (src.channels() == 4) out = src;
    else if (src.channels() == 3) cv::cvtColor(src, out, cv::COLOR_BGR2BGRA);
    else if (src.channels() == 1) cv::cvtColor(src, out, cv::COLOR_GRAY2BGRA);
    return out;
}

// Maps layer-source pixels to global output grid pixels: scale, then translate by the canvas origin.
// Output grid coordinates are relative to the canvas minimum, so (0,0) is the top-left canvas corner.
inline cv::Matx33d toCv(const Matrix3& m, double scale, double tx, double ty) {
    cv::Matx33d out;
    for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) out(r, c) = m.v[r * 3 + c];
    cv::Matx33d canvasScale(scale, 0, tx * scale, 0, scale, ty * scale, 0, 0, 1);
    return canvasScale * out;
}

// Source-space rectangle (in the uncropped decoded image) selected by the layer crop, clamped to bounds.
inline cv::Rect cropRoi(const PanoramaImage& layer, const cv::Mat& bgra) {
    const int x0 = static_cast<int>(std::floor(layer.crop.left * bgra.cols));
    const int y0 = static_cast<int>(std::floor(layer.crop.top * bgra.rows));
    const int x1 = static_cast<int>(std::ceil(layer.crop.right * bgra.cols));
    const int y1 = static_cast<int>(std::ceil(layer.crop.bottom * bgra.rows));
    const int cx = std::clamp(x0, 0, bgra.cols - 1), cy = std::clamp(y0, 0, bgra.rows - 1);
    return cv::Rect(cx, cy, std::max(1, std::min(bgra.cols, x1) - cx), std::max(1, std::min(bgra.rows, y1) - cy));
}

// Premultiplied-alpha float RGBA of a BGRA8 region, with layer opacity applied to alpha and colour.
inline cv::Mat premultipliedFloat(const cv::Mat& bgraRegion, double opacity) {
    cv::Mat srcFloat;
    bgraRegion.convertTo(srcFloat, CV_32FC4, 1.0 / 255.0);
    std::vector<cv::Mat> channels;
    cv::split(srcFloat, channels);
    cv::Mat alpha = channels[3];
    alpha *= opacity;
    for (int c = 0; c < 3; ++c) cv::multiply(channels[c], alpha, channels[c]);
    channels[3] = alpha;
    cv::merge(channels, srcFloat);
    return srcFloat;
}

// Source-over compositing of a premultiplied layer onto a premultiplied accumulator (in place).
inline void compositeOver(cv::Mat& accum, const cv::Mat& layer) {
    std::vector<cv::Mat> wc, ac;
    cv::split(layer, wc);
    cv::split(accum, ac);
    cv::Mat invA;
    cv::subtract(cv::Scalar::all(1.0), wc[3], invA);
    for (int c = 0; c < 4; ++c) {
        cv::Mat keep;
        cv::multiply(ac[c], invA, keep);
        cv::add(keep, wc[c], ac[c]);
    }
    cv::merge(ac, accum);
}

// Un-premultiplies a float RGBA accumulator and converts it to BGRA8 (rounding, saturating).
inline cv::Mat unpremultiplyToBgra8(const cv::Mat& accum) {
    std::vector<cv::Mat> ch;
    cv::split(accum, ch);
    cv::Mat safeAlpha;
    cv::max(ch[3], 1e-6, safeAlpha);
    for (int c = 0; c < 3; ++c) cv::divide(ch[c], safeAlpha, ch[c]);
    cv::Mat merged;
    cv::merge(ch, merged);
    cv::Mat out;
    merged.convertTo(out, CV_8UC4, 255.0);
    return out;
}

} // namespace tf::detail
