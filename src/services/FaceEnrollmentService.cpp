#include "FaceEnrollmentService.h"

#include "../recognition/FaceDetector.h"
#include "../recognition/SimpleFaceRecognizer.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <opencv2/imgproc.hpp>

namespace diploma::services {
namespace {

double detectionScore(const cv::Rect& box, const cv::Size& frameSize) {
    const double frameCenterX = static_cast<double>(frameSize.width) * 0.5;
    const double frameCenterY = static_cast<double>(frameSize.height) * 0.5;
    const double boxCenterX = static_cast<double>(box.x) + static_cast<double>(box.width) * 0.5;
    const double boxCenterY = static_cast<double>(box.y) + static_cast<double>(box.height) * 0.5;

    const double dx = boxCenterX - frameCenterX;
    const double dy = boxCenterY - frameCenterY;
    const double distance = std::sqrt(dx * dx + dy * dy);
    const double maxDistance =
        std::sqrt(frameCenterX * frameCenterX + frameCenterY * frameCenterY);
    const double normalizedDistance = maxDistance > 0.0 ? distance / maxDistance : 0.0;

    return static_cast<double>(box.area()) * (1.0 - normalizedDistance * 0.35);
}

} // namespace

std::expected<cv::Mat, std::string> FaceEnrollmentService::extractReferenceFace(
    const cv::Mat& image,
    const core::DetectionConfig& detectionConfig) {
    if (image.empty()) {
        return std::unexpected("Reference image is empty.");
    }

    recognition::FaceDetector detector;
    const auto detectorResult = detector.load(detectionConfig.cascadePath);
    if (!detectorResult.has_value()) {
        return std::unexpected("Face detector is unavailable: " + detectorResult.error());
    }

    const auto minFaceSize = std::max(48, detectionConfig.minFaceSize / 2);
    const auto detections = detector.detect(image, minFaceSize);
    if (detections.empty()) {
        return std::unexpected(
            "No face was detected. Use a frontal photo with one clear face.");
    }

    const auto bestDetection = std::max_element(
        detections.begin(),
        detections.end(),
        [&image](const auto& left, const auto& right) {
            return detectionScore(left.boundingBox, image.size())
                < detectionScore(right.boundingBox, image.size());
        });

    if (bestDetection == detections.end() || bestDetection->faceImage.empty()) {
        return std::unexpected("Failed to prepare reference face crop.");
    }

    const auto alignedFace =
        recognition::SimpleFaceRecognizer::alignFace(image, bestDetection->recognizerBox);
    if (!alignedFace.empty()) {
        return alignedFace;
    }

    return bestDetection->faceImage.clone();
}

std::expected<QImage, std::string> FaceEnrollmentService::extractReferenceFace(
    const QImage& image,
    const core::DetectionConfig& detectionConfig) {
    if (image.isNull()) {
        return std::unexpected("Reference image is empty.");
    }

    const auto faceResult = extractReferenceFaceMat(image, detectionConfig);
    if (!faceResult.has_value()) {
        return std::unexpected(faceResult.error());
    }

    return bgrToQImage(faceResult.value());
}

std::expected<cv::Mat, std::string> FaceEnrollmentService::extractReferenceFaceMat(
    const QImage& image,
    const core::DetectionConfig& detectionConfig) {
    if (image.isNull()) {
        return std::unexpected("Reference image is empty.");
    }

    return extractReferenceFace(qImageToBgr(image), detectionConfig);
}

cv::Mat FaceEnrollmentService::qImageToBgr(const QImage& image) {
    if (image.isNull()) {
        return {};
    }

    const auto converted = image.convertToFormat(QImage::Format_BGR888);
    cv::Mat wrapped(
        converted.height(),
        converted.width(),
        CV_8UC3,
        const_cast<uchar*>(converted.bits()),
        converted.bytesPerLine());
    return wrapped.clone();
}

QImage FaceEnrollmentService::bgrToQImage(const cv::Mat& image) {
    if (image.empty()) {
        return {};
    }

    cv::Mat rgb;
    if (image.channels() == 4) {
        cv::cvtColor(image, rgb, cv::COLOR_BGRA2RGBA);
        return QImage(
                   rgb.data,
                   rgb.cols,
                   rgb.rows,
                   static_cast<int>(rgb.step),
                   QImage::Format_RGBA8888)
            .copy();
    }

    cv::cvtColor(image, rgb, cv::COLOR_BGR2RGB);
    return QImage(
               rgb.data,
               rgb.cols,
               rgb.rows,
               static_cast<int>(rgb.step),
               QImage::Format_RGB888)
        .copy();
}

} // namespace diploma::services
