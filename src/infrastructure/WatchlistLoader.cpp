#include "WatchlistLoader.h"

#include "../recognition/FaceDetector.h"
#include "../recognition/SimpleFaceRecognizer.h"

#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <opencv2/imgcodecs.hpp>
#include <algorithm>
#include <iterator>

namespace diploma::infrastructure {
namespace {

using json = nlohmann::json;

bool isImageFile(const std::filesystem::path& path) {
    const auto extension = path.extension().string();
    return extension == ".jpg" || extension == ".jpeg" || extension == ".png" || extension == ".bmp";
}

core::FaceProfile loadMetadata(
    const std::filesystem::path& directory,
    const std::filesystem::path& previewImagePath) {
    core::FaceProfile profile;
    profile.fullName = directory.filename().string();
    profile.department = "Security";
    profile.role = "Employee";
    profile.accessLevel = "Standard";
    profile.cardId = "N/A";
    profile.profileDirectory = directory;
    profile.previewImagePath = previewImagePath;

    const auto metadataPath = directory / "profile.json";
    if (!std::filesystem::exists(metadataPath)) {
        return profile;
    }

    std::ifstream stream{metadataPath};
    if (!stream.is_open()) {
        return profile;
    }

    json document;
    try {
        stream >> document;
    } catch (...) {
        return profile;
    }

    profile.fullName = document.value("full_name", profile.fullName);
    profile.department = document.value("department", profile.department);
    profile.role = document.value("role", profile.role);
    profile.accessLevel = document.value("access_level", profile.accessLevel);
    profile.cardId = document.value("card_id", profile.cardId);
    return profile;
}

std::vector<core::FaceProfile> loadProfileDirectoryEntries(
    const core::AppConfig& config,
    recognition::FaceDetector& detector,
    bool detectorReady,
    const std::filesystem::path& directory) {
    std::vector<core::FaceProfile> profiles;

    if (!std::filesystem::is_directory(directory)) {
        return profiles;
    }

    std::vector<std::filesystem::path> imagePaths;
    for (const auto& fileEntry : std::filesystem::directory_iterator{directory}) {
        if (fileEntry.is_regular_file() && isImageFile(fileEntry.path())) {
            imagePaths.push_back(fileEntry.path());
        }
    }

    if (imagePaths.empty()) {
        return profiles;
    }

    std::ranges::sort(imagePaths);

    auto baseProfile = loadMetadata(directory, imagePaths.front());
    baseProfile.referenceImagePaths = imagePaths;
    for (const auto& imagePath : imagePaths) {
        cv::Mat image = cv::imread(imagePath.string(), cv::IMREAD_COLOR);
        if (image.empty()) {
            continue;
        }

        cv::Mat faceCrop = image;
        cv::Mat recognizerBox;
        if (detectorReady) {
            const auto detections =
                detector.detect(image, std::max(48, config.detection.minFaceSize / 2));
            if (!detections.empty()) {
                const auto bestDetection = std::max_element(
                    detections.begin(),
                    detections.end(),
                    [&image](const auto& left, const auto& right) {
                        const auto imageArea = image.cols * image.rows;
                        const auto leftArea = left.boundingBox.area();
                        const auto rightArea = right.boundingBox.area();
                        return std::abs(imageArea - leftArea) > std::abs(imageArea - rightArea);
                    });
                if (bestDetection != detections.end()) {
                    faceCrop = bestDetection->faceImage;
                    recognizerBox = bestDetection->recognizerBox;
                }
            }
        }

        auto embedding = !recognizerBox.empty()
            ? recognition::SimpleFaceRecognizer::computeEmbedding(image, recognizerBox)
            : recognition::SimpleFaceRecognizer::computeEmbedding(faceCrop);
        if (!embedding.empty()) {
            auto profile = baseProfile;
            profile.embedding = std::move(embedding);
            profile.embeddingSourcePath = imagePath;
            profiles.push_back(std::move(profile));
        }
    }

    return profiles;
}

} // namespace

std::expected<std::vector<core::FaceProfile>, std::string> WatchlistLoader::load(
    const core::AppConfig& config) {
    std::vector<core::FaceProfile> profiles;

    if (!std::filesystem::exists(config.storage.watchlistDirectory)) {
        std::filesystem::create_directories(config.storage.watchlistDirectory);
        return profiles;
    }

    recognition::FaceDetector detector;
    const auto detectorReady = detector.load(config.detection.cascadePath).has_value();

    for (const auto& directoryEntry : std::filesystem::directory_iterator{config.storage.watchlistDirectory}) {
        if (!directoryEntry.is_directory()) {
            continue;
        }

        auto directoryProfiles =
            loadProfileDirectoryEntries(config, detector, detectorReady, directoryEntry.path());
        profiles.insert(
            profiles.end(),
            std::make_move_iterator(directoryProfiles.begin()),
            std::make_move_iterator(directoryProfiles.end()));
    }

    return profiles;
}

std::expected<std::vector<core::FaceProfile>, std::string> WatchlistLoader::loadProfileDirectory(
    const core::AppConfig& config,
    const std::filesystem::path& profileDirectory) {
    std::vector<core::FaceProfile> profiles;

    if (!std::filesystem::exists(profileDirectory)) {
        return profiles;
    }

    recognition::FaceDetector detector;
    const auto detectorReady = detector.load(config.detection.cascadePath).has_value();
    try {
        profiles = loadProfileDirectoryEntries(config, detector, detectorReady, profileDirectory);
    } catch (const std::exception& exception) {
        return std::unexpected(
            "Failed to load profile directory: " + std::string{exception.what()});
    } catch (...) {
        return std::unexpected("Failed to load profile directory: unknown error.");
    }

    return profiles;
}

} // namespace diploma::infrastructure
