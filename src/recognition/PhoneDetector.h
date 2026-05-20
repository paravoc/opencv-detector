#pragma once

#include <expected>
#include <filesystem>
#include <opencv2/core.hpp>
#include <opencv2/dnn.hpp>
#include <vector>

namespace diploma::recognition {

struct PhoneDetection {
    cv::Rect box;
    double confidence{0.0};
};

class PhoneDetector {
public:
    PhoneDetector(
        std::filesystem::path modelPath,
        double confidenceThreshold,
        double nmsThreshold);

    std::expected<void, std::string> load();
    [[nodiscard]] bool available() const noexcept;
    [[nodiscard]] std::vector<PhoneDetection> detect(const cv::Mat& frame) const;

private:
    void generateAnchors();
    [[nodiscard]] cv::Mat makeLetterboxedInput(const cv::Mat& frame, double& scale) const;

    std::filesystem::path m_modelPath;
    double m_confidenceThreshold{0.35};
    double m_nmsThreshold{0.45};
    mutable cv::dnn::Net m_net;
    std::string m_outputName;
    cv::Size m_inputSize{640, 640};
    std::vector<cv::Point2f> m_grids;
    std::vector<float> m_strides;
    bool m_loaded{false};
};

} // namespace diploma::recognition
