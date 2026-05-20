#include "Paths.h"

#include <cstdlib>
#include <memory>
#include <system_error>

namespace diploma::app {

std::filesystem::path Paths::projectRoot() {
    return std::filesystem::path{DIPLOMA_PROJECT_SOURCE_DIR};
}

std::filesystem::path Paths::configPath() {
#ifdef _WIN32
    char* overridePathBuffer = nullptr;
    std::size_t overridePathLength = 0;
    if (_dupenv_s(&overridePathBuffer, &overridePathLength, "DIPLOMA_CONFIG_PATH") == 0
        && overridePathBuffer != nullptr && overridePathLength > 1) {
        const std::unique_ptr<char, decltype(&std::free)> holder{overridePathBuffer, &std::free};
        return std::filesystem::path{holder.get()};
    }
    std::free(overridePathBuffer);
#else
    if (const char* overridePath = std::getenv("DIPLOMA_CONFIG_PATH");
        overridePath != nullptr && *overridePath != '\0') {
        return std::filesystem::path{overridePath};
    }
#endif

    return projectRoot() / "config" / "app_config.yaml";
}

std::filesystem::path Paths::stylePath() {
    return projectRoot() / "assets" / "styles" / "dark_dashboard.qss";
}

} // namespace diploma::app
