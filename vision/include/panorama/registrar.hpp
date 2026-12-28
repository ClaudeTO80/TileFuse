#pragma once
#include "panorama/types.hpp"
#include <opencv2/core.hpp>
#include <string>
#include <vector>
namespace pf {
struct RegistrationOptions {
    int maxFeatures{5000};
    float ratioThreshold{0.75f};
    double ransacReprojectionThreshold{3.0};
    int minimumInliers{12};
};
struct RegistrationResult {
    bool success{false};
    Matrix3 transform{}; // maps image B coordinates into image A coordinates
    ProjectionType model{ProjectionType::Perspective};
    int keypointsA{0}, keypointsB{0}, matches{0}, inliers{0};
    double inlierRatio{0.0};
    std::string diagnostic;
};
class OpenCvRegistrar {
public:
    explicit OpenCvRegistrar(RegistrationOptions options = {});
    RegistrationResult registerPair(const cv::Mat& imageA, const cv::Mat& imageB) const;
private:
    RegistrationOptions options_;
};
}
