#pragma once

#include "../core/AppConfig.h"

#include <expected>
#include <filesystem>
#include <string>

namespace diploma::infrastructure {

class ConfigLoader {
public:
    static std::expected<core::AppConfig, std::string> load(const std::filesystem::path& configPath);
    static std::expected<void, std::string> save(
        const core::AppConfig& config,
        const std::filesystem::path& configPath);
};

} // namespace diploma::infrastructure
