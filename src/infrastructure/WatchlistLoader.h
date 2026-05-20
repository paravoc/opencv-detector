#pragma once

#include "../core/AppConfig.h"
#include "../core/FaceProfile.h"

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace diploma::infrastructure {

class WatchlistLoader {
public:
    static std::expected<std::vector<core::FaceProfile>, std::string> load(
        const core::AppConfig& config);
    static std::expected<std::vector<core::FaceProfile>, std::string> loadProfileDirectory(
        const core::AppConfig& config,
        const std::filesystem::path& profileDirectory);
};

} // namespace diploma::infrastructure
