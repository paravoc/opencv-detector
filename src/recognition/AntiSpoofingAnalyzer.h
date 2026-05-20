#pragma once

#include "../core/AppConfig.h"
#include "DisplaySpoofDetector.h"
#include "PhoneDetector.h"

#include <expected>
#include <filesystem>
#include <opencv2/core.hpp>
#include <opencv2/dnn.hpp>
#include <string>
#include <vector>

namespace diploma::recognition {

enum class LivenessStatus {
    Unavailable,
    Live,
    SpoofSuspected
};

struct LivenessResult {
    LivenessStatus status{LivenessStatus::Unavailable};
    double liveScore{0.0};
    double spoofScore{0.0};
    double screenScore{0.0};
    double displayScore{0.0};
    double phoneScore{0.0};
    std::string reason;

    [[nodiscard]] bool spoofSuspected() const noexcept {
        return status == LivenessStatus::SpoofSuspected;
    }
};

class AntiSpoofingAnalyzer {
public:
    explicit AntiSpoofingAnalyzer(core::AntiSpoofingConfig config);

    std::expected<void, std::string> load();
    [[nodiscard]] bool available() const noexcept;
    [[nodiscard]] bool enabled() const noexcept;
    [[nodiscard]] bool blockSpoofedFaces() const noexcept;

    [[nodiscard]] LivenessResult analyze(const cv::Mat& frame, const cv::Rect& faceBox) const;

private:
    struct ModelRuntime {
        std::filesystem::path path;
        double cropScale{1.0};
        mutable cv::dnn::Net net;
        std::string outputName;
        bool loaded{false};
    };

    [[nodiscard]] cv::Mat cropFace(const cv::Mat& frame, const cv::Rect& faceBox, double cropScale) const;
    [[nodiscard]] std::pair<double, double> predictScores(
        const cv::Mat& faceCrop,
        const ModelRuntime& runtime) const;
    [[nodiscard]] double detectScreenAttack(const cv::Mat& frame, const cv::Rect& faceBox) const;
    [[nodiscard]] double detectPhoneAttack(const cv::Mat& frame, const cv::Rect& faceBox) const;
    [[nodiscard]] std::expected<ModelRuntime, std::string> loadRuntime(
        const std::filesystem::path& path,
        double cropScale) const;

    core::AntiSpoofingConfig m_config;
    std::vector<ModelRuntime> m_models;
    DisplaySpoofDetector m_displaySpoofDetector;
    PhoneDetector m_phoneDetector;
    cv::Size m_inputSize{80, 80};
    bool m_loaded{false};
};

} // namespace diploma::recognition
