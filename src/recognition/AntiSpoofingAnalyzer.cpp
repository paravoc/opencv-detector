#include "AntiSpoofingAnalyzer.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <opencv2/imgproc.hpp>
#include <sstream>
#include <utility>
#include <vector>

namespace diploma::recognition {
namespace {

constexpr int kMinimumClassCount = 2;
constexpr int kRealClassIndex = 1;
constexpr double kScreenSearchScale = 5.0;
constexpr double kMinimumScreenToFaceAreaRatio = 1.4;
constexpr double kMaximumScreenToFaceAreaRatio = 55.0;
constexpr double kMinimumScreenAspect = 1.15;
constexpr double kMaximumScreenAspect = 3.2;
constexpr int kDarkDeviceThreshold = 105;
constexpr double kMinimumLineDensity = 0.055;

double safeExp(double value) {
    return std::exp(std::clamp(value, -80.0, 80.0));
}

cv::Rect clampRect(const cv::Rect& rect, const cv::Size& bounds) {
    const int x1 = std::clamp(rect.x, 0, std::max(0, bounds.width - 1));
    const int y1 = std::clamp(rect.y, 0, std::max(0, bounds.height - 1));
    const int x2 = std::clamp(rect.x + rect.width, 0, bounds.width);
    const int y2 = std::clamp(rect.y + rect.height, 0, bounds.height);
    return {x1, y1, std::max(0, x2 - x1), std::max(0, y2 - y1)};
}

cv::Rect scaleRectAroundCenter(const cv::Rect& rect, double scale, const cv::Size& bounds) {
    const double centerX = static_cast<double>(rect.x) + static_cast<double>(rect.width) / 2.0;
    const double centerY = static_cast<double>(rect.y) + static_cast<double>(rect.height) / 2.0;
    const double width = static_cast<double>(rect.width) * scale;
    const double height = static_cast<double>(rect.height) * scale;
    return clampRect(
        cv::Rect{
            static_cast<int>(std::lround(centerX - width / 2.0)),
            static_cast<int>(std::lround(centerY - height / 2.0)),
            static_cast<int>(std::lround(width)),
            static_cast<int>(std::lround(height))},
        bounds);
}

cv::Rect translateRect(const cv::Rect& rect, const cv::Point& offset) {
    return {rect.x - offset.x, rect.y - offset.y, rect.width, rect.height};
}

double facePhoneOverlapRatio(const cv::Rect& faceBox, const cv::Rect& phoneBox) {
    const auto intersection = faceBox & phoneBox;
    if (faceBox.area() <= 0 || intersection.area() <= 0) {
        return 0.0;
    }

    return static_cast<double>(intersection.area()) / static_cast<double>(faceBox.area());
}

double scoreRectangularDeviceCandidate(
    const cv::Rect& rectangle,
    double contourArea,
    const cv::Point& faceCenter,
    double faceArea,
    bool rectangleLike) {
    if (!rectangle.contains(faceCenter)) {
        return 0.0;
    }

    const double rectangleArea = static_cast<double>(rectangle.area());
    if (rectangleArea <= 0.0) {
        return 0.0;
    }

    const double areaRatio = rectangleArea / faceArea;
    if (areaRatio < kMinimumScreenToFaceAreaRatio || areaRatio > kMaximumScreenToFaceAreaRatio) {
        return 0.0;
    }

    const double aspectRatio =
        static_cast<double>(std::max(rectangle.width, rectangle.height))
        / static_cast<double>(std::max(1, std::min(rectangle.width, rectangle.height)));
    if (aspectRatio < kMinimumScreenAspect || aspectRatio > kMaximumScreenAspect) {
        return 0.0;
    }

    const double rectangularity = std::clamp(contourArea / rectangleArea, 0.0, 1.0);
    const double areaScore = std::clamp((areaRatio - kMinimumScreenToFaceAreaRatio) / 4.5, 0.0, 1.0);
    const double aspectScore = std::clamp((aspectRatio - 1.0) / 1.0, 0.0, 1.0);
    const double shapeScore = rectangleLike ? 0.35 : 0.0;
    return std::clamp(
        shapeScore + rectangularity * 0.35 + areaScore * 0.18 + aspectScore * 0.12,
        0.0,
        1.0);
}

double rectangleContourScore(
    const cv::Mat& binary,
    const cv::Point& faceCenter,
    double faceArea,
    bool requireConvexPolygon) {
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(binary, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

    double bestScore = 0.0;
    for (const auto& contour : contours) {
        const double contourArea = cv::contourArea(contour);
        if (contourArea <= faceArea * 0.8) {
            continue;
        }

        const auto rectangle = cv::boundingRect(contour);
        std::vector<cv::Point> polygon;
        cv::approxPolyDP(contour, polygon, cv::arcLength(contour, true) * 0.035, true);
        const bool rectangleLike =
            polygon.size() >= 4
            && polygon.size() <= 9
            && (!requireConvexPolygon || cv::isContourConvex(polygon));

        bestScore = std::max(
            bestScore,
            scoreRectangularDeviceCandidate(
                rectangle,
                contourArea,
                faceCenter,
                faceArea,
                rectangleLike));
    }

    return bestScore;
}

double darkDeviceScore(const cv::Mat& gray, const cv::Rect& localFaceBox, const cv::Point& faceCenter) {
    cv::Mat darkMask;
    cv::threshold(gray, darkMask, kDarkDeviceThreshold, 255, cv::THRESH_BINARY_INV);

    const auto faceMaskRect = clampRect(localFaceBox, gray.size());
    if (faceMaskRect.area() > 0) {
        cv::rectangle(darkMask, faceMaskRect, cv::Scalar{0}, cv::FILLED);
    }

    cv::morphologyEx(
        darkMask,
        darkMask,
        cv::MORPH_CLOSE,
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size{17, 17}));
    cv::morphologyEx(
        darkMask,
        darkMask,
        cv::MORPH_DILATE,
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size{7, 7}));

    return rectangleContourScore(
        darkMask,
        faceCenter,
        static_cast<double>(localFaceBox.area()),
        false);
}

double verticalBorderScore(const cv::Mat& edges, const cv::Rect& localFaceBox) {
    const cv::Rect band = clampRect(
        cv::Rect{
            localFaceBox.x - localFaceBox.width * 2,
            localFaceBox.y - localFaceBox.height / 2,
            localFaceBox.width * 5,
            localFaceBox.height * 2},
        edges.size());
    if (band.width <= localFaceBox.width || band.height <= 0) {
        return 0.0;
    }

    const int localLeft = std::clamp(localFaceBox.x - band.x, 0, band.width - 1);
    const int localRight = std::clamp(localFaceBox.x + localFaceBox.width - band.x, 0, band.width - 1);
    const int minGap = std::max(4, localFaceBox.width / 8);
    const int leftEnd = std::max(0, localLeft - minGap);
    const int rightStart = std::min(band.width - 1, localRight + minGap);

    double bestLeftDensity = 0.0;
    double bestRightDensity = 0.0;
    for (int column = 0; column < band.width; ++column) {
        const cv::Rect columnRect{band.x + column, band.y, 1, band.height};
        const double density = static_cast<double>(cv::countNonZero(edges(columnRect)))
            / static_cast<double>(band.height);
        if (column < leftEnd) {
            bestLeftDensity = std::max(bestLeftDensity, density);
        } else if (column > rightStart) {
            bestRightDensity = std::max(bestRightDensity, density);
        }
    }

    if (bestLeftDensity < kMinimumLineDensity || bestRightDensity < kMinimumLineDensity) {
        return 0.0;
    }

    const double leftScore = std::clamp(bestLeftDensity / 0.20, 0.0, 1.0);
    const double rightScore = std::clamp(bestRightDensity / 0.20, 0.0, 1.0);
    return std::min(leftScore, rightScore);
}

double darkRingScore(const cv::Mat& gray, const cv::Rect& localFaceBox) {
    const auto ringRect = scaleRectAroundCenter(localFaceBox, 1.75, gray.size());
    if (ringRect.area() <= localFaceBox.area()) {
        return 0.0;
    }

    cv::Mat ringMask = cv::Mat::zeros(gray.size(), CV_8U);
    cv::rectangle(ringMask, ringRect, cv::Scalar{255}, cv::FILLED);
    cv::rectangle(ringMask, clampRect(localFaceBox, gray.size()), cv::Scalar{0}, cv::FILLED);

    cv::Mat darkMask;
    cv::threshold(gray, darkMask, kDarkDeviceThreshold, 255, cv::THRESH_BINARY_INV);
    cv::bitwise_and(darkMask, ringMask, darkMask);

    const double ringArea = static_cast<double>(cv::countNonZero(ringMask));
    if (ringArea <= 0.0) {
        return 0.0;
    }

    const double darkRatio = static_cast<double>(cv::countNonZero(darkMask)) / ringArea;
    return std::clamp((darkRatio - 0.18) / 0.42, 0.0, 1.0);
}

} // namespace

AntiSpoofingAnalyzer::AntiSpoofingAnalyzer(core::AntiSpoofingConfig config)
    : m_config(std::move(config)),
      m_displaySpoofDetector(m_config.displaySearchScale),
      m_phoneDetector(
          m_config.phoneModelPath,
          m_config.phoneConfidenceThreshold,
          m_config.phoneNmsThreshold) {}

std::expected<void, std::string> AntiSpoofingAnalyzer::load() {
    m_models.clear();
    m_loaded = false;
    if (!m_config.enabled) {
        return {};
    }

    std::vector<std::string> errors;
    auto primary = loadRuntime(m_config.modelPath, m_config.cropScale);
    if (primary.has_value()) {
        m_models.push_back(std::move(primary.value()));
    } else {
        errors.push_back(primary.error());
    }

    auto secondary = loadRuntime(m_config.secondaryModelPath, m_config.secondaryCropScale);
    if (secondary.has_value()) {
        m_models.push_back(std::move(secondary.value()));
    } else {
        errors.push_back(secondary.error());
    }

    if (m_config.phoneDetectionEnabled) {
        const auto phoneDetector = m_phoneDetector.load();
        if (!phoneDetector.has_value()) {
            errors.push_back(phoneDetector.error());
        }
    }

    m_loaded = !m_models.empty() || m_phoneDetector.available();
    if (!m_loaded) {
        std::ostringstream message;
        message << "anti-spoofing has no loaded ONNX models";
        for (const auto& error : errors) {
            message << "; " << error;
        }
        return std::unexpected(message.str());
    }

    return {};
}

bool AntiSpoofingAnalyzer::available() const noexcept {
    return m_loaded && (!m_models.empty() || m_phoneDetector.available());
}

bool AntiSpoofingAnalyzer::enabled() const noexcept {
    return m_config.enabled;
}

bool AntiSpoofingAnalyzer::blockSpoofedFaces() const noexcept {
    return m_config.blockSpoofedFaces;
}

LivenessResult AntiSpoofingAnalyzer::analyze(const cv::Mat& frame, const cv::Rect& faceBox) const {
    if (!m_config.enabled) {
        return {LivenessStatus::Unavailable, 0.0, 0.0, 0.0, 0.0, 0.0, "anti-spoofing disabled"};
    }

    const double screenScore = detectScreenAttack(frame, faceBox);
    const auto displayResult = m_config.displayDetectionEnabled
        ? m_displaySpoofDetector.analyze(frame, faceBox)
        : DisplaySpoofResult{};
    const double displayScore = displayResult.score;
    const double phoneScore = detectPhoneAttack(frame, faceBox);
    double spoofScore = 0.0;
    double liveScore = 0.0;
    std::string warning;
    try {
        int modelCount = 0;
        if (available()) {
            for (const auto& model : m_models) {
                const auto faceCrop = cropFace(frame, faceBox, model.cropScale);
                if (faceCrop.empty()) {
                    continue;
                }

                const auto scores = predictScores(faceCrop, model);
                spoofScore += scores.first;
                liveScore += scores.second;
                ++modelCount;
            }

            if (modelCount > 0) {
                spoofScore /= static_cast<double>(modelCount);
                liveScore /= static_cast<double>(modelCount);
            } else {
                warning = "anti-spoofing face crop is empty for all ensemble models";
            }
        } else {
            warning = "anti-spoofing model unavailable";
        }

        const bool modelSpoof =
            spoofScore >= m_config.spoofThreshold
            || (liveScore > 0.0 && liveScore < m_config.liveThreshold && spoofScore > liveScore);
        const bool screenSpoof =
            m_config.screenCheckEnabled && screenScore >= m_config.screenThreshold;
        const bool displaySpoof =
            m_config.displayDetectionEnabled && displayScore >= m_config.displayThreshold;
        const bool phoneSpoof =
            m_config.phoneDetectionEnabled && phoneScore >= m_config.phoneConfidenceThreshold;

        if (modelSpoof || screenSpoof || displaySpoof || phoneSpoof) {
            std::ostringstream reason;
            if (modelSpoof) {
                reason << "model spoof score=" << static_cast<int>(std::lround(spoofScore * 100.0))
                       << "% live score=" << static_cast<int>(std::lround(liveScore * 100.0)) << "%";
            }
            if (screenSpoof) {
                if (reason.tellp() > 0) {
                    reason << "; ";
                }
                reason << "phone/screen rectangle score="
                       << static_cast<int>(std::lround(screenScore * 100.0)) << "%";
            }
            if (displaySpoof) {
                if (reason.tellp() > 0) {
                    reason << "; ";
                }
                reason << "display/photo carrier score="
                       << static_cast<int>(std::lround(displayScore * 100.0)) << "%";
                if (!displayResult.reason.empty()) {
                    reason << " (" << displayResult.reason << ")";
                }
            }
            if (phoneSpoof) {
                if (reason.tellp() > 0) {
                    reason << "; ";
                }
                reason << "cell phone detector score="
                       << static_cast<int>(std::lround(phoneScore * 100.0)) << "%";
            }
            return {
                LivenessStatus::SpoofSuspected,
                liveScore,
                spoofScore,
                screenScore,
                displayScore,
                phoneScore,
                reason.str()
            };
        }

        if (!warning.empty() && screenScore <= 0.0 && displayScore <= 0.0 && phoneScore <= 0.0) {
            return {LivenessStatus::Unavailable, liveScore, spoofScore, screenScore, displayScore, phoneScore, warning};
        }

        return {LivenessStatus::Live, liveScore, spoofScore, screenScore, displayScore, phoneScore, "live face"};
    } catch (const cv::Exception& exception) {
        return {LivenessStatus::Unavailable, liveScore, spoofScore, screenScore, displayScore, phoneScore, exception.what()};
    } catch (const std::exception& exception) {
        return {LivenessStatus::Unavailable, liveScore, spoofScore, screenScore, displayScore, phoneScore, exception.what()};
    }
}

cv::Mat AntiSpoofingAnalyzer::cropFace(
    const cv::Mat& frame,
    const cv::Rect& faceBox,
    double cropScale) const {
    if (frame.empty() || faceBox.width <= 0 || faceBox.height <= 0) {
        return {};
    }

    const double boxWidth = static_cast<double>(faceBox.width);
    const double boxHeight = static_cast<double>(faceBox.height);
    const double boundedScale = std::min({
        std::max(1.0, cropScale),
        static_cast<double>(frame.rows - 1) / boxHeight,
        static_cast<double>(frame.cols - 1) / boxWidth});

    const double newWidth = boxWidth * boundedScale;
    const double newHeight = boxHeight * boundedScale;
    const double centerX = static_cast<double>(faceBox.x) + boxWidth / 2.0;
    const double centerY = static_cast<double>(faceBox.y) + boxHeight / 2.0;

    double left = centerX - newWidth / 2.0;
    double top = centerY - newHeight / 2.0;
    double right = centerX + newWidth / 2.0;
    double bottom = centerY + newHeight / 2.0;

    if (left < 0.0) {
        right -= left;
        left = 0.0;
    }
    if (top < 0.0) {
        bottom -= top;
        top = 0.0;
    }
    if (right > static_cast<double>(frame.cols - 1)) {
        left -= right - static_cast<double>(frame.cols - 1);
        right = static_cast<double>(frame.cols - 1);
    }
    if (bottom > static_cast<double>(frame.rows - 1)) {
        top -= bottom - static_cast<double>(frame.rows - 1);
        bottom = static_cast<double>(frame.rows - 1);
    }

    const int x1 = std::max(0, static_cast<int>(left));
    const int y1 = std::max(0, static_cast<int>(top));
    const int x2 = std::min(frame.cols - 1, static_cast<int>(right));
    const int y2 = std::min(frame.rows - 1, static_cast<int>(bottom));
    const cv::Rect cropRect{x1, y1, std::max(1, x2 - x1 + 1), std::max(1, y2 - y1 + 1)};
    cv::Mat crop = frame(cropRect).clone();
    cv::resize(crop, crop, m_inputSize, 0.0, 0.0, cv::INTER_AREA);
    return crop;
}

std::pair<double, double> AntiSpoofingAnalyzer::predictScores(
    const cv::Mat& faceCrop,
    const ModelRuntime& runtime) const {
    cv::Mat blob = cv::dnn::blobFromImage(
        faceCrop,
        1.0,
        m_inputSize,
        cv::Scalar{},
        false,
        false,
        CV_32F);

    runtime.net.setInput(blob);

    cv::Mat output = runtime.outputName.empty()
        ? runtime.net.forward()
        : runtime.net.forward(runtime.outputName);
    output = output.reshape(1, 1);
    if (output.total() < kMinimumClassCount) {
        return {0.0, 0.0};
    }

    std::vector<double> logits;
    logits.reserve(output.total());
    for (int index = 0; index < output.cols; ++index) {
        logits.push_back(static_cast<double>(output.at<float>(0, index)));
    }

    const double maxLogit = *std::max_element(logits.begin(), logits.end());
    std::vector<double> probabilities;
    probabilities.reserve(logits.size());
    for (const auto logit : logits) {
        probabilities.push_back(safeExp(logit - maxLogit));
    }

    const double denominator = std::accumulate(probabilities.begin(), probabilities.end(), 0.0);
    if (denominator <= 0.0) {
        return {0.0, 0.0};
    }

    for (auto& probability : probabilities) {
        probability /= denominator;
    }

    const double liveScore = probabilities.size() > kRealClassIndex ? probabilities[kRealClassIndex] : 0.0;
    double spoofScore = 0.0;
    for (std::size_t index = 0; index < probabilities.size(); ++index) {
        if (index == kRealClassIndex) {
            continue;
        }
        spoofScore = std::max(spoofScore, probabilities[index]);
    }

    return {spoofScore, liveScore};
}

std::expected<AntiSpoofingAnalyzer::ModelRuntime, std::string> AntiSpoofingAnalyzer::loadRuntime(
    const std::filesystem::path& path,
    double cropScale) const {
    if (path.empty()) {
        return std::unexpected("model path is empty");
    }

    if (!std::filesystem::exists(path)) {
        return std::unexpected("model was not found: " + path.string());
    }

    ModelRuntime runtime;
    runtime.path = path;
    runtime.cropScale = cropScale;

    try {
        runtime.net = cv::dnn::readNetFromONNX(path.string());
    } catch (const cv::Exception& exception) {
        return std::unexpected(
            std::string{"failed to load ONNX model "} + path.string() + ": " + exception.what());
    }

    if (runtime.net.empty()) {
        return std::unexpected("ONNX model is empty: " + path.string());
    }

    try {
        const auto outputNames = runtime.net.getUnconnectedOutLayersNames();
        if (!outputNames.empty()) {
            runtime.outputName = outputNames.front();
        }
    } catch (...) {
        runtime.outputName.clear();
    }

    runtime.loaded = true;
    return runtime;
}

double AntiSpoofingAnalyzer::detectScreenAttack(const cv::Mat& frame, const cv::Rect& faceBox) const {
    if (!m_config.screenCheckEnabled || frame.empty() || faceBox.width <= 0 || faceBox.height <= 0) {
        return 0.0;
    }

    const auto searchRect = scaleRectAroundCenter(faceBox, kScreenSearchScale, frame.size());
    if (searchRect.width <= faceBox.width || searchRect.height <= faceBox.height) {
        return 0.0;
    }

    cv::Mat gray;
    const cv::Mat searchFrame = frame(searchRect);
    if (searchFrame.channels() == 4) {
        cv::cvtColor(searchFrame, gray, cv::COLOR_BGRA2GRAY);
    } else if (searchFrame.channels() == 3) {
        cv::cvtColor(searchFrame, gray, cv::COLOR_BGR2GRAY);
    } else {
        gray = searchFrame.clone();
    }

    cv::GaussianBlur(gray, gray, cv::Size{5, 5}, 0.0);

    cv::Mat edges;
    cv::Canny(gray, edges, 45.0, 135.0);
    cv::morphologyEx(
        edges,
        edges,
        cv::MORPH_CLOSE,
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size{5, 5}));

    const cv::Rect localFaceBox = translateRect(faceBox, searchRect.tl());
    const cv::Point faceCenter{
        localFaceBox.x + localFaceBox.width / 2,
        localFaceBox.y + localFaceBox.height / 2};
    const double faceArea = static_cast<double>(faceBox.area());

    const double edgeRectangleScore = rectangleContourScore(edges, faceCenter, faceArea, true);
    const double darkBodyScore = darkDeviceScore(gray, localFaceBox, faceCenter);
    const double borderScore = verticalBorderScore(edges, localFaceBox);
    const double ringScore = darkRingScore(gray, localFaceBox);

    return std::clamp(
        std::max({edgeRectangleScore, darkBodyScore, borderScore * 0.85, ringScore * 0.65}),
        0.0,
        1.0);
}

double AntiSpoofingAnalyzer::detectPhoneAttack(const cv::Mat& frame, const cv::Rect& faceBox) const {
    if (!m_config.phoneDetectionEnabled
        || !m_phoneDetector.available()
        || frame.empty()
        || faceBox.width <= 0
        || faceBox.height <= 0) {
        return 0.0;
    }

    const cv::Point faceCenter{
        faceBox.x + faceBox.width / 2,
        faceBox.y + faceBox.height / 2};

    double bestScore = 0.0;
    for (const auto& detection : m_phoneDetector.detect(frame)) {
        const bool containsFaceCenter = detection.box.contains(faceCenter);
        const double overlapRatio = facePhoneOverlapRatio(faceBox, detection.box);
        if (!containsFaceCenter && overlapRatio < m_config.phoneFaceOverlapThreshold) {
            continue;
        }

        const double overlapBoost = std::clamp(overlapRatio / 0.5, 0.0, 1.0) * 0.12;
        bestScore = std::max(bestScore, std::min(1.0, detection.confidence + overlapBoost));
    }

    return bestScore;
}

} // namespace diploma::recognition
