#include "PhoneDetector.h"

#include <algorithm>
#include <cmath>
#include <opencv2/imgproc.hpp>
#include <sstream>
#include <utility>

namespace diploma::recognition {
namespace {

constexpr int kCellPhoneClassId = 67;
constexpr int kYoloClassCount = 80;
constexpr int kYoloBoxValues = 5;
constexpr double kLetterboxFill = 114.0;

cv::Rect clampRect(const cv::Rect& rect, const cv::Size& bounds) {
    const int x1 = std::clamp(rect.x, 0, std::max(0, bounds.width - 1));
    const int y1 = std::clamp(rect.y, 0, std::max(0, bounds.height - 1));
    const int x2 = std::clamp(rect.x + rect.width, 0, bounds.width);
    const int y2 = std::clamp(rect.y + rect.height, 0, bounds.height);
    return {x1, y1, std::max(0, x2 - x1), std::max(0, y2 - y1)};
}

} // namespace

PhoneDetector::PhoneDetector(
    std::filesystem::path modelPath,
    double confidenceThreshold,
    double nmsThreshold)
    : m_modelPath(std::move(modelPath)),
      m_confidenceThreshold(confidenceThreshold),
      m_nmsThreshold(nmsThreshold) {
    generateAnchors();
}

std::expected<void, std::string> PhoneDetector::load() {
    m_loaded = false;
    if (m_modelPath.empty()) {
        return std::unexpected("phone detector model path is empty");
    }

    if (!std::filesystem::exists(m_modelPath)) {
        return std::unexpected("phone detector model was not found: " + m_modelPath.string());
    }

    try {
        m_net = cv::dnn::readNet(m_modelPath.string());
    } catch (const cv::Exception& exception) {
        return std::unexpected(
            std::string{"failed to load phone detector ONNX model "}
            + m_modelPath.string()
            + ": "
            + exception.what());
    }

    if (m_net.empty()) {
        return std::unexpected("phone detector ONNX model is empty: " + m_modelPath.string());
    }

    m_net.setPreferableBackend(cv::dnn::DNN_BACKEND_OPENCV);
    m_net.setPreferableTarget(cv::dnn::DNN_TARGET_CPU);

    try {
        const auto outputNames = m_net.getUnconnectedOutLayersNames();
        if (!outputNames.empty()) {
            m_outputName = outputNames.front();
        }
    } catch (...) {
        m_outputName.clear();
    }

    m_loaded = true;
    return {};
}

bool PhoneDetector::available() const noexcept {
    return m_loaded && !m_net.empty();
}

std::vector<PhoneDetection> PhoneDetector::detect(const cv::Mat& frame) const {
    if (!available() || frame.empty()) {
        return {};
    }

    double scale = 1.0;
    const auto input = makeLetterboxedInput(frame, scale);
    if (input.empty() || scale <= 0.0) {
        return {};
    }

    const auto blob = cv::dnn::blobFromImage(
        input,
        1.0,
        m_inputSize,
        cv::Scalar{},
        true,
        false,
        CV_32F);

    m_net.setInput(blob);
    cv::Mat output = m_outputName.empty() ? m_net.forward() : m_net.forward(m_outputName);
    if (output.empty()) {
        return {};
    }

    const int predictionCount = output.dims >= 3 ? output.size[1] : output.rows;
    cv::Mat predictions = output.reshape(1, predictionCount);
    if (predictions.cols < kYoloBoxValues + kYoloClassCount) {
        return {};
    }

    const int rowCount = std::min<int>(
        predictions.rows,
        static_cast<int>(std::min(m_grids.size(), m_strides.size())));
    std::vector<cv::Rect> boxes;
    std::vector<float> confidences;
    boxes.reserve(rowCount / 32);
    confidences.reserve(rowCount / 32);

    for (int row = 0; row < rowCount; ++row) {
        const float* values = predictions.ptr<float>(row);
        const float objectness = values[4];
        const float classScore = values[kYoloBoxValues + kCellPhoneClassId];
        const float confidence = objectness * classScore;
        if (confidence < static_cast<float>(m_confidenceThreshold)) {
            continue;
        }

        const float stride = m_strides[static_cast<std::size_t>(row)];
        const cv::Point2f grid = m_grids[static_cast<std::size_t>(row)];
        const float centerX = (values[0] + grid.x) * stride;
        const float centerY = (values[1] + grid.y) * stride;
        const float width = std::exp(values[2]) * stride;
        const float height = std::exp(values[3]) * stride;

        const double x1 = (static_cast<double>(centerX) - static_cast<double>(width) / 2.0) / scale;
        const double y1 = (static_cast<double>(centerY) - static_cast<double>(height) / 2.0) / scale;
        const double x2 = (static_cast<double>(centerX) + static_cast<double>(width) / 2.0) / scale;
        const double y2 = (static_cast<double>(centerY) + static_cast<double>(height) / 2.0) / scale;

        const cv::Rect box{
            static_cast<int>(std::lround(x1)),
            static_cast<int>(std::lround(y1)),
            static_cast<int>(std::lround(x2 - x1)),
            static_cast<int>(std::lround(y2 - y1))};
        const auto clampedBox = clampRect(box, frame.size());
        if (clampedBox.area() <= 0) {
            continue;
        }

        boxes.push_back(clampedBox);
        confidences.push_back(confidence);
    }

    std::vector<int> keep;
    cv::dnn::NMSBoxes(
        boxes,
        confidences,
        static_cast<float>(m_confidenceThreshold),
        static_cast<float>(m_nmsThreshold),
        keep);

    std::vector<PhoneDetection> detections;
    detections.reserve(keep.size());
    for (const auto index : keep) {
        detections.push_back(
            PhoneDetection{
                boxes[static_cast<std::size_t>(index)],
                static_cast<double>(confidences[static_cast<std::size_t>(index)])});
    }

    return detections;
}

void PhoneDetector::generateAnchors() {
    m_grids.clear();
    m_strides.clear();

    for (const int stride : {8, 16, 32}) {
        const int width = m_inputSize.width / stride;
        const int height = m_inputSize.height / stride;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                m_grids.emplace_back(static_cast<float>(x), static_cast<float>(y));
                m_strides.push_back(static_cast<float>(stride));
            }
        }
    }
}

cv::Mat PhoneDetector::makeLetterboxedInput(const cv::Mat& frame, double& scale) const {
    if (frame.empty()) {
        return {};
    }

    scale = std::min(
        static_cast<double>(m_inputSize.width) / static_cast<double>(frame.cols),
        static_cast<double>(m_inputSize.height) / static_cast<double>(frame.rows));
    if (scale <= 0.0) {
        return {};
    }

    cv::Mat resized;
    cv::resize(
        frame,
        resized,
        cv::Size{
            std::max(1, static_cast<int>(std::lround(static_cast<double>(frame.cols) * scale))),
            std::max(1, static_cast<int>(std::lround(static_cast<double>(frame.rows) * scale)))},
        0.0,
        0.0,
        cv::INTER_LINEAR);

    cv::Mat padded(m_inputSize, CV_8UC3, cv::Scalar::all(kLetterboxFill));
    resized.copyTo(padded(cv::Rect{0, 0, resized.cols, resized.rows}));
    return padded;
}

} // namespace diploma::recognition
