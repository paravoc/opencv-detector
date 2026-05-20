#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace diploma::core {

enum class SourceKind {
    CameraIndex,
    Http,
    VideoFile,
    Rtsp
};

struct NetworkConnectionConfig {
    std::string protocol;
    std::string host;
    int port{0};
    std::string path;
    std::string username;
    std::string password;

    [[nodiscard]] bool isConfigured() const noexcept {
        return !host.empty();
    }

    [[nodiscard]] std::string normalizedPath() const {
        if (path.empty()) {
            return {};
        }

        if (path.front() == '/') {
            return path;
        }

        return "/" + path;
    }

    [[nodiscard]] std::string buildUrl() const {
        if (host.empty()) {
            return {};
        }

        std::string url = protocol.empty() ? "http" : protocol;
        url += "://";

        if (!username.empty()) {
            url += username;
            if (!password.empty()) {
                url += ":";
                url += password;
            }
            url += "@";
        }

        url += host;

        if (port > 0) {
            url += ":" + std::to_string(port);
        }

        url += normalizedPath();
        return url;
    }
};

struct VideoSourceConfig {
    int id{0};
    std::string name;
    SourceKind kind{SourceKind::CameraIndex};
    std::string value;
    bool enabled{true};
    NetworkConnectionConfig connection;

    [[nodiscard]] std::string resolvedValue() const {
        if (!value.empty()) {
            return value;
        }

        return connection.buildUrl();
    }
};

struct DetectionConfig {
    int processEveryNthFrame{3};
    double recognitionThreshold{0.92};
    double stableFaceSeconds{1.0};
    int eventCooldownSeconds{8};
    int minFaceSize{96};
    bool saveUnknownFaces{true};
    std::filesystem::path cascadePath;
};

struct AntiSpoofingConfig {
    bool enabled{true};
    std::filesystem::path modelPath;
    std::filesystem::path secondaryModelPath;
    std::filesystem::path phoneModelPath;
    double spoofThreshold{0.55};
    double liveThreshold{0.60};
    double cropScale{2.7};
    double secondaryCropScale{4.0};
    bool screenCheckEnabled{true};
    double screenThreshold{0.32};
    bool displayDetectionEnabled{true};
    double displayThreshold{0.30};
    double displaySearchScale{7.5};
    bool phoneDetectionEnabled{true};
    double phoneConfidenceThreshold{0.35};
    double phoneNmsThreshold{0.45};
    double phoneFaceOverlapThreshold{0.12};
    bool blockSpoofedFaces{true};
};

struct DatabaseConfig {
    std::string host{"127.0.0.1"};
    int port{5432};
    std::string name{"opencv_detector"};
    std::string user{"opencv_detector"};
    std::string password{"opencv_detector"};
    std::string sslmode{"disable"};
    bool syncWatchlistOnStartup{true};
};

struct StorageConfig {
    std::filesystem::path watchlistDirectory;
    std::filesystem::path snapshotsDirectory;
};

struct UiConfig {
    int primaryCameraId{1};
    int refreshIntervalMs{33};
};

struct AppConfig {
    std::string applicationName{"SecureVision Diploma"};
    DatabaseConfig database;
    std::vector<VideoSourceConfig> sources;
    DetectionConfig detection;
    AntiSpoofingConfig antiSpoofing;
    StorageConfig storage;
    UiConfig ui;
};

} // namespace diploma::core
