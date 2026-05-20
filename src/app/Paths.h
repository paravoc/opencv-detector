#pragma once

#include <filesystem>

namespace diploma::app {

class Paths {
public:
    static std::filesystem::path projectRoot();
    static std::filesystem::path configPath();
    static std::filesystem::path stylePath();
};

} // namespace diploma::app
