#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace diploma::core {

struct FaceProfile {
    std::string fullName;
    std::string department;
    std::string role;
    std::string accessLevel;
    std::string cardId;
    std::filesystem::path profileDirectory;
    std::filesystem::path previewImagePath;
    std::filesystem::path embeddingSourcePath;
    std::vector<std::filesystem::path> referenceImagePaths;
    std::vector<float> embedding;
};

struct FaceMatch {
    FaceProfile profile;
    double similarity{0.0};
};

} // namespace diploma::core
