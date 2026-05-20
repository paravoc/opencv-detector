#include "FaceDetector.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <opencv2/core/utility.hpp>
#include <opencv2/imgproc.hpp>

namespace diploma::recognition {
namespace {

std::string resolveCascadePath(const std::filesystem::path& configuredPath) {
    if (!configuredPath.empty() && std::filesystem::exists(configuredPath)) {
        return configuredPath.string();
    }

    try {
        return cv::samples::findFile("haarcascade_frontalface_default.xml", false, false);
    } catch (...) {
        return {};
    }
}

std::string resolveOptionalCascadePath(
    const std::filesystem::path& preferredDirectory,
    const std::string& fileName) {
    if (!preferredDirectory.empty()) {
        const auto candidate = preferredDirectory / fileName;
        if (std::filesystem::exists(candidate)) {
            return candidate.string();
        }
    }

    try {
        return cv::samples::findFile(fileName, false, false);
    } catch (...) {
        return {};
    }
}

cv::Rect clampRect(const cv::Rect& rect, const cv::Size& bounds) {
    const int x = std::max(0, rect.x);
    const int y = std::max(0, rect.y);
    const int width = std::max(0, std::min(rect.width, bounds.width - x));
    const int height = std::max(0, std::min(rect.height, bounds.height - y));
    return {x, y, width, height};
}

double intersectionOverUnion(const cv::Rect& left, const cv::Rect& right) {
    const auto intersection = left & right;
    if (intersection.empty()) {
        return 0.0;
    }

    const double intersectionArea = static_cast<double>(intersection.area());
    const double unionArea =
        static_cast<double>(left.area()) + static_cast<double>(right.area()) - intersectionArea;
    if (unionArea <= 0.0) {
        return 0.0;
    }

    return intersectionArea / unionArea;
}

double laplacianVariance(const cv::Mat& region) {
    cv::Mat laplacian;
    cv::Laplacian(region, laplacian, CV_64F);

    cv::Scalar meanValue;
    cv::Scalar standardDeviation;
    cv::meanStdDev(laplacian, meanValue, standardDeviation);
    return standardDeviation[0] * standardDeviation[0];
}

bool hasEyeEvidence(
    cv::CascadeClassifier& eyeClassifier,
    const cv::Mat& grayscaleFrame,
    const cv::Rect& box) {
    if (eyeClassifier.empty() || box.width < 72 || box.height < 72) {
        return true;
    }

    const cv::Rect upperFace{
        box.x,
        box.y,
        box.width,
        std::max(1, static_cast<int>(std::lround(box.height * 0.6)))};
    const auto safeUpperFace = clampRect(upperFace, grayscaleFrame.size());
    if (safeUpperFace.width < 24 || safeUpperFace.height < 18) {
        return true;
    }

    std::vector<cv::Rect> eyes;
    eyeClassifier.detectMultiScale(
        grayscaleFrame(safeUpperFace),
        eyes,
        1.08,
        5,
        cv::CASCADE_SCALE_IMAGE,
        cv::Size(
            std::max(12, safeUpperFace.width / 8),
            std::max(10, safeUpperFace.height / 8)));

    return !eyes.empty();
}

bool passesQualityChecks(
    cv::CascadeClassifier& eyeClassifier,
    bool eyeDetectorAvailable,
    const cv::Mat& grayscaleFrame,
    const cv::Rect& box) {
    if (box.width <= 0 || box.height <= 0) {
        return false;
    }

    const double aspectRatio = static_cast<double>(box.width) / static_cast<double>(box.height);
    if (aspectRatio < 0.72 || aspectRatio > 1.38) {
        return false;
    }

    if (box.area() > grayscaleFrame.cols * grayscaleFrame.rows * 0.45) {
        return false;
    }

    const auto safeBox = clampRect(box, grayscaleFrame.size());
    if (safeBox.width < 24 || safeBox.height < 24) {
        return false;
    }

    const auto roi = grayscaleFrame(safeBox);

    cv::Scalar meanValue;
    cv::Scalar standardDeviation;
    cv::meanStdDev(roi, meanValue, standardDeviation);

    if (meanValue[0] < 24.0 || meanValue[0] > 236.0) {
        return false;
    }

    if (standardDeviation[0] < 18.0) {
        return false;
    }

    if (laplacianVariance(roi) < 55.0) {
        return false;
    }

    if (eyeDetectorAvailable && !hasEyeEvidence(eyeClassifier, grayscaleFrame, safeBox)) {
        return false;
    }

    return true;
}

cv::Rect expandFaceCrop(const cv::Rect& box, const cv::Size& frameSize) {
    const int horizontalPadding =
        std::max(4, static_cast<int>(std::lround(static_cast<double>(box.width) * 0.12)));
    const int topPadding =
        std::max(4, static_cast<int>(std::lround(static_cast<double>(box.height) * 0.18)));
    const int bottomPadding =
        std::max(4, static_cast<int>(std::lround(static_cast<double>(box.height) * 0.10)));

    return clampRect(
        cv::Rect{
            box.x - horizontalPadding,
            box.y - topPadding,
            box.width + horizontalPadding * 2,
            box.height + topPadding + bottomPadding},
        frameSize);
}

cv::Mat scaleFaceBox(const cv::Mat& faceBox, double inverseScale) {
    cv::Mat scaled = faceBox.clone();
    if (scaled.empty()) {
        return {};
    }

    for (int column = 0; column <= 13; ++column) {
        scaled.at<float>(0, column) =
            static_cast<float>(static_cast<double>(scaled.at<float>(0, column)) * inverseScale);
    }

    return scaled;
}

std::string resolveYuNetPath(const std::filesystem::path& preferredDirectory) {
    return resolveOptionalCascadePath(preferredDirectory, "face_detection_yunet_2023mar.onnx");
}

} // namespace

std::expected<void, std::string> FaceDetector::load(const std::filesystem::path& cascadePath) {
    const auto resolvedPath = resolveCascadePath(cascadePath);
    if (resolvedPath.empty()) {
        return std::unexpected(
            "Face cascade not found. Place haarcascade_frontalface_default.xml into assets/models");
    }

    if (!m_classifier.load(resolvedPath)) {
        return std::unexpected("Failed to load cascade classifier: " + resolvedPath);
    }

    m_eyeDetectorAvailable = false;
    m_eyeClassifier = cv::CascadeClassifier{};

    const auto eyeCascadePath = resolveOptionalCascadePath(
        std::filesystem::path{resolvedPath}.parent_path(),
        "haarcascade_eye_tree_eyeglasses.xml");
    if (!eyeCascadePath.empty()) {
        m_eyeDetectorAvailable = m_eyeClassifier.load(eyeCascadePath);
    }

#ifdef DIPLOMA_ENABLE_DNN_RECOGNITION
    m_yunetAvailable = false;
    m_yunetDetector.release();
    const auto yunetPath = resolveYuNetPath(std::filesystem::path{resolvedPath}.parent_path());
    if (!yunetPath.empty()) {
        try {
            m_yunetDetector = cv::FaceDetectorYN::create(
                yunetPath,
                "",
                cv::Size{320, 320},
                0.88f,
                0.30f,
                5000);
            m_yunetAvailable = !m_yunetDetector.empty();
        } catch (...) {
            m_yunetAvailable = false;
            m_yunetDetector.release();
        }
    }
#else
    m_yunetAvailable = false;
#endif

    return {};
}

std::vector<Detection> FaceDetector::detect(const cv::Mat& frame, int minFaceSize) {
    std::vector<Detection> detections;
    if (m_classifier.empty() || frame.empty()) {
        return detections;
    }

    constexpr int kMaxDetectionDimension = 720;
    const int maxDimension = std::max(frame.cols, frame.rows);
    const double scale = maxDimension > kMaxDetectionDimension
        ? static_cast<double>(kMaxDetectionDimension) / static_cast<double>(maxDimension)
        : 1.0;

    cv::Mat workingFrame = frame;
    if (scale < 1.0) {
        cv::resize(frame, workingFrame, cv::Size{}, scale, scale, cv::INTER_AREA);
    }

#ifdef DIPLOMA_ENABLE_DNN_RECOGNITION
    if (m_yunetAvailable && !m_yunetDetector.empty()) {
        try {
            m_yunetDetector->setInputSize(workingFrame.size());

            cv::Mat faces;
            m_yunetDetector->detect(workingFrame, faces);
            if (!faces.empty()) {
                for (int row = 0; row < faces.rows; ++row) {
                    cv::Mat faceBox = faces.row(row).clone();
                    const cv::Rect rawBox{
                        static_cast<int>(std::lround(faceBox.at<float>(0, 0))),
                        static_cast<int>(std::lround(faceBox.at<float>(0, 1))),
                        static_cast<int>(std::lround(faceBox.at<float>(0, 2))),
                        static_cast<int>(std::lround(faceBox.at<float>(0, 3)))};

                    if (rawBox.width < std::max(40, static_cast<int>(std::lround(minFaceSize * scale)))
                        || rawBox.height < std::max(40, static_cast<int>(std::lround(minFaceSize * scale)))) {
                        continue;
                    }

                    const auto scaledBox = clampRect(
                        cv::Rect{
                            static_cast<int>(std::lround(static_cast<double>(rawBox.x) / scale)),
                            static_cast<int>(std::lround(static_cast<double>(rawBox.y) / scale)),
                            static_cast<int>(std::lround(static_cast<double>(rawBox.width) / scale)),
                            static_cast<int>(std::lround(static_cast<double>(rawBox.height) / scale))},
                        frame.size());
                    if (scaledBox.width <= 0 || scaledBox.height <= 0) {
                        continue;
                    }

                    Detection detection;
                    detection.boundingBox = scaledBox;
                    detection.faceImage = frame(scaledBox).clone();
                    detection.recognizerBox = scaleFaceBox(faceBox, 1.0 / scale);
                    detections.push_back(std::move(detection));

                    if (detections.size() >= 8) {
                        break;
                    }
                }

                if (!detections.empty()) {
                    return detections;
                }
            }
        } catch (...) {
            // Fall back to Haar cascade below if DNN detection fails at runtime.
        }
    }
#endif

    cv::Mat grayscale;
    if (workingFrame.channels() == 4) {
        cv::cvtColor(workingFrame, grayscale, cv::COLOR_BGRA2GRAY);
    } else if (workingFrame.channels() == 3) {
        cv::cvtColor(workingFrame, grayscale, cv::COLOR_BGR2GRAY);
    } else {
        grayscale = workingFrame.clone();
    }

    cv::GaussianBlur(grayscale, grayscale, cv::Size{3, 3}, 0.0, 0.0, cv::BORDER_DEFAULT);
    auto clahe = cv::createCLAHE(2.2, cv::Size{8, 8});
    clahe->apply(grayscale, grayscale);

    std::vector<cv::Rect> boxes;
    const int scaledMinFaceSize =
        std::max(40, static_cast<int>(std::lround(static_cast<double>(minFaceSize) * scale)));
    m_classifier.detectMultiScale(
        grayscale,
        boxes,
        1.05,
        7,
        cv::CASCADE_SCALE_IMAGE,
        cv::Size(scaledMinFaceSize, scaledMinFaceSize));

    std::vector<cv::Rect> filteredBoxes;
    filteredBoxes.reserve(boxes.size());

    std::ranges::sort(
        boxes,
        [](const cv::Rect& left, const cv::Rect& right) { return left.area() > right.area(); });

    for (const auto& box : boxes) {
        if (!passesQualityChecks(m_eyeClassifier, m_eyeDetectorAvailable, grayscale, box)) {
            continue;
        }

        bool overlapsExisting = false;
        for (const auto& accepted : filteredBoxes) {
            if (intersectionOverUnion(box, accepted) > 0.35) {
                overlapsExisting = true;
                break;
            }
        }

        if (!overlapsExisting) {
            filteredBoxes.push_back(box);
        }

        if (filteredBoxes.size() >= 6) {
            break;
        }
    }

    for (const auto& box : filteredBoxes) {
        const cv::Rect scaledBox{
            static_cast<int>(std::lround(static_cast<double>(box.x) / scale)),
            static_cast<int>(std::lround(static_cast<double>(box.y) / scale)),
            static_cast<int>(std::lround(static_cast<double>(box.width) / scale)),
            static_cast<int>(std::lround(static_cast<double>(box.height) / scale))};
        const auto faceBox = expandFaceCrop(scaledBox, frame.size());
        if (faceBox.width <= 0 || faceBox.height <= 0) {
            continue;
        }

        Detection detection;
        detection.boundingBox = faceBox;
        detection.faceImage = frame(faceBox).clone();
        detections.push_back(std::move(detection));
    }

    return detections;
}

} // namespace diploma::recognition
