#include "ProfileCatalogLoader.h"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>

namespace diploma::infrastructure {
namespace {

using json = nlohmann::json;

bool isImageFile(const std::filesystem::path& path) {
    const auto extension = path.extension().string();
    return extension == ".jpg"
        || extension == ".jpeg"
        || extension == ".png"
        || extension == ".bmp";
}

core::FaceProfile loadProfileMetadata(const std::filesystem::path& directory) {
    core::FaceProfile profile;
    profile.fullName = directory.filename().string();
    profile.department = "Security";
    profile.role = "Employee";
    profile.accessLevel = "Standard";
    profile.cardId = "N/A";
    profile.profileDirectory = directory;

    const auto metadataPath = directory / "profile.json";
    if (!std::filesystem::exists(metadataPath)) {
        return profile;
    }

    std::ifstream stream{metadataPath};
    if (!stream.is_open()) {
        return profile;
    }

    try {
        json document;
        stream >> document;
        profile.fullName = document.value("full_name", profile.fullName);
        profile.department = document.value("department", profile.department);
        profile.role = document.value("role", profile.role);
        profile.accessLevel = document.value("access_level", profile.accessLevel);
        profile.cardId = document.value("card_id", profile.cardId);
    } catch (...) {
        return profile;
    }

    return profile;
}

} // namespace

std::expected<std::vector<core::FaceProfile>, std::string> ProfileCatalogLoader::load(
    const std::filesystem::path& watchlistDirectory) {
    std::vector<core::FaceProfile> profiles;

    std::error_code errorCode;
    if (!std::filesystem::exists(watchlistDirectory, errorCode)) {
        return profiles;
    }

    for (const auto& directoryEntry :
         std::filesystem::directory_iterator{watchlistDirectory, errorCode}) {
        if (errorCode) {
            return std::unexpected(
                "Failed to read watchlist directory: " + errorCode.message());
        }

        if (!directoryEntry.is_directory()) {
            continue;
        }

        auto profile = loadProfileMetadata(directoryEntry.path());

        std::vector<std::filesystem::path> imagePaths;
        for (const auto& fileEntry :
             std::filesystem::directory_iterator{directoryEntry.path(), errorCode}) {
            if (errorCode) {
                return std::unexpected(
                    "Failed to read profile directory: " + errorCode.message());
            }

            if (fileEntry.is_regular_file() && isImageFile(fileEntry.path())) {
                imagePaths.push_back(fileEntry.path());
            }
        }

        if (!imagePaths.empty()) {
            std::ranges::sort(imagePaths);
            profile.previewImagePath = imagePaths.front();
            profile.referenceImagePaths = imagePaths;
        }

        profiles.push_back(std::move(profile));
    }

    std::ranges::sort(
        profiles,
        [](const core::FaceProfile& left, const core::FaceProfile& right) {
            return left.fullName < right.fullName;
        });

    return profiles;
}

} // namespace diploma::infrastructure
