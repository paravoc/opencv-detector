#pragma once

#include "../core/AppConfig.h"

#include <QImage>

#include <expected>
#include <opencv2/core.hpp>
#include <string>

namespace diploma::services {

class FaceEnrollmentService {
public:
    static std::expected<cv::Mat, std::string> extractReferenceFace(
        const cv::Mat& image,
        const core::DetectionConfig& detectionConfig);

    static std::expected<cv::Mat, std::string> extractReferenceFaceMat(
        const QImage& image,
        const core::DetectionConfig& detectionConfig);

    static std::expected<QImage, std::string> extractReferenceFace(
        const QImage& image,
        const core::DetectionConfig& detectionConfig);

private:
    static cv::Mat qImageToBgr(const QImage& image);
    static QImage bgrToQImage(const cv::Mat& image);
};

} // namespace diploma::services
