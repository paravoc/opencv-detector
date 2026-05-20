#pragma once

#include "../core/AppConfig.h"
#include "../core/FaceProfile.h"

#include <QStringList>

#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class QString;

namespace diploma::services {
class SnapshotService;
class SurveillanceService;
}

namespace diploma::storage {
class PgRepository;
}

namespace diploma::ui {
class MainWindow;
}

namespace diploma::app {

class Application {
public:
    using StartupProgressCallback = std::function<void(int, const std::string&)>;

    Application();
    ~Application();

    void setStartupProgressCallback(StartupProgressCallback callback);
    std::expected<void, std::string> initialize();
    void start();
    void shutdown();

private:
    void reportStartupProgress(int percent, const std::string& message);
    void addStartupIssue(std::string issue);
    void attachSurveillanceSignals();
    bool ensureSurveillanceService();
    void refreshOperationalData();
    void handleCameraCatalogRequest();
    void handlePrimaryCameraRequest(int cameraId);
    void handleRegisterPerson(
        const QString& fullName,
        const QString& department,
        const QString& role,
        const QString& accessLevel,
        const QString& cardId,
        const QStringList& imagePaths);
    void handlePeopleDirectoryRequest();
    void handleDeletePersonRequest(
        const QString& fullName,
        const QString& profileDirectory);
    void handleEventLogRequest();
    void handleReloadConfig();
    void handleSettingsSaveRequest(const core::AppConfig& config);
    void handleRawConfigSaveRequest(const QString& yamlText);
    std::vector<core::FaceProfile> loadProfileCatalog() const;
    void sanitizeConfig();
    core::AppConfig makeFallbackConfig() const;

    core::AppConfig m_config;
    std::vector<std::string> m_startupIssues;
    std::shared_ptr<storage::PgRepository> m_repository;
    std::shared_ptr<services::SnapshotService> m_snapshotService;
    std::unique_ptr<services::SurveillanceService> m_surveillanceService;
    std::unique_ptr<ui::MainWindow> m_mainWindow;
    std::vector<core::FaceProfile> m_watchlistProfiles;
    StartupProgressCallback m_startupProgressCallback;
};

} // namespace diploma::app
