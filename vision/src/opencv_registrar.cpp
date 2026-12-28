#include "panorama/registrar.hpp"
#include <opencv2/calib3d.hpp>
#include <opencv2/features2d.hpp>
#include <opencv2/imgproc.hpp>

namespace pf {
OpenCvRegistrar::OpenCvRegistrar(RegistrationOptions options) : options_(options) {}
RegistrationResult OpenCvRegistrar::registerPair(const cv::Mat& a, const cv::Mat& b) const {
    RegistrationResult result;
    if (a.empty() || b.empty()) { result.diagnostic = "Input image is empty"; return result; }
    cv::Mat grayA, grayB;
    if (a.channels()==1) grayA=a; else cv::cvtColor(a, grayA, cv::COLOR_BGR2GRAY);
    if (b.channels()==1) grayB=b; else cv::cvtColor(b, grayB, cv::COLOR_BGR2GRAY);
    auto detector = cv::ORB::create(options_.maxFeatures);
    std::vector<cv::KeyPoint> kpA, kpB; cv::Mat descA, descB;
    detector->detectAndCompute(grayA, cv::noArray(), kpA, descA);
    detector->detectAndCompute(grayB, cv::noArray(), kpB, descB);
    result.keypointsA=static_cast<int>(kpA.size()); result.keypointsB=static_cast<int>(kpB.size());
    if (descA.empty() || descB.empty()) { result.diagnostic="Insufficient visual features"; return result; }
    cv::BFMatcher matcher(cv::NORM_HAMMING);
    std::vector<std::vector<cv::DMatch>> knn; matcher.knnMatch(descB, descA, knn, 2);
    std::vector<cv::Point2f> src, dst;
    for (const auto& pair : knn) if (pair.size()==2 && pair[0].distance < options_.ratioThreshold*pair[1].distance) {
        src.push_back(kpB[pair[0].queryIdx].pt); dst.push_back(kpA[pair[0].trainIdx].pt);
    }
    result.matches=static_cast<int>(src.size());
    if (src.size()<static_cast<size_t>(options_.minimumInliers)) { result.diagnostic="Not enough reliable feature matches"; return result; }
    cv::Mat inlierMask;
    cv::Mat h=cv::findHomography(src,dst,cv::RANSAC,options_.ransacReprojectionThreshold,inlierMask);
    if (h.empty()) { result.diagnostic="Homography estimation failed"; return result; }
    for (int i=0;i<inlierMask.rows;++i) if (inlierMask.at<unsigned char>(i)) ++result.inliers;
    result.inlierRatio = result.matches ? static_cast<double>(result.inliers)/result.matches : 0.0;
    if (result.inliers < options_.minimumInliers) { result.diagnostic="RANSAC rejected too many matches"; return result; }
    // Adaptive first implementation: use affine when it explains the inliers nearly as well;
    // otherwise retain the projective model. Cylindrical warping is a separate projection stage.
    cv::Mat affineMask; cv::Mat affine=cv::estimateAffinePartial2D(src,dst,affineMask,cv::RANSAC,options_.ransacReprojectionThreshold);
    int affineInliers=0;
    if (!affine.empty()) for (int i=0;i<affineMask.rows;++i) if (affineMask.at<unsigned char>(i)) ++affineInliers;
    if (!affine.empty() && affineInliers >= static_cast<int>(0.92*result.inliers)) {
        result.model=ProjectionType::Affine;
        result.transform.v={affine.at<double>(0,0),affine.at<double>(0,1),affine.at<double>(0,2),
                            affine.at<double>(1,0),affine.at<double>(1,1),affine.at<double>(1,2),0,0,1};
    } else {
        result.model=ProjectionType::Perspective;
        cv::Mat hd; h.convertTo(hd,CV_64F);
        for (int r=0;r<3;++r) for (int c=0;c<3;++c) result.transform.v[r*3+c]=hd.at<double>(r,c);
    }
    result.success=true; result.diagnostic="Registration estimated; review alignment before applying";
    return result;
}
}
