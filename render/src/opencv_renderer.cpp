#include "tilefuse/renderer.hpp"
#include "tilefuse/geometry.hpp"
#include "render_common.hpp"
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

namespace tf {
using namespace detail;

double OpenCvRenderer::previewScale(int width, int height, int maxDimension) {
    if (width <= 0 || height <= 0 || maxDimension <= 0) return 1.0;
    const int largest = std::max(width, height);
    return largest > maxDimension ? static_cast<double>(maxDimension)/largest : 1.0;
}

RenderResult OpenCvRenderer::render(const PanoramaProject& project, const RenderOptions& options) const {
    RenderResult result;
    std::vector<PanoramaImage> layers;
    for (const auto& image : project.images) if (image.visible && isValidImage(image)) layers.push_back(image);
    if (layers.empty()) { result.diagnostic="Project contains no valid visible images"; return result; }
    const auto bounds = calculateCanvasBounds(layers);
    if (!bounds) { result.diagnostic="Unable to calculate composition bounds"; return result; }
    result.sourceBounds=*bounds;
    const double widthD=bounds->maxX-bounds->minX, heightD=bounds->maxY-bounds->minY;
    if (!std::isfinite(widthD) || !std::isfinite(heightD) || widthD<1 || heightD<1 ||
        widthD>std::numeric_limits<int>::max() || heightD>std::numeric_limits<int>::max()) {
        result.diagnostic="Composition dimensions are invalid or too large"; return result;
    }
    const int baseW=static_cast<int>(std::ceil(widthD)), baseH=static_cast<int>(std::ceil(heightD));
    const double scale=options.quality==RenderQuality::Preview ? previewScale(baseW,baseH,options.previewMaxDimension) : 1.0;
    const int outW=std::max(1,static_cast<int>(std::ceil(baseW*scale)));
    const int outH=std::max(1,static_cast<int>(std::ceil(baseH*scale)));
    const auto pixels=static_cast<std::uint64_t>(outW)*static_cast<std::uint64_t>(outH);
    if (pixels>options.maxOutputPixels) { result.diagnostic="Requested output exceeds maxOutputPixels; increase the limit or render a smaller composition"; return result; }
    result.renderScale=scale;

    // Accumulate in premultiplied-alpha float space. This avoids dark fringes around transparent pixels.
    const double bgA=std::clamp(options.background[3]/255.0,0.0,1.0);
    cv::Mat accum(outH,outW,CV_32FC4,cv::Scalar(
        options.background[0]/255.0*bgA, options.background[1]/255.0*bgA,
        options.background[2]/255.0*bgA, bgA));
    std::stable_sort(layers.begin(),layers.end(),[](const auto& a,const auto& b){return a.zOrder<b.zOrder;});
    for (const auto& layer : layers) {
        cv::Mat source=cv::imread(layer.sourceUri,cv::IMREAD_UNCHANGED);
        if (source.empty()) { result.diagnostic="Cannot read image: "+layer.sourceUri; return result; }
        cv::Mat bgra=toBgra(source);
        if (bgra.empty()) { result.diagnostic="Unsupported channel count: "+layer.sourceUri; return result; }
        if (bgra.cols != layer.sourceSize.width || bgra.rows != layer.sourceSize.height) {
            result.diagnostic="Decoded dimensions differ from project metadata: "+layer.sourceUri;
            return result;
        }
        const cv::Rect roi=cropRoi(layer,bgra);
        const cv::Mat srcFloat=premultipliedFloat(bgra(roi).clone(),layer.opacity);

        // Crop is applied in source coordinates; compensate the crop origin before warping.
        const Matrix3 transform=effectiveTransformMatrix(layer);
        cv::Matx33d H=toCv(transform,scale,-bounds->minX,-bounds->minY);
        cv::Matx33d cropShift(1,0,roi.x, 0,1,roi.y, 0,0,1);
        H=H*cropShift;
        cv::Mat warped;
        cv::warpPerspective(srcFloat,warped,cv::Mat(H),cv::Size(outW,outH),cv::INTER_LINEAR,cv::BORDER_CONSTANT,cv::Scalar(0,0,0,0));
        compositeOver(accum,warped);
    }
    result.image=unpremultiplyToBgra8(accum);
    if (isValidCrop({project.finalCrop.x, project.finalCrop.y,
                     project.finalCrop.x+project.finalCrop.width,
                     project.finalCrop.y+project.finalCrop.height})) {
        const int cx=std::clamp(static_cast<int>(std::floor(project.finalCrop.x*outW)),0,outW-1);
        const int cy=std::clamp(static_cast<int>(std::floor(project.finalCrop.y*outH)),0,outH-1);
        const int cr=std::clamp(static_cast<int>(std::ceil((project.finalCrop.x+project.finalCrop.width)*outW)),cx+1,outW);
        const int cb=std::clamp(static_cast<int>(std::ceil((project.finalCrop.y+project.finalCrop.height)*outH)),cy+1,outH);
        result.image=result.image(cv::Rect(cx,cy,cr-cx,cb-cy)).clone();
    }
    result.success=true;
    result.diagnostic=options.quality==RenderQuality::Preview ? "Preview rendered at adaptive resolution" : "Full-resolution render completed";
    return result;
}
} // namespace tf
