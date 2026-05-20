#include "SnapshotService.h"

#include <cctype>
#include <chrono>
#include <iomanip>
#include <opencv2/imgcodecs.hpp>
#include <sstream>
#include <system_error>

namespace diploma::services {
namespace {

std::string makeTimestamp() {
    const auto now = std::chrono::system_clock::now();
    const auto timeValue = std::chrono::system_clock::to_time_t(now);
    std::tm localTime{};
#ifdef _WIN32
    localtime_s(&localTime, &timeValue);
#else
    localtime_r(&timeValue, &localTime);
#endif

    std::ostringstream stream;
    stream << std::put_time(&localTime, "%Y%m%d_%H%M%S");
    return stream.str();
}

} // namespace

SnapshotService::SnapshotService(std::filesystem::path outputDirectory)
    : m_outputDirectory(std::move(outputDirectory)) {
    std::error_code errorCode;
    std::filesystem::create_directories(m_outputDirectory, errorCode);
}

std::expected<std::filesystem::path, std::string> SnapshotService::save(
    const cv::Mat& frame,
    const std::string& cameraName,
    const std::string& personName) const {
    return saveImage(frame, cameraName, personName, "snapshot");
}

std::expected<std::filesystem::path, std::string> SnapshotService::savePortrait(
    const cv::Mat& frame,
    const std::string& cameraName,
    const std::string& personName) const {
    return saveImage(frame, cameraName, personName, "portrait");
}

std::expected<std::filesystem::path, std::string> SnapshotService::saveImage(
    const cv::Mat& frame,
    const std::string& cameraName,
    const std::string& personName,
    const std::string& prefix) const {
    if (frame.empty()) {
        return std::unexpected("Cannot save empty frame");
    }

    const auto fileName =
        sanitize(prefix) + "_" + sanitize(cameraName) + "_" + sanitize(personName) + "_"
        + makeTimestamp() + ".jpg";
    const auto filePath = m_outputDirectory / fileName;

    std::error_code errorCode;
    std::filesystem::create_directories(m_outputDirectory, errorCode);
    if (errorCode) {
        return std::unexpected(
            "Failed to prepare snapshot directory: " + errorCode.message());
    }

    try {
        if (!cv::imwrite(filePath.string(), frame)) {
            return std::unexpected("Failed to save snapshot to " + filePath.string());
        }
    } catch (const cv::Exception& exception) {
        return std::unexpected(
            "Snapshot write failed: " + std::string{exception.what()});
    }

    return filePath;
}

std::string SnapshotService::sanitize(const std::string& rawValue) {
    std::string sanitized;
    sanitized.reserve(rawValue.size());

    for (const auto character : rawValue) {
        if (std::isalnum(static_cast<unsigned char>(character))) {
            sanitized.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
        } else if (character == ' ' || character == '-' || character == '_') {
            sanitized.push_back('_');
        }
    }

    if (sanitized.empty()) {
        return "item";
    }
    return sanitized;
}

} // namespace diploma::services
