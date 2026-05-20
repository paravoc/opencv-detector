#pragma once

#include "../core/AppConfig.h"
#include "../core/FaceProfile.h"
#include "../core/RecognitionEvent.h"

#include <QMainWindow>
#include <QStringList>

#include <string>
#include <vector>

class QLabel;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QTableWidget;

namespace diploma::ui {

class DashboardPage;

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(
        const core::AppConfig& config,
        int registeredProfiles,
        const std::vector<core::FaceProfile>& profiles,
        const std::vector<core::RecognitionEvent>& recentEvents,
        const std::vector<std::string>& startupIssues,
        QWidget* parent = nullptr);

    DashboardPage* dashboard() const;
    void refreshOperationalData(
        const core::AppConfig& config,
        int registeredProfiles,
        const std::vector<core::FaceProfile>& profiles,
        const std::vector<core::RecognitionEvent>& recentEvents);
    void appendRecognitionEvent(const core::RecognitionEvent& event);
    void showCameraCatalog(const core::AppConfig& config);
    void showEventLog(const std::vector<core::RecognitionEvent>& events);
    void showPeopleDirectory(const std::vector<core::FaceProfile>& profiles);

signals:
    void startMonitoringRequested();
    void stopMonitoringRequested();
    void cameraCatalogRequested();
    void primaryCameraRequested(int cameraId);
    void registerPersonRequested(
        const QString& fullName,
        const QString& department,
        const QString& role,
        const QString& accessLevel,
        const QString& cardId,
        const QStringList& imagePaths);
    void peopleDirectoryRequested();
    void deletePersonRequested(const QString& fullName, const QString& profileDirectory);
    void eventLogRequested();
    void reloadConfigRequested();
    void settingsSaveRequested(const core::AppConfig& config);
    void rawConfigSaveRequested(const QString& yamlText);

private:
    void updateSummary(const core::AppConfig& config, int registeredProfiles);
    void updateCamerasPage();
    void updateDevicesPage();
    void updateEventsPage();
    void updateUsersPage();
    void updateArchivePage();
    void updateAlertsPage();
    void updateReportsPage();
    void selectCameraRow(int row);
    void selectUserRow(int row);
    void selectEventRow(int row);
    void applyTableFilters();
    void loadRawConfigEditor();
    void populateSettingsEditors();
    core::AppConfig collectSettingsConfig() const;

    core::AppConfig m_currentConfig;
    std::vector<core::FaceProfile> m_profiles;
    std::vector<core::RecognitionEvent> m_recentEvents;
    DashboardPage* m_dashboard{nullptr};
    QLabel* m_registeredProfilesChipValue{nullptr};
    QLabel* m_activeSourcesChipValue{nullptr};
    QLabel* m_usersCountBadge{nullptr};
    QLabel* m_cameraDetailTitle{nullptr};
    QLabel* m_cameraDetailInfo{nullptr};
    QLabel* m_cameraPreviewLabel{nullptr};
    QLabel* m_userAvatarLabel{nullptr};
    QLabel* m_userNameLabel{nullptr};
    QLabel* m_userMetaLabel{nullptr};
    QLabel* m_eventPreviewLabel{nullptr};
    QLabel* m_eventDetailTitle{nullptr};
    QLabel* m_eventDetailText{nullptr};
    QLabel* m_totalCamerasMetric{nullptr};
    QLabel* m_enabledCamerasMetric{nullptr};
    QLabel* m_profilesMetric{nullptr};
    QLabel* m_eventsMetric{nullptr};
    QTableWidget* m_camerasTable{nullptr};
    QTableWidget* m_devicesTable{nullptr};
    QTableWidget* m_eventsTable{nullptr};
    QTableWidget* m_usersTable{nullptr};
    QTableWidget* m_archiveTable{nullptr};
    QTableWidget* m_alertsTable{nullptr};
    QTableWidget* m_reportsTable{nullptr};
    QLineEdit* m_cameraSearchEdit{nullptr};
    QComboBox* m_cameraStateFilter{nullptr};
    QLineEdit* m_deviceSearchEdit{nullptr};
    QComboBox* m_deviceStateFilter{nullptr};
    QLineEdit* m_userSearchEdit{nullptr};
    QComboBox* m_userRoleFilter{nullptr};
    QLineEdit* m_eventSearchEdit{nullptr};
    QComboBox* m_eventTypeFilter{nullptr};
    QLineEdit* m_archiveSearchEdit{nullptr};
    QLineEdit* m_appNameEdit{nullptr};
    QLineEdit* m_primaryCameraEdit{nullptr};
    QLineEdit* m_refreshIntervalEdit{nullptr};
    QLineEdit* m_dbHostEdit{nullptr};
    QLineEdit* m_dbPortEdit{nullptr};
    QLineEdit* m_dbNameEdit{nullptr};
    QLineEdit* m_dbUserEdit{nullptr};
    QLineEdit* m_dbPasswordEdit{nullptr};
    QLineEdit* m_dbSslModeEdit{nullptr};
    QCheckBox* m_dbSyncCheck{nullptr};
    QLineEdit* m_processEveryEdit{nullptr};
    QLineEdit* m_thresholdEdit{nullptr};
    QLineEdit* m_stableSecondsEdit{nullptr};
    QLineEdit* m_cooldownEdit{nullptr};
    QLineEdit* m_minFaceSizeEdit{nullptr};
    QLineEdit* m_cascadePathEdit{nullptr};
    QCheckBox* m_saveUnknownFacesCheck{nullptr};
    QLineEdit* m_watchlistDirectoryEdit{nullptr};
    QLineEdit* m_snapshotsDirectoryEdit{nullptr};
    QPlainTextEdit* m_rawConfigEditor{nullptr};
};

} // namespace diploma::ui
