#pragma once

#include "../core/AppConfig.h"
#include "../core/RecognitionEvent.h"

#include <QDialog>
#include <QGridLayout>
#include <QLabel>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSplitter>
#include <QWidget>

#include <unordered_map>
#include <vector>

class QComboBox;
class QTimer;

namespace diploma::ui {

class CameraFeedWidget;

class DashboardPage final : public QWidget {
    Q_OBJECT

public:
    enum class Section {
        Overview,
        Cameras,
        Events,
        People,
        Metrics
    };

    explicit DashboardPage(QWidget* parent = nullptr);

    void setSources(const std::vector<core::VideoSourceConfig>& sources, int primaryCameraId);
    void setPrimaryCamera(int cameraId);
    void loadRecentEvents(const std::vector<core::RecognitionEvent>& events);
    void setRegisteredProfiles(int count);
    void highlightSection(Section section);
    [[nodiscard]] QImage currentFrameForCamera(int cameraId) const;

signals:
    void primaryCameraRequested(int cameraId);

public slots:
    void updateFrame(int cameraId, const QImage& frame);
    void updateCleanFrame(int cameraId, const QImage& frame);
    void updateStatus(int cameraId, bool online, const QString& message);
    void appendEvent(const diploma::core::RecognitionEvent& event);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void rebuildSecondaryGrid();
    void rebuildExpandedGrid();
    void showExpandedGrid();
    void resetPrimaryFeed();
    [[nodiscard]] int resolvedPrimaryCameraId() const;
    [[nodiscard]] std::vector<int> activeSecondaryCameraIds() const;
    [[nodiscard]] int secondaryGridColumns() const;
    void appendEventItem(const core::RecognitionEvent& event, bool prepend);
    void updateDetails(const core::RecognitionEvent& event);
    void updateMetrics();
    void refreshControlPanelCameraState();
    void setSectionActive(QFrame* card, bool active);
    void clearSectionHighlights();

    QFrame* m_videoWallCard{nullptr};
    QFrame* m_liveFeedCard{nullptr};
    QFrame* m_cameraGridCard{nullptr};
    QFrame* m_eventsCard{nullptr};
    QFrame* m_detailsCard{nullptr};
    QFrame* m_metricsCard{nullptr};
    QSplitter* m_rootSplitter{nullptr};
    QSplitter* m_leftSplitter{nullptr};
    QSplitter* m_rightSplitter{nullptr};
    QScrollArea* m_secondaryScrollArea{nullptr};
    QWidget* m_secondaryGridHost{nullptr};
    QGridLayout* m_secondaryGridLayout{nullptr};
    QPushButton* m_expandGridButton{nullptr};
    QComboBox* m_controlCameraCombo{nullptr};
    QLabel* m_controlStatusValue{nullptr};
    QLabel* m_controlOnlineValue{nullptr};
    QTimer* m_resizeRebuildTimer{nullptr};
    CameraFeedWidget* m_primaryFeed{nullptr};
    QListWidget* m_eventsList{nullptr};
    QLabel* m_portraitLabel{nullptr};
    QLabel* m_nameValue{nullptr};
    QLabel* m_roleValue{nullptr};
    QLabel* m_departmentValue{nullptr};
    QLabel* m_accessValue{nullptr};
    QLabel* m_cameraValue{nullptr};
    QLabel* m_timeValue{nullptr};
    QLabel* m_registeredProfilesValue{nullptr};
    QLabel* m_onlineCamerasValue{nullptr};
    QLabel* m_recognizedValue{nullptr};
    QLabel* m_unknownValue{nullptr};

    std::unordered_map<int, CameraFeedWidget*> m_feedWidgets;
    std::unordered_map<int, CameraFeedWidget*> m_expandedFeedWidgets;
    std::unordered_map<int, bool> m_cameraStates;
    std::unordered_map<int, QString> m_cameraStatusMessages;
    std::unordered_map<int, QImage> m_cameraFrames;
    std::unordered_map<int, QImage> m_cleanCameraFrames;
    std::vector<core::VideoSourceConfig> m_sources;
    QPointer<QDialog> m_expandedGridDialog;
    QGridLayout* m_expandedGridLayout{nullptr};
    QWidget* m_expandedGridHost{nullptr};

    int m_primaryCameraId{0};
    int m_registeredProfiles{0};
    int m_recognizedCount{0};
    int m_unknownCount{0};
    int m_requestedGridSlots{4};
};

} // namespace diploma::ui
