#pragma once

#include "../core/FaceProfile.h"

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace diploma::infrastructure {

class ProfileCatalogLoader {
public:
    static std::expected<std::vector<core::FaceProfile>, std::string> load(
        const std::filesystem::path& watchlistDirectory);
};

} // namespace diploma::infrastructure
