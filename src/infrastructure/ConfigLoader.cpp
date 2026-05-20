#include "ConfigLoader.h"

#include <fstream>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <string_view>

namespace diploma::infrastructure {
namespace {

using json = nlohmann::json;

enum class YamlSection {
    None,
    Database,
    Cameras,
    Detection,
    AntiSpoofing,
    Storage,
    Ui
};

std::string defaultProtocolForKind(core::SourceKind sourceKind) {
    switch (sourceKind) {
    case core::SourceKind::Http:
        return "http";
    case core::SourceKind::Rtsp:
        return "rtsp";
    default:
        return {};
    }
}

std::filesystem::path resolveRelative(
    const std::filesystem::path& baseDirectory,
    const std::string& rawPath) {
    const std::filesystem::path path{rawPath};
    if (path.empty() || path.is_absolute()) {
        return path;
    }
    return baseDirectory / path;
}

std::string makeRelativeIfPossible(
    const std::filesystem::path& baseDirectory,
    const std::filesystem::path& path) {
    if (path.empty()) {
        return {};
    }

    std::error_code errorCode;
    const auto relativePath = std::filesystem::relative(path, baseDirectory, errorCode);
    const auto relativeString = relativePath.generic_string();
    if (!errorCode && !relativePath.empty() && !relativeString.starts_with("..")) {
        return relativePath.generic_string();
    }

    return path.generic_string();
}

std::string lowercase(std::string value) {
    std::ranges::transform(
        value,
        value.begin(),
        [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return value;
}

std::string trim(std::string_view value) {
    std::size_t begin = 0;
    while (begin < value.size()
           && std::isspace(static_cast<unsigned char>(value[begin])) != 0) {
        ++begin;
    }

    std::size_t end = value.size();
    while (end > begin
           && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0) {
        --end;
    }

    return std::string{value.substr(begin, end - begin)};
}

std::string expandTabs(std::string value) {
    std::string expanded;
    expanded.reserve(value.size());
    for (const char character : value) {
        if (character == '\t') {
            expanded += "  ";
        } else {
            expanded.push_back(character);
        }
    }
    return expanded;
}

std::string stripYamlComment(std::string_view line) {
    bool inSingleQuotes = false;
    bool inDoubleQuotes = false;
    bool escaped = false;

    for (std::size_t index = 0; index < line.size(); ++index) {
        const char character = line[index];
        if (character == '\\' && inDoubleQuotes && !escaped) {
            escaped = true;
            continue;
        }

        if (character == '"' && !inSingleQuotes && !escaped) {
            inDoubleQuotes = !inDoubleQuotes;
        } else if (character == '\'' && !inDoubleQuotes) {
            inSingleQuotes = !inSingleQuotes;
        } else if (character == '#' && !inSingleQuotes && !inDoubleQuotes) {
            return std::string{line.substr(0, index)};
        }

        escaped = false;
    }

    return std::string{line};
}

std::size_t findUnquotedColon(std::string_view value) {
    bool inSingleQuotes = false;
    bool inDoubleQuotes = false;
    bool escaped = false;

    for (std::size_t index = 0; index < value.size(); ++index) {
        const char character = value[index];
        if (character == '\\' && inDoubleQuotes && !escaped) {
            escaped = true;
            continue;
        }

        if (character == '"' && !inSingleQuotes && !escaped) {
            inDoubleQuotes = !inDoubleQuotes;
        } else if (character == '\'' && !inDoubleQuotes) {
            inSingleQuotes = !inSingleQuotes;
        } else if (character == ':' && !inSingleQuotes && !inDoubleQuotes) {
            return index;
        }

        escaped = false;
    }

    return std::string_view::npos;
}

std::optional<std::pair<std::string, std::string>> splitKeyValue(std::string_view line) {
    const auto colonIndex = findUnquotedColon(line);
    if (colonIndex == std::string_view::npos) {
        return std::nullopt;
    }

    return std::pair<std::string, std::string>{
        trim(line.substr(0, colonIndex)),
        trim(line.substr(colonIndex + 1))
    };
}

std::string unquoteYaml(std::string value) {
    value = trim(value);
    if (value.size() < 2) {
        return value;
    }

    const char quote = value.front();
    if ((quote != '"' && quote != '\'') || value.back() != quote) {
        return value;
    }

    std::string unquoted;
    unquoted.reserve(value.size() - 2);
    for (std::size_t index = 1; index + 1 < value.size(); ++index) {
        if (quote == '"' && value[index] == '\\' && index + 1 < value.size() - 1) {
            ++index;
        }
        unquoted.push_back(value[index]);
    }

    return unquoted;
}

std::expected<bool, std::string> parseBool(std::string value) {
    value = lowercase(trim(value));
    if (value == "true") {
        return true;
    }
    if (value == "false") {
        return false;
    }
    return std::unexpected("Invalid boolean value: " + value);
}

std::expected<int, std::string> parseInt(const std::string& value) {
    try {
        return std::stoi(trim(value));
    } catch (const std::exception& exception) {
        return std::unexpected("Invalid integer value '" + value + "': " + exception.what());
    }
}

std::expected<double, std::string> parseDouble(const std::string& value) {
    try {
        return std::stod(trim(value));
    } catch (const std::exception& exception) {
        return std::unexpected("Invalid numeric value '" + value + "': " + exception.what());
    }
}

std::string quoteYamlString(const std::string& value) {
    std::string quoted;
    quoted.reserve(value.size() + 2);
    quoted.push_back('"');
    for (const char character : value) {
        if (character == '"' || character == '\\') {
            quoted.push_back('\\');
        }
        quoted.push_back(character);
    }
    quoted.push_back('"');
    return quoted;
}

void populateStructuredConnection(core::VideoSourceConfig& source, const json& item) {
    if (item.contains("connection") && item["connection"].is_object()) {
        const auto& connection = item["connection"];
        source.connection.protocol = connection.value("protocol", source.connection.protocol);
        source.connection.host = connection.value("host", source.connection.host);
        source.connection.port = connection.value("port", source.connection.port);
        source.connection.path = connection.value("path", source.connection.path);
        source.connection.username = connection.value("username", source.connection.username);
        source.connection.password = connection.value("password", source.connection.password);
    }

    source.connection.protocol = item.value("protocol", source.connection.protocol);
    source.connection.host = item.value("host", source.connection.host);
    source.connection.port = item.value("port", source.connection.port);
    source.connection.path = item.value("path", source.connection.path);
    source.connection.username = item.value("username", source.connection.username);
    source.connection.password = item.value("password", source.connection.password);
}

std::expected<core::SourceKind, std::string> parseSourceKind(const std::string& rawKind) {
    const auto normalized = lowercase(rawKind);
    if (normalized == "camera_index" || normalized == "usb") {
        return core::SourceKind::CameraIndex;
    }
    if (normalized == "http" || normalized == "https") {
        return core::SourceKind::Http;
    }
    if (normalized == "video_file") {
        return core::SourceKind::VideoFile;
    }
    if (normalized == "rtsp") {
        return core::SourceKind::Rtsp;
    }
    return std::unexpected("Unsupported source kind: " + rawKind);
}

std::expected<core::SourceKind, std::string> inferSourceKind(const json& item) {
    const auto rawKind = item.value("kind", std::string{});
    if (!rawKind.empty()) {
        return parseSourceKind(rawKind);
    }

    std::string protocol;
    if (item.contains("connection") && item["connection"].is_object()) {
        protocol = item["connection"].value("protocol", std::string{});
    }
    protocol = item.value("protocol", protocol);

    if (protocol == "http" || protocol == "https") {
        return core::SourceKind::Http;
    }
    if (protocol == "rtsp") {
        return core::SourceKind::Rtsp;
    }

    return core::SourceKind::CameraIndex;
}

std::string sourceKindToString(core::SourceKind sourceKind) {
    switch (sourceKind) {
    case core::SourceKind::CameraIndex:
        return "camera_index";
    case core::SourceKind::Http:
        return "http";
    case core::SourceKind::VideoFile:
        return "video_file";
    case core::SourceKind::Rtsp:
        return "rtsp";
    }

    return "camera_index";
}

bool looksLikeVideoPath(const std::string& rawValue) {
    if (rawValue.empty()) {
        return false;
    }

    const auto extension = lowercase(std::filesystem::path{rawValue}.extension().string());
    return extension == ".avi"
        || extension == ".mp4"
        || extension == ".mov"
        || extension == ".mkv";
}

std::expected<void, std::string> finalizeSource(
    core::VideoSourceConfig& source,
    bool hasExplicitKind,
    const std::filesystem::path& baseDirectory) {
    if (!hasExplicitKind) {
        if (!source.connection.protocol.empty()) {
            const auto inferredKind = parseSourceKind(source.connection.protocol);
            if (inferredKind.has_value()) {
                source.kind = inferredKind.value();
            }
        } else if (source.connection.isConfigured()) {
            source.kind = core::SourceKind::Http;
        } else if (looksLikeVideoPath(source.value)) {
            source.kind = core::SourceKind::VideoFile;
        }
    }

    if ((source.kind == core::SourceKind::Http || source.kind == core::SourceKind::Rtsp)
        && source.connection.protocol.empty()) {
        source.connection.protocol = defaultProtocolForKind(source.kind);
    }

    if ((source.kind == core::SourceKind::Http || source.kind == core::SourceKind::Rtsp)
        && source.value.empty()) {
        source.value = source.connection.buildUrl();
    }

    if (source.kind == core::SourceKind::VideoFile) {
        source.value = resolveRelative(baseDirectory, source.value).string();
    }

    if (source.kind == core::SourceKind::CameraIndex && source.value.empty()) {
        source.value = "0";
    }

    if (source.id <= 0) {
        return std::unexpected("Each camera entry must define a positive id.");
    }

    if (source.name.empty()) {
        source.name = "Camera " + std::to_string(source.id);
    }

    return {};
}

std::expected<void, std::string> assignSourceField(
    core::VideoSourceConfig& source,
    bool& hasExplicitKind,
    const std::string& key,
    const std::string& rawValue,
    bool insideConnection) {
    const auto value = unquoteYaml(rawValue);
    if (key == "id") {
        const auto parsed = parseInt(value);
        if (!parsed.has_value()) {
            return std::unexpected(parsed.error());
        }
        source.id = parsed.value();
        return {};
    }
    if (key == "name") {
        source.name = value;
        return {};
    }
    if (key == "kind") {
        const auto parsed = parseSourceKind(value);
        if (!parsed.has_value()) {
            return std::unexpected(parsed.error());
        }
        source.kind = parsed.value();
        hasExplicitKind = true;
        return {};
    }
    if (key == "enabled") {
        const auto parsed = parseBool(value);
        if (!parsed.has_value()) {
            return std::unexpected(parsed.error());
        }
        source.enabled = parsed.value();
        return {};
    }
    if (key == "camera_index" || key == "device_index") {
        const auto parsed = parseInt(value);
        if (!parsed.has_value()) {
            return std::unexpected(parsed.error());
        }
        source.value = std::to_string(parsed.value());
        if (!hasExplicitKind) {
            source.kind = core::SourceKind::CameraIndex;
        }
        return {};
    }
    if (key == "value") {
        source.value = value;
        return {};
    }

    if (!insideConnection
        && key != "protocol"
        && key != "host"
        && key != "port"
        && key != "path"
        && key != "username"
        && key != "password") {
        return {};
    }

    if (key == "protocol") {
        source.connection.protocol = value;
    } else if (key == "host") {
        source.connection.host = value;
    } else if (key == "port") {
        const auto parsed = parseInt(value);
        if (!parsed.has_value()) {
            return std::unexpected(parsed.error());
        }
        source.connection.port = parsed.value();
    } else if (key == "path") {
        source.connection.path = value;
    } else if (key == "username") {
        source.connection.username = value;
    } else if (key == "password") {
        source.connection.password = value;
    }

    return {};
}

std::expected<core::AppConfig, std::string> loadFromJson(const std::filesystem::path& configPath) {
    std::ifstream stream{configPath};
    if (!stream.is_open()) {
        return std::unexpected("Failed to open config file: " + configPath.string());
    }

    json document;
    try {
        stream >> document;
    } catch (const std::exception& exception) {
        return std::unexpected("Failed to parse config json: " + std::string{exception.what()});
    }

    core::AppConfig config;
    const auto baseDirectory = configPath.parent_path().parent_path();

    config.applicationName = document.value("application_name", config.applicationName);

    if (document.contains("database")) {
        const auto& database = document["database"];
        config.database.host = database.value("host", config.database.host);
        config.database.port = database.value("port", config.database.port);
        config.database.name = database.value("name", config.database.name);
        config.database.user = database.value("user", config.database.user);
        config.database.password = database.value("password", config.database.password);
        config.database.sslmode = database.value("sslmode", config.database.sslmode);
        config.database.syncWatchlistOnStartup =
            database.value("sync_watchlist_on_startup", config.database.syncWatchlistOnStartup);
    }

    const json* sourcesNode = nullptr;
    if (document.contains("cameras") && document["cameras"].is_array()) {
        sourcesNode = &document["cameras"];
    } else if (document.contains("sources") && document["sources"].is_array()) {
        sourcesNode = &document["sources"];
    }

    if (sourcesNode == nullptr) {
        return std::unexpected("Config must contain a sources or cameras array");
    }

    for (const auto& item : *sourcesNode) {
        core::VideoSourceConfig source;
        source.id = item.value("id", 0);
        source.name = item.value("name", "Unnamed source");
        source.enabled = item.value("enabled", true);
        source.value = item.value("value", "");
        populateStructuredConnection(source, item);

        const auto sourceKind = inferSourceKind(item);
        if (!sourceKind.has_value()) {
            return std::unexpected(sourceKind.error());
        }
        source.kind = sourceKind.value();

        if (source.kind == core::SourceKind::CameraIndex && source.value.empty()) {
            if (item.contains("camera_index")) {
                source.value = std::to_string(item.value("camera_index", 0));
            } else if (item.contains("device_index")) {
                source.value = std::to_string(item.value("device_index", 0));
            }
        }

        const auto finalize = finalizeSource(source, true, baseDirectory);
        if (!finalize.has_value()) {
            return std::unexpected(finalize.error());
        }

        config.sources.push_back(source);
    }

    if (config.sources.empty()) {
        return std::unexpected("At least one source must be configured");
    }

    if (document.contains("detection")) {
        const auto& detection = document["detection"];
        config.detection.processEveryNthFrame =
            detection.value("process_every_nth_frame", config.detection.processEveryNthFrame);
        config.detection.recognitionThreshold =
            detection.value("recognition_threshold", config.detection.recognitionThreshold);
        config.detection.stableFaceSeconds =
            detection.value("stable_face_seconds", config.detection.stableFaceSeconds);
        config.detection.eventCooldownSeconds =
            detection.value("event_cooldown_seconds", config.detection.eventCooldownSeconds);
        config.detection.minFaceSize =
            detection.value("min_face_size", config.detection.minFaceSize);
        config.detection.saveUnknownFaces =
            detection.value("save_unknown_faces", config.detection.saveUnknownFaces);
        config.detection.cascadePath =
            resolveRelative(baseDirectory, detection.value("cascade_path", ""));
    }

    if (document.contains("anti_spoofing")) {
        const auto& antiSpoofing = document["anti_spoofing"];
        config.antiSpoofing.enabled =
            antiSpoofing.value("enabled", config.antiSpoofing.enabled);
        config.antiSpoofing.modelPath =
            resolveRelative(baseDirectory, antiSpoofing.value("model_path", ""));
        config.antiSpoofing.secondaryModelPath =
            resolveRelative(baseDirectory, antiSpoofing.value("secondary_model_path", ""));
        config.antiSpoofing.phoneModelPath =
            resolveRelative(baseDirectory, antiSpoofing.value("phone_model_path", ""));
        config.antiSpoofing.spoofThreshold =
            antiSpoofing.value("spoof_threshold", config.antiSpoofing.spoofThreshold);
        config.antiSpoofing.liveThreshold =
            antiSpoofing.value("live_threshold", config.antiSpoofing.liveThreshold);
        config.antiSpoofing.cropScale =
            antiSpoofing.value("crop_scale", config.antiSpoofing.cropScale);
        config.antiSpoofing.secondaryCropScale =
            antiSpoofing.value("secondary_crop_scale", config.antiSpoofing.secondaryCropScale);
        config.antiSpoofing.screenCheckEnabled =
            antiSpoofing.value("screen_check_enabled", config.antiSpoofing.screenCheckEnabled);
        config.antiSpoofing.screenThreshold =
            antiSpoofing.value("screen_threshold", config.antiSpoofing.screenThreshold);
        config.antiSpoofing.displayDetectionEnabled =
            antiSpoofing.value("display_detection_enabled", config.antiSpoofing.displayDetectionEnabled);
        config.antiSpoofing.displayThreshold =
            antiSpoofing.value("display_threshold", config.antiSpoofing.displayThreshold);
        config.antiSpoofing.displaySearchScale =
            antiSpoofing.value("display_search_scale", config.antiSpoofing.displaySearchScale);
        config.antiSpoofing.phoneDetectionEnabled =
            antiSpoofing.value("phone_detection_enabled", config.antiSpoofing.phoneDetectionEnabled);
        config.antiSpoofing.phoneConfidenceThreshold =
            antiSpoofing.value("phone_confidence_threshold", config.antiSpoofing.phoneConfidenceThreshold);
        config.antiSpoofing.phoneNmsThreshold =
            antiSpoofing.value("phone_nms_threshold", config.antiSpoofing.phoneNmsThreshold);
        config.antiSpoofing.phoneFaceOverlapThreshold =
            antiSpoofing.value("phone_face_overlap_threshold", config.antiSpoofing.phoneFaceOverlapThreshold);
        config.antiSpoofing.blockSpoofedFaces =
            antiSpoofing.value("block_spoofed_faces", config.antiSpoofing.blockSpoofedFaces);
    }

    if (document.contains("storage")) {
        const auto& storage = document["storage"];
        config.storage.watchlistDirectory =
            resolveRelative(baseDirectory, storage.value("watchlist_directory", "data/watchlist"));
        config.storage.snapshotsDirectory =
            resolveRelative(baseDirectory, storage.value("snapshots_directory", "data/runtime/snapshots"));
    }

    if (document.contains("ui")) {
        const auto& ui = document["ui"];
        config.ui.primaryCameraId = ui.value("primary_camera_id", config.ui.primaryCameraId);
        config.ui.refreshIntervalMs = ui.value("refresh_interval_ms", config.ui.refreshIntervalMs);
    }

    return config;
}

std::expected<core::AppConfig, std::string> loadFromYaml(const std::filesystem::path& configPath) {
    std::ifstream stream{configPath};
    if (!stream.is_open()) {
        return std::unexpected("Failed to open config file: " + configPath.string());
    }

    core::AppConfig config;
    const auto baseDirectory = configPath.parent_path().parent_path();
    YamlSection currentSection = YamlSection::None;
    core::VideoSourceConfig currentSource;
    bool currentSourceActive = false;
    bool currentSourceHasExplicitKind = false;
    bool insideConnection = false;

    auto flushCurrentSource = [&]() -> std::expected<void, std::string> {
        if (!currentSourceActive) {
            return {};
        }

        const auto finalize = finalizeSource(
            currentSource,
            currentSourceHasExplicitKind,
            baseDirectory);
        if (!finalize.has_value()) {
            return std::unexpected(finalize.error());
        }

        config.sources.push_back(currentSource);
        currentSource = {};
        currentSourceActive = false;
        currentSourceHasExplicitKind = false;
        insideConnection = false;
        return {};
    };

    std::string line;
    int lineNumber = 0;
    while (std::getline(stream, line)) {
        ++lineNumber;
        auto sanitizedLine = expandTabs(stripYamlComment(line));
        const auto indentation = sanitizedLine.find_first_not_of(' ');
        const auto trimmedLine = trim(sanitizedLine);
        if (trimmedLine.empty()) {
            continue;
        }

        const std::size_t indent = indentation == std::string::npos ? 0 : indentation;
        if (indent == 0) {
            const auto flush = flushCurrentSource();
            if (!flush.has_value()) {
                return std::unexpected("Line " + std::to_string(lineNumber) + ": " + flush.error());
            }

            const auto keyValue = splitKeyValue(trimmedLine);
            if (!keyValue.has_value()) {
                return std::unexpected(
                    "Line " + std::to_string(lineNumber) + ": expected a top-level key.");
            }

            const auto& [key, value] = keyValue.value();
            if (key == "application_name") {
                config.applicationName = unquoteYaml(value);
                currentSection = YamlSection::None;
            } else if (key == "database" && value.empty()) {
                currentSection = YamlSection::Database;
            } else if ((key == "cameras" || key == "sources") && value.empty()) {
                currentSection = YamlSection::Cameras;
            } else if (key == "detection" && value.empty()) {
                currentSection = YamlSection::Detection;
            } else if (key == "anti_spoofing" && value.empty()) {
                currentSection = YamlSection::AntiSpoofing;
            } else if (key == "storage" && value.empty()) {
                currentSection = YamlSection::Storage;
            } else if (key == "ui" && value.empty()) {
                currentSection = YamlSection::Ui;
            } else {
                currentSection = YamlSection::None;
            }
            continue;
        }

        if (currentSection == YamlSection::Cameras) {
            if (indent == 2 && trimmedLine.starts_with("- ")) {
                const auto flush = flushCurrentSource();
                if (!flush.has_value()) {
                    return std::unexpected(
                        "Line " + std::to_string(lineNumber) + ": " + flush.error());
                }

                currentSource = {};
                currentSourceActive = true;
                currentSourceHasExplicitKind = false;
                insideConnection = false;

                const auto remainder = trim(trimmedLine.substr(2));
                if (!remainder.empty()) {
                    const auto keyValue = splitKeyValue(remainder);
                    if (!keyValue.has_value()) {
                        return std::unexpected(
                            "Line " + std::to_string(lineNumber) + ": invalid camera entry.");
                    }

                    const auto assignment = assignSourceField(
                        currentSource,
                        currentSourceHasExplicitKind,
                        keyValue->first,
                        keyValue->second,
                        false);
                    if (!assignment.has_value()) {
                        return std::unexpected(
                            "Line " + std::to_string(lineNumber) + ": " + assignment.error());
                    }
                }
                continue;
            }

            if (!currentSourceActive) {
                return std::unexpected(
                    "Line " + std::to_string(lineNumber) + ": camera properties must belong to a list item.");
            }

            if (indent == 4 && trimmedLine == "connection:") {
                insideConnection = true;
                continue;
            }

            if ((indent == 4 && !trimmedLine.starts_with("- "))
                || (indent == 6 && insideConnection)) {
                const auto keyValue = splitKeyValue(trimmedLine);
                if (!keyValue.has_value()) {
                    return std::unexpected(
                        "Line " + std::to_string(lineNumber) + ": invalid camera field.");
                }

                const auto assignment = assignSourceField(
                    currentSource,
                    currentSourceHasExplicitKind,
                    keyValue->first,
                    keyValue->second,
                    indent == 6 && insideConnection);
                if (!assignment.has_value()) {
                    return std::unexpected(
                        "Line " + std::to_string(lineNumber) + ": " + assignment.error());
                }

                if (indent == 4) {
                    insideConnection = false;
                }
            }
            continue;
        }

        const auto keyValue = splitKeyValue(trimmedLine);
        if (!keyValue.has_value()) {
            continue;
        }

        const auto& [key, rawValue] = keyValue.value();
        const auto value = unquoteYaml(rawValue);

        switch (currentSection) {
        case YamlSection::Database:
            if (key == "host") {
                config.database.host = value;
            } else if (key == "port") {
                const auto parsed = parseInt(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.database.port = parsed.value();
            } else if (key == "name") {
                config.database.name = value;
            } else if (key == "user" || key == "username") {
                config.database.user = value;
            } else if (key == "password") {
                config.database.password = value;
            } else if (key == "sslmode") {
                config.database.sslmode = value;
            } else if (key == "sync_watchlist_on_startup") {
                const auto parsed = parseBool(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.database.syncWatchlistOnStartup = parsed.value();
            }
            break;
        case YamlSection::Detection:
            if (key == "process_every_nth_frame") {
                const auto parsed = parseInt(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.detection.processEveryNthFrame = parsed.value();
            } else if (key == "recognition_threshold") {
                const auto parsed = parseDouble(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.detection.recognitionThreshold = parsed.value();
            } else if (key == "stable_face_seconds") {
                const auto parsed = parseDouble(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.detection.stableFaceSeconds = parsed.value();
            } else if (key == "event_cooldown_seconds") {
                const auto parsed = parseInt(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.detection.eventCooldownSeconds = parsed.value();
            } else if (key == "min_face_size") {
                const auto parsed = parseInt(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.detection.minFaceSize = parsed.value();
            } else if (key == "save_unknown_faces") {
                const auto parsed = parseBool(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.detection.saveUnknownFaces = parsed.value();
            } else if (key == "cascade_path") {
                config.detection.cascadePath = resolveRelative(baseDirectory, value);
            }
            break;
        case YamlSection::AntiSpoofing:
            if (key == "enabled") {
                const auto parsed = parseBool(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.enabled = parsed.value();
            } else if (key == "model_path") {
                config.antiSpoofing.modelPath = resolveRelative(baseDirectory, value);
            } else if (key == "secondary_model_path") {
                config.antiSpoofing.secondaryModelPath = resolveRelative(baseDirectory, value);
            } else if (key == "phone_model_path") {
                config.antiSpoofing.phoneModelPath = resolveRelative(baseDirectory, value);
            } else if (key == "spoof_threshold") {
                const auto parsed = parseDouble(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.spoofThreshold = parsed.value();
            } else if (key == "live_threshold") {
                const auto parsed = parseDouble(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.liveThreshold = parsed.value();
            } else if (key == "crop_scale") {
                const auto parsed = parseDouble(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.cropScale = parsed.value();
            } else if (key == "secondary_crop_scale") {
                const auto parsed = parseDouble(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.secondaryCropScale = parsed.value();
            } else if (key == "screen_check_enabled") {
                const auto parsed = parseBool(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.screenCheckEnabled = parsed.value();
            } else if (key == "screen_threshold") {
                const auto parsed = parseDouble(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.screenThreshold = parsed.value();
            } else if (key == "display_detection_enabled") {
                const auto parsed = parseBool(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.displayDetectionEnabled = parsed.value();
            } else if (key == "display_threshold") {
                const auto parsed = parseDouble(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.displayThreshold = parsed.value();
            } else if (key == "display_search_scale") {
                const auto parsed = parseDouble(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.displaySearchScale = parsed.value();
            } else if (key == "phone_detection_enabled") {
                const auto parsed = parseBool(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.phoneDetectionEnabled = parsed.value();
            } else if (key == "phone_confidence_threshold") {
                const auto parsed = parseDouble(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.phoneConfidenceThreshold = parsed.value();
            } else if (key == "phone_nms_threshold") {
                const auto parsed = parseDouble(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.phoneNmsThreshold = parsed.value();
            } else if (key == "phone_face_overlap_threshold") {
                const auto parsed = parseDouble(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.phoneFaceOverlapThreshold = parsed.value();
            } else if (key == "block_spoofed_faces") {
                const auto parsed = parseBool(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.antiSpoofing.blockSpoofedFaces = parsed.value();
            }
            break;
        case YamlSection::Storage:
            if (key == "watchlist_directory") {
                config.storage.watchlistDirectory = resolveRelative(baseDirectory, value);
            } else if (key == "snapshots_directory") {
                config.storage.snapshotsDirectory = resolveRelative(baseDirectory, value);
            }
            break;
        case YamlSection::Ui:
            if (key == "primary_camera_id") {
                const auto parsed = parseInt(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.ui.primaryCameraId = parsed.value();
            } else if (key == "refresh_interval_ms") {
                const auto parsed = parseInt(value);
                if (!parsed.has_value()) {
                    return std::unexpected("Line " + std::to_string(lineNumber) + ": " + parsed.error());
                }
                config.ui.refreshIntervalMs = parsed.value();
            }
            break;
        case YamlSection::None:
        case YamlSection::Cameras:
            break;
        }
    }

    const auto flush = flushCurrentSource();
    if (!flush.has_value()) {
        return std::unexpected(flush.error());
    }

    if (config.sources.empty()) {
        return std::unexpected("At least one camera must be configured.");
    }

    return config;
}

std::expected<void, std::string> saveToJson(
    const core::AppConfig& config,
    const std::filesystem::path& configPath) {
    const auto baseDirectory = configPath.parent_path().parent_path();

    json document;
    document["application_name"] = config.applicationName;
    document["database"] = {
        {"host", config.database.host},
        {"port", config.database.port},
        {"name", config.database.name},
        {"user", config.database.user},
        {"password", config.database.password},
        {"sslmode", config.database.sslmode},
        {"sync_watchlist_on_startup", config.database.syncWatchlistOnStartup}
    };

    document["cameras"] = json::array();
    for (const auto& source : config.sources) {
        std::string value = source.value;
        if (source.kind == core::SourceKind::VideoFile) {
            value = makeRelativeIfPossible(baseDirectory, source.value);
        }

        json item = {
            {"id", source.id},
            {"name", source.name},
            {"kind", sourceKindToString(source.kind)},
            {"enabled", source.enabled}
        };

        if (source.kind == core::SourceKind::CameraIndex) {
            item["camera_index"] = value.empty() ? 0 : std::stoi(value);
        } else if (source.kind == core::SourceKind::VideoFile) {
            item["value"] = value;
        } else if (source.connection.isConfigured()) {
            json connection;
            connection["protocol"] = source.connection.protocol.empty()
                ? defaultProtocolForKind(source.kind)
                : source.connection.protocol;
            connection["host"] = source.connection.host;

            if (source.connection.port > 0) {
                connection["port"] = source.connection.port;
            }
            if (!source.connection.path.empty()) {
                connection["path"] = source.connection.path;
            }
            if (!source.connection.username.empty()) {
                connection["username"] = source.connection.username;
            }
            if (!source.connection.password.empty()) {
                connection["password"] = source.connection.password;
            }

            item["connection"] = connection;

            const auto computedValue = source.connection.buildUrl();
            if (!value.empty() && value != computedValue) {
                item["value"] = value;
            }
        } else {
            item["value"] = value;
        }

        document["cameras"].push_back(std::move(item));
    }

    document["detection"] = {
        {"process_every_nth_frame", config.detection.processEveryNthFrame},
        {"recognition_threshold", config.detection.recognitionThreshold},
        {"stable_face_seconds", config.detection.stableFaceSeconds},
        {"event_cooldown_seconds", config.detection.eventCooldownSeconds},
        {"min_face_size", config.detection.minFaceSize},
        {"save_unknown_faces", config.detection.saveUnknownFaces},
        {"cascade_path", makeRelativeIfPossible(baseDirectory, config.detection.cascadePath)}
    };

    document["anti_spoofing"] = {
        {"enabled", config.antiSpoofing.enabled},
        {"model_path", makeRelativeIfPossible(baseDirectory, config.antiSpoofing.modelPath)},
        {"secondary_model_path", makeRelativeIfPossible(baseDirectory, config.antiSpoofing.secondaryModelPath)},
        {"phone_model_path", makeRelativeIfPossible(baseDirectory, config.antiSpoofing.phoneModelPath)},
        {"spoof_threshold", config.antiSpoofing.spoofThreshold},
        {"live_threshold", config.antiSpoofing.liveThreshold},
        {"crop_scale", config.antiSpoofing.cropScale},
        {"secondary_crop_scale", config.antiSpoofing.secondaryCropScale},
        {"screen_check_enabled", config.antiSpoofing.screenCheckEnabled},
        {"screen_threshold", config.antiSpoofing.screenThreshold},
        {"display_detection_enabled", config.antiSpoofing.displayDetectionEnabled},
        {"display_threshold", config.antiSpoofing.displayThreshold},
        {"display_search_scale", config.antiSpoofing.displaySearchScale},
        {"phone_detection_enabled", config.antiSpoofing.phoneDetectionEnabled},
        {"phone_confidence_threshold", config.antiSpoofing.phoneConfidenceThreshold},
        {"phone_nms_threshold", config.antiSpoofing.phoneNmsThreshold},
        {"phone_face_overlap_threshold", config.antiSpoofing.phoneFaceOverlapThreshold},
        {"block_spoofed_faces", config.antiSpoofing.blockSpoofedFaces}
    };

    document["storage"] = {
        {"watchlist_directory", makeRelativeIfPossible(baseDirectory, config.storage.watchlistDirectory)},
        {"snapshots_directory", makeRelativeIfPossible(baseDirectory, config.storage.snapshotsDirectory)}
    };

    document["ui"] = {
        {"primary_camera_id", config.ui.primaryCameraId},
        {"refresh_interval_ms", config.ui.refreshIntervalMs}
    };

    std::ofstream stream{configPath};
    if (!stream.is_open()) {
        return std::unexpected("Failed to open config for writing: " + configPath.string());
    }

    try {
        stream << document.dump(2);
    } catch (const std::exception& exception) {
        return std::unexpected("Failed to serialize config json: " + std::string{exception.what()});
    }

    return {};
}

std::expected<void, std::string> saveToYaml(
    const core::AppConfig& config,
    const std::filesystem::path& configPath) {
    const auto baseDirectory = configPath.parent_path().parent_path();

    std::ostringstream stream;
    stream << "# Main application configuration\n";
    stream << "version: \"1.0.0\"\n\n";
    stream << "application_name: " << quoteYamlString(config.applicationName) << "\n\n";

    stream << "database:\n";
    stream << "  host: " << quoteYamlString(config.database.host) << "\n";
    stream << "  port: " << config.database.port << "\n";
    stream << "  name: " << quoteYamlString(config.database.name) << "\n";
    stream << "  user: " << quoteYamlString(config.database.user) << "\n";
    stream << "  password: " << quoteYamlString(config.database.password) << "\n";
    stream << "  sslmode: " << quoteYamlString(config.database.sslmode) << "\n";
    stream << "  sync_watchlist_on_startup: "
           << (config.database.syncWatchlistOnStartup ? "true" : "false") << "\n\n";

    stream << "cameras:\n";
    for (const auto& source : config.sources) {
        stream << "  - id: " << source.id << "\n";
        stream << "    name: " << quoteYamlString(source.name) << "\n";
        stream << "    kind: " << quoteYamlString(sourceKindToString(source.kind)) << "\n";
        stream << "    enabled: " << (source.enabled ? "true" : "false") << "\n";

        if (source.kind == core::SourceKind::CameraIndex) {
            const auto cameraIndex = source.value.empty() ? "0" : source.value;
            stream << "    camera_index: " << cameraIndex << "\n";
        } else if (source.kind == core::SourceKind::VideoFile) {
            stream << "    value: "
                   << quoteYamlString(makeRelativeIfPossible(baseDirectory, source.value))
                   << "\n";
        } else {
            stream << "    connection:\n";
            stream << "      protocol: "
                   << quoteYamlString(
                       source.connection.protocol.empty()
                           ? defaultProtocolForKind(source.kind)
                           : source.connection.protocol)
                   << "\n";
            stream << "      host: " << quoteYamlString(source.connection.host) << "\n";
            if (source.connection.port > 0) {
                stream << "      port: " << source.connection.port << "\n";
            }
            if (!source.connection.path.empty()) {
                stream << "      path: " << quoteYamlString(source.connection.path) << "\n";
            }
            if (!source.connection.username.empty()) {
                stream << "      username: " << quoteYamlString(source.connection.username) << "\n";
            }
            if (!source.connection.password.empty()) {
                stream << "      password: " << quoteYamlString(source.connection.password) << "\n";
            }
        }

        stream << "\n";
    }

    stream << "detection:\n";
    stream << "  process_every_nth_frame: " << config.detection.processEveryNthFrame << "\n";
    stream << "  recognition_threshold: " << config.detection.recognitionThreshold << "\n";
    stream << "  stable_face_seconds: " << config.detection.stableFaceSeconds << "\n";
    stream << "  event_cooldown_seconds: " << config.detection.eventCooldownSeconds << "\n";
    stream << "  min_face_size: " << config.detection.minFaceSize << "\n";
    stream << "  save_unknown_faces: "
           << (config.detection.saveUnknownFaces ? "true" : "false") << "\n";
    stream << "  cascade_path: "
           << quoteYamlString(makeRelativeIfPossible(baseDirectory, config.detection.cascadePath))
           << "\n\n";

    stream << "anti_spoofing:\n";
    stream << "  enabled: " << (config.antiSpoofing.enabled ? "true" : "false") << "\n";
    stream << "  model_path: "
           << quoteYamlString(makeRelativeIfPossible(baseDirectory, config.antiSpoofing.modelPath))
           << "\n";
    stream << "  secondary_model_path: "
           << quoteYamlString(makeRelativeIfPossible(baseDirectory, config.antiSpoofing.secondaryModelPath))
           << "\n";
    stream << "  phone_model_path: "
           << quoteYamlString(makeRelativeIfPossible(baseDirectory, config.antiSpoofing.phoneModelPath))
           << "\n";
    stream << "  spoof_threshold: " << config.antiSpoofing.spoofThreshold << "\n";
    stream << "  live_threshold: " << config.antiSpoofing.liveThreshold << "\n";
    stream << "  crop_scale: " << config.antiSpoofing.cropScale << "\n";
    stream << "  secondary_crop_scale: " << config.antiSpoofing.secondaryCropScale << "\n";
    stream << "  screen_check_enabled: "
           << (config.antiSpoofing.screenCheckEnabled ? "true" : "false") << "\n";
    stream << "  screen_threshold: " << config.antiSpoofing.screenThreshold << "\n";
    stream << "  display_detection_enabled: "
           << (config.antiSpoofing.displayDetectionEnabled ? "true" : "false") << "\n";
    stream << "  display_threshold: " << config.antiSpoofing.displayThreshold << "\n";
    stream << "  display_search_scale: " << config.antiSpoofing.displaySearchScale << "\n";
    stream << "  phone_detection_enabled: "
           << (config.antiSpoofing.phoneDetectionEnabled ? "true" : "false") << "\n";
    stream << "  phone_confidence_threshold: "
           << config.antiSpoofing.phoneConfidenceThreshold << "\n";
    stream << "  phone_nms_threshold: " << config.antiSpoofing.phoneNmsThreshold << "\n";
    stream << "  phone_face_overlap_threshold: "
           << config.antiSpoofing.phoneFaceOverlapThreshold << "\n";
    stream << "  block_spoofed_faces: "
           << (config.antiSpoofing.blockSpoofedFaces ? "true" : "false") << "\n\n";

    stream << "storage:\n";
    stream << "  watchlist_directory: "
           << quoteYamlString(makeRelativeIfPossible(baseDirectory, config.storage.watchlistDirectory))
           << "\n";
    stream << "  snapshots_directory: "
           << quoteYamlString(makeRelativeIfPossible(baseDirectory, config.storage.snapshotsDirectory))
           << "\n\n";

    stream << "ui:\n";
    stream << "  primary_camera_id: " << config.ui.primaryCameraId << "\n";
    stream << "  refresh_interval_ms: " << config.ui.refreshIntervalMs << "\n";

    std::ofstream output{configPath};
    if (!output.is_open()) {
        return std::unexpected("Failed to open config for writing: " + configPath.string());
    }

    output << stream.str();
    return {};
}

} // namespace

std::expected<core::AppConfig, std::string> ConfigLoader::load(
    const std::filesystem::path& configPath) {
    if (!std::filesystem::exists(configPath)) {
        const auto extension = lowercase(configPath.extension().string());
        if (extension == ".yaml" || extension == ".yml") {
            auto legacyJsonPath = configPath;
            legacyJsonPath.replace_extension(".json");
            if (std::filesystem::exists(legacyJsonPath)) {
                return loadFromJson(legacyJsonPath);
            }
        }
        return std::unexpected("Config file not found: " + configPath.string());
    }

    const auto extension = lowercase(configPath.extension().string());
    if (extension == ".json") {
        return loadFromJson(configPath);
    }

    return loadFromYaml(configPath);
}

std::expected<void, std::string> ConfigLoader::save(
    const core::AppConfig& config,
    const std::filesystem::path& configPath) {
    const auto extension = lowercase(configPath.extension().string());
    if (extension == ".json") {
        return saveToJson(config, configPath);
    }

    return saveToYaml(config, configPath);
}

} // namespace diploma::infrastructure
