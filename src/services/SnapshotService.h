#pragma once

#include <expected>
#include <filesystem>
#include <opencv2/core.hpp>
#include <string>

namespace diploma::services {

class SnapshotService {
public:
    explicit SnapshotService(std::filesystem::path outputDirectory);

    std::expected<std::filesystem::path, std::string> save(
        const cv::Mat& frame,
        const std::string& cameraName,
        const std::string& personName) const;

    std::expected<std::filesystem::path, std::string> savePortrait(
        const cv::Mat& frame,
        const std::string& cameraName,
        const std::string& personName) const;

private:
    std::expected<std::filesystem::path, std::string> saveImage(
        const cv::Mat& frame,
        const std::string& cameraName,
        const std::string& personName,
        const std::string& prefix) const;
    static std::string sanitize(const std::string& rawValue);

    std::filesystem::path m_outputDirectory;
};

} // namespace diploma::services
