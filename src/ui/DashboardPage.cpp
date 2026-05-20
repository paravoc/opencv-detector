#include "DashboardPage.h"

#include "CameraFeedWidget.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidgetItem>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QSizePolicy>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

namespace diploma::ui {
namespace {

constexpr int kPortraitWidth = 170;
constexpr int kPortraitHeight = 220;
constexpr int kPrimaryMinimumHeight = 500;
constexpr int kSecondaryMinimumHeight = 96;

QFrame* createCard(
    const QString& title,
    QVBoxLayout*& bodyLayout,
    QWidget* parent = nullptr,
    bool collapsible = true) {
    auto* card = new QFrame{parent};
    card->setObjectName("card");

    auto* layout = new QVBoxLayout{card};
    layout->setContentsMargins(14, 14, 14, 14);
    layout->setSpacing(10);

    auto* headerLayout = new QHBoxLayout{};
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(8);

    auto* titleLabel = new QLabel{title, card};
    titleLabel->setObjectName("cardTitle");
    auto* toggleButton = new QPushButton{"Свернуть", card};
    toggleButton->setObjectName("secondaryActionButton");
    toggleButton->setMaximumWidth(104);

    headerLayout->addWidget(titleLabel);
    headerLayout->addStretch();
    if (collapsible) {
        headerLayout->addWidget(toggleButton);
    } else {
        toggleButton->hide();
    }
    layout->addLayout(headerLayout);

    auto* bodyHost = new QWidget{card};
    bodyHost->setObjectName("cardBody");

    bodyLayout = new QVBoxLayout{bodyHost};
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(10);
    layout->addWidget(bodyHost, 1);

    QObject::connect(toggleButton, &QPushButton::clicked, card, [bodyHost, toggleButton]() {
        const bool visible = bodyHost->isVisible();
        bodyHost->setVisible(!visible);
        toggleButton->setText(visible ? "Раскрыть" : "Свернуть");
    });

    return card;
}

QLabel* createMetricValue(QWidget* parent) {
    auto* label = new QLabel{"0", parent};
    label->setObjectName("metricValue");
    return label;
}

QLabel* createMetricCaption(const QString& text, QWidget* parent) {
    auto* label = new QLabel{text, parent};
    label->setObjectName("metricCaption");
    return label;
}

QImage loadImageWithOpenCvFallback(const QString& path) {
    QImage image;
    if (!path.isEmpty() && image.load(path)) {
        return image;
    }

    if (path.isEmpty()) {
        return {};
    }

    cv::Mat mat = cv::imread(path.toStdString(), cv::IMREAD_COLOR);
    if (mat.empty()) {
        return {};
    }

    cv::Mat rgb;
    cv::cvtColor(mat, rgb, cv::COLOR_BGR2RGB);
    return QImage(
               rgb.data,
               rgb.cols,
               rgb.rows,
               static_cast<int>(rgb.step),
               QImage::Format_RGB888)
        .copy();
}

void clearGridLayout(QGridLayout* layout, bool deleteWidgets) {
    while (layout != nullptr && layout->count() > 0) {
        auto* item = layout->takeAt(0);
        if (item == nullptr) {
            continue;
        }

        if (deleteWidgets && item->widget() != nullptr) {
            item->widget()->deleteLater();
        }

        delete item;
    }
}

int gridColumnsForCount(int count, int availableWidth, int availableHeight = 0) {
    if (count <= 1) {
        return 1;
    }

    const int maxColumns = std::clamp(availableWidth / 240, 1, count);
    if (availableHeight <= 0) {
        return maxColumns;
    }

    for (int columns = maxColumns; columns >= 1; --columns) {
        const int rows = (count + columns - 1) / columns;
        const int availableCellHeight = (availableHeight - (rows - 1) * 10 - 8) / rows;
        if (availableCellHeight >= kSecondaryMinimumHeight) {
            return columns;
        }
    }

    return maxColumns;
}

} // namespace

DashboardPage::DashboardPage(QWidget* parent)
    : QWidget(parent) {
    auto* rootLayout = new QHBoxLayout{this};
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    m_rootSplitter = new QSplitter{Qt::Horizontal, this};
    m_rootSplitter->setChildrenCollapsible(false);
    m_rootSplitter->setHandleWidth(8);

    m_resizeRebuildTimer = new QTimer{this};
    m_resizeRebuildTimer->setSingleShot(true);
    m_resizeRebuildTimer->setInterval(140);
    connect(m_resizeRebuildTimer, &QTimer::timeout, this, &DashboardPage::rebuildSecondaryGrid);

    auto* leftPanel = new QWidget{m_rootSplitter};
    auto* leftLayout = new QVBoxLayout{leftPanel};
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(0);

    m_videoWallCard = new QFrame{leftPanel};
    m_videoWallCard->setObjectName("monitorPanel");
    m_liveFeedCard = m_videoWallCard;
    m_cameraGridCard = m_videoWallCard;

    auto* videoWallLayout = new QVBoxLayout{m_videoWallCard};
    videoWallLayout->setContentsMargins(10, 10, 10, 10);
    videoWallLayout->setSpacing(8);

    auto* layoutToolbar = new QFrame{m_videoWallCard};
    layoutToolbar->setObjectName("monitorToolbar");
    auto* layoutToolbarLayout = new QHBoxLayout{layoutToolbar};
    layoutToolbarLayout->setContentsMargins(12, 10, 12, 10);
    layoutToolbarLayout->setSpacing(8);

    auto* viewTab = new QPushButton{"Просмотр", layoutToolbar};
    viewTab->setObjectName("monitorTabButton");
    viewTab->setCheckable(true);
    viewTab->setChecked(true);
    auto* planTab = new QPushButton{"План объекта", layoutToolbar};
    planTab->setObjectName("monitorTabButton");
    planTab->setEnabled(false);
    layoutToolbarLayout->addWidget(viewTab);
    layoutToolbarLayout->addWidget(planTab);
    layoutToolbarLayout->addStretch();

    auto createLayoutButton = [this, layoutToolbar, layoutToolbarLayout](
                                  const QString& text,
                                  int slotCount,
                                  bool checked) {
        auto* button = new QPushButton{text, layoutToolbar};
        button->setObjectName("layoutModeButton");
        button->setProperty("layoutMode", true);
        button->setCheckable(true);
        button->setChecked(checked);
        button->setMinimumSize(54, 36);

        connect(button, &QPushButton::clicked, this, [this, layoutToolbar, button, slotCount]() {
            const auto buttons = layoutToolbar->findChildren<QPushButton*>();
            for (auto* candidate : buttons) {
                if (candidate->property("layoutMode").toBool()) {
                    candidate->setChecked(candidate == button);
                }
            }

            m_requestedGridSlots = slotCount;
            rebuildSecondaryGrid();
        });

        layoutToolbarLayout->addWidget(button);
        return button;
    };

    createLayoutButton("1", 1, false);
    createLayoutButton("3", 3, false);
    createLayoutButton("2x2", 4, true);
    createLayoutButton("Главная", 8, false);
    createLayoutButton("3x3", 9, false);
    createLayoutButton("4x4", 16, false);

    auto cyclePrimaryCamera = [this](int step) {
        std::vector<int> enabledIds;
        enabledIds.reserve(m_sources.size());
        for (const auto& source : m_sources) {
            if (source.enabled) {
                enabledIds.push_back(source.id);
            }
        }

        if (enabledIds.empty()) {
            return;
        }

        const auto currentIt = std::find(enabledIds.begin(), enabledIds.end(), m_primaryCameraId);
        const int currentIndex = currentIt != enabledIds.end()
            ? static_cast<int>(std::distance(enabledIds.begin(), currentIt))
            : 0;
        const int nextIndex =
            (currentIndex + step + static_cast<int>(enabledIds.size())) % static_cast<int>(enabledIds.size());
        emit primaryCameraRequested(enabledIds.at(static_cast<std::size_t>(nextIndex)));
    };

    auto* previousButton = new QPushButton{"Назад", layoutToolbar};
    previousButton->setObjectName("monitorCommandButton");
    previousButton->setMinimumSize(70, 36);
    connect(previousButton, &QPushButton::clicked, this, [cyclePrimaryCamera]() {
        cyclePrimaryCamera(-1);
    });
    layoutToolbarLayout->addWidget(previousButton);

    auto* nextButton = new QPushButton{"Вперёд", layoutToolbar};
    nextButton->setObjectName("monitorCommandButton");
    nextButton->setMinimumSize(76, 36);
    connect(nextButton, &QPushButton::clicked, this, [cyclePrimaryCamera]() {
        cyclePrimaryCamera(1);
    });
    layoutToolbarLayout->addWidget(nextButton);

    m_expandGridButton = new QPushButton{"Во весь экран", layoutToolbar};
    m_expandGridButton->setObjectName("monitorCommandButton");
    m_expandGridButton->setMinimumSize(128, 36);
    m_expandGridButton->setEnabled(false);
    layoutToolbarLayout->addWidget(m_expandGridButton);

    videoWallLayout->addWidget(layoutToolbar);

    m_secondaryGridHost = new QWidget{m_videoWallCard};
    m_secondaryGridHost->setObjectName("monitorGridHost");
    m_secondaryGridHost->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_secondaryGridLayout = new QGridLayout{m_secondaryGridHost};
    m_secondaryGridLayout->setContentsMargins(0, 0, 0, 0);
    m_secondaryGridLayout->setHorizontalSpacing(2);
    m_secondaryGridLayout->setVerticalSpacing(2);
    videoWallLayout->addWidget(m_secondaryGridHost, 1);

    leftLayout->addWidget(m_videoWallCard, 1);

    auto* rightPanel = new QWidget{m_rootSplitter};
    auto* rightLayout = new QVBoxLayout{rightPanel};
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);

    m_rightSplitter = new QSplitter{Qt::Vertical, rightPanel};
    m_rightSplitter->setChildrenCollapsible(false);
    m_rightSplitter->setHandleWidth(8);

    auto* controlPanel = new QFrame{m_rightSplitter};
    controlPanel->setObjectName("nvrControlPanel");
    auto* controlLayout = new QVBoxLayout{controlPanel};
    controlLayout->setContentsMargins(14, 14, 14, 14);
    controlLayout->setSpacing(10);

    auto* timeLabel = new QLabel{QDateTime::currentDateTime().toString("yyyy/MM/dd HH:mm:ss"), controlPanel};
    timeLabel->setObjectName("nvrTime");
    timeLabel->setAlignment(Qt::AlignCenter);
    controlLayout->addWidget(timeLabel);

    auto* clockTimer = new QTimer{this};
    connect(clockTimer, &QTimer::timeout, timeLabel, [timeLabel]() {
        timeLabel->setText(QDateTime::currentDateTime().toString("yyyy/MM/dd HH:mm:ss"));
    });
    clockTimer->start(1000);

    auto* systemTitle = new QLabel{"System", controlPanel};
    systemTitle->setObjectName("panelTitle");
    controlLayout->addWidget(systemTitle);

    auto* systemButtons = new QHBoxLayout{};
    systemButtons->setSpacing(8);
    auto* userButton = new QPushButton{"USER", controlPanel};
    userButton->setObjectName("controlIconButton");
    userButton->setEnabled(false);
    auto* settingsButton = new QPushButton{"SET", controlPanel};
    settingsButton->setObjectName("controlIconButton");
    settingsButton->setEnabled(false);
    systemButtons->addWidget(userButton);
    systemButtons->addWidget(settingsButton);
    controlLayout->addLayout(systemButtons);

    auto* cameraControlTitle = new QLabel{"Camera Control", controlPanel};
    cameraControlTitle->setObjectName("panelTitle");
    controlLayout->addWidget(cameraControlTitle);

    m_controlCameraCombo = new QComboBox{controlPanel};
    m_controlCameraCombo->setObjectName("controlCombo");
    controlLayout->addWidget(m_controlCameraCombo);

    m_controlStatusValue = new QLabel{"OFFLINE", controlPanel};
    m_controlStatusValue->setObjectName("statusOffline");
    m_controlStatusValue->setAlignment(Qt::AlignCenter);
    controlLayout->addWidget(m_controlStatusValue);

    auto* cameraButtons = new QHBoxLayout{};
    cameraButtons->setSpacing(8);
    auto* makePrimaryButton = new QPushButton{"Make Main", controlPanel};
    makePrimaryButton->setObjectName("controlButton");
    auto* fullGridButton = new QPushButton{"Open Grid", controlPanel};
    fullGridButton->setObjectName("controlButton");
    cameraButtons->addWidget(makePrimaryButton);
    cameraButtons->addWidget(fullGridButton);
    controlLayout->addLayout(cameraButtons);

    connect(makePrimaryButton, &QPushButton::clicked, this, [this]() {
        if (m_controlCameraCombo == nullptr) {
            return;
        }

        const int cameraId = m_controlCameraCombo->currentData().toInt();
        if (cameraId > 0) {
            emit primaryCameraRequested(cameraId);
        }
    });
    connect(fullGridButton, &QPushButton::clicked, this, &DashboardPage::showExpandedGrid);
    connect(
        m_controlCameraCombo,
        QOverload<int>::of(&QComboBox::currentIndexChanged),
        this,
        [this](int) {
            refreshControlPanelCameraState();
        });

    auto* brightnessTitle = new QLabel{"Brightness", controlPanel};
    brightnessTitle->setObjectName("panelTitle");
    controlLayout->addWidget(brightnessTitle);

    auto* brightnessButtons = new QHBoxLayout{};
    brightnessButtons->setSpacing(8);
    for (const auto& label : {QString{"LOW"}, QString{"AUTO"}, QString{"HIGH"}}) {
        auto* button = new QPushButton{label, controlPanel};
        button->setObjectName("controlButton");
        button->setEnabled(false);
        brightnessButtons->addWidget(button);
    }
    controlLayout->addLayout(brightnessButtons);

    auto* zoomTitle = new QLabel{"Digital Zoom", controlPanel};
    zoomTitle->setObjectName("panelTitle");
    controlLayout->addWidget(zoomTitle);

    auto* zoomGrid = new QGridLayout{};
    zoomGrid->setSpacing(6);
    const std::vector<std::pair<QString, std::pair<int, int>>> zoomButtons{
        {"+", {0, 1}},
        {"<", {1, 0}},
        {"RESET", {1, 1}},
        {">", {1, 2}},
        {"-", {2, 1}},
    };
    for (const auto& [label, position] : zoomButtons) {
        auto* button = new QPushButton{label, controlPanel};
        button->setObjectName("controlButton");
        button->setEnabled(false);
        zoomGrid->addWidget(button, position.first, position.second);
    }
    controlLayout->addLayout(zoomGrid);

    auto* onlineCaption = createMetricCaption("Cameras Online", controlPanel);
    m_controlOnlineValue = createMetricValue(controlPanel);
    controlLayout->addWidget(onlineCaption);
    controlLayout->addWidget(m_controlOnlineValue);
    controlPanel->setVisible(false);

    QVBoxLayout* eventsLayout = nullptr;
    m_eventsCard = createCard("События", eventsLayout, m_rightSplitter);
    m_eventsList = new QListWidget{m_eventsCard};
    m_eventsList->setSpacing(6);
    m_eventsList->setSelectionMode(QAbstractItemView::NoSelection);
    m_eventsList->setFocusPolicy(Qt::NoFocus);
    eventsLayout->addWidget(m_eventsList);

    QVBoxLayout* detailsLayout = nullptr;
    m_detailsCard = createCard("Последнее распознавание", detailsLayout, m_rightSplitter);
    auto* detailsContent = new QHBoxLayout{};
    detailsContent->setSpacing(10);

    m_portraitLabel = new QLabel{"No face yet", m_detailsCard};
    m_portraitLabel->setObjectName("feedLabel");
    m_portraitLabel->setFixedSize(kPortraitWidth, kPortraitHeight);
    m_portraitLabel->setAlignment(Qt::AlignCenter);
    m_portraitLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    auto* infoLayout = new QVBoxLayout{};
    infoLayout->setSpacing(6);

    m_nameValue = new QLabel{"-", m_detailsCard};
    m_nameValue->setObjectName("metricValue");
    m_roleValue = new QLabel{"-", m_detailsCard};
    m_departmentValue = new QLabel{"-", m_detailsCard};
    m_accessValue = new QLabel{"-", m_detailsCard};
    m_cameraValue = new QLabel{"-", m_detailsCard};
    m_timeValue = new QLabel{"-", m_detailsCard};

    infoLayout->addWidget(createMetricCaption("Name", m_detailsCard));
    infoLayout->addWidget(m_nameValue);
    infoLayout->addWidget(createMetricCaption("Role", m_detailsCard));
    infoLayout->addWidget(m_roleValue);
    infoLayout->addWidget(createMetricCaption("Department", m_detailsCard));
    infoLayout->addWidget(m_departmentValue);
    infoLayout->addWidget(createMetricCaption("Access", m_detailsCard));
    infoLayout->addWidget(m_accessValue);
    infoLayout->addWidget(createMetricCaption("Camera", m_detailsCard));
    infoLayout->addWidget(m_cameraValue);
    infoLayout->addWidget(createMetricCaption("Time", m_detailsCard));
    infoLayout->addWidget(m_timeValue);
    infoLayout->addStretch();

    detailsContent->addWidget(m_portraitLabel);
    detailsContent->addLayout(infoLayout, 1);
    detailsLayout->addLayout(detailsContent);

    QVBoxLayout* metricsLayout = nullptr;
    m_metricsCard = createCard("System Metrics", metricsLayout, m_rightSplitter);
    auto* metricsGrid = new QGridLayout{};
    metricsGrid->setHorizontalSpacing(18);
    metricsGrid->setVerticalSpacing(10);

    m_registeredProfilesValue = createMetricValue(m_metricsCard);
    m_onlineCamerasValue = createMetricValue(m_metricsCard);
    m_recognizedValue = createMetricValue(m_metricsCard);
    m_unknownValue = createMetricValue(m_metricsCard);

    metricsGrid->addWidget(createMetricCaption("Profiles", m_metricsCard), 0, 0);
    metricsGrid->addWidget(m_registeredProfilesValue, 1, 0);
    metricsGrid->addWidget(createMetricCaption("Cameras Online", m_metricsCard), 0, 1);
    metricsGrid->addWidget(m_onlineCamerasValue, 1, 1);
    metricsGrid->addWidget(createMetricCaption("Recognized", m_metricsCard), 2, 0);
    metricsGrid->addWidget(m_recognizedValue, 3, 0);
    metricsGrid->addWidget(createMetricCaption("Unknown", m_metricsCard), 2, 1);
    metricsGrid->addWidget(m_unknownValue, 3, 1);
    metricsLayout->addLayout(metricsGrid);

    rightLayout->addWidget(m_rightSplitter);

    rootLayout->addWidget(m_rootSplitter);

    m_rootSplitter->setStretchFactor(0, 7);
    m_rootSplitter->setStretchFactor(1, 2);
    m_rightSplitter->setStretchFactor(0, 0);
    m_rightSplitter->setStretchFactor(1, 3);
    m_rightSplitter->setStretchFactor(2, 4);
    m_metricsCard->setVisible(false);
    m_rootSplitter->setSizes({1420, 330});
    m_rightSplitter->setSizes({0, 380, 520, 0});

    connect(m_expandGridButton, &QPushButton::clicked, this, &DashboardPage::showExpandedGrid);
}

void DashboardPage::setSources(
    const std::vector<core::VideoSourceConfig>& sources,
    int primaryCameraId) {
    m_sources = sources;
    m_primaryCameraId = primaryCameraId;

    clearGridLayout(m_secondaryGridLayout, false);
    for (const auto& [cameraId, feed] : m_feedWidgets) {
        Q_UNUSED(cameraId);
        if (feed != nullptr) {
            feed->deleteLater();
        }
    }
    m_feedWidgets.clear();
    m_expandedFeedWidgets.clear();
    m_cameraStates.clear();
    m_cameraStatusMessages.clear();
    m_cameraFrames.clear();
    m_cleanCameraFrames.clear();
    m_primaryFeed = nullptr;

    m_primaryCameraId = resolvedPrimaryCameraId();

    if (m_controlCameraCombo != nullptr) {
        m_controlCameraCombo->blockSignals(true);
        m_controlCameraCombo->clear();
        for (const auto& source : m_sources) {
            if (!source.enabled) {
                continue;
            }

            m_controlCameraCombo->addItem(QString::fromStdString(source.name), source.id);
            if (source.id == m_primaryCameraId) {
                m_controlCameraCombo->setCurrentIndex(m_controlCameraCombo->count() - 1);
            }
        }
        m_controlCameraCombo->blockSignals(false);
    }

    for (const auto& source : m_sources) {
        if (!source.enabled) {
            continue;
        }

        auto* feed = new CameraFeedWidget{QString::fromStdString(source.name), m_secondaryGridHost};
        feed->setCameraId(source.id);
        feed->setPromotable(source.id != m_primaryCameraId);
        feed->setOnline(false, "CONNECTING");
        feed->clearFrame("Waiting for video");
        feed->setCompactMode(source.id != m_primaryCameraId);
        feed->setMinimumHeight(kSecondaryMinimumHeight);
        connect(
            feed,
            &CameraFeedWidget::primaryRequested,
            this,
            &DashboardPage::primaryCameraRequested);
        m_feedWidgets[source.id] = feed;
        m_cameraStates[source.id] = false;
        m_cameraStatusMessages[source.id] = "CONNECTING";
        if (source.id == m_primaryCameraId) {
            m_primaryFeed = feed;
        }
    }

    rebuildSecondaryGrid();
    rebuildExpandedGrid();
    refreshControlPanelCameraState();
    updateMetrics();
}

void DashboardPage::setPrimaryCamera(int cameraId) {
    const auto sourceIt = std::find_if(
        m_sources.begin(),
        m_sources.end(),
        [cameraId](const auto& source) { return source.id == cameraId && source.enabled; });
    if (sourceIt == m_sources.end()) {
        return;
    }

    const auto feedIt = m_feedWidgets.find(cameraId);
    if (feedIt == m_feedWidgets.end() || feedIt->second == nullptr) {
        return;
    }

    m_primaryCameraId = cameraId;
    m_primaryFeed = feedIt->second;

    if (m_controlCameraCombo != nullptr) {
        m_controlCameraCombo->blockSignals(true);
        const int comboIndex = m_controlCameraCombo->findData(cameraId);
        if (comboIndex >= 0) {
            m_controlCameraCombo->setCurrentIndex(comboIndex);
        }
        m_controlCameraCombo->blockSignals(false);
    }

    rebuildSecondaryGrid();
    rebuildExpandedGrid();
    refreshControlPanelCameraState();
}

void DashboardPage::loadRecentEvents(const std::vector<core::RecognitionEvent>& events) {
    m_eventsList->clear();
    m_recognizedCount = 0;
    m_unknownCount = 0;

    for (auto iterator = events.rbegin(); iterator != events.rend(); ++iterator) {
        appendEventItem(*iterator, false);
        if (iterator->recognized) {
            ++m_recognizedCount;
        } else {
            ++m_unknownCount;
        }
    }

    if (!events.empty()) {
        updateDetails(events.front());
    }

    updateMetrics();
}

void DashboardPage::setRegisteredProfiles(int count) {
    m_registeredProfiles = count;
    updateMetrics();
}

void DashboardPage::highlightSection(Section section) {
    clearSectionHighlights();

    switch (section) {
    case Section::Overview:
        setSectionActive(m_liveFeedCard, true);
        break;
    case Section::Cameras:
        setSectionActive(m_cameraGridCard, true);
        break;
    case Section::Events:
        setSectionActive(m_eventsCard, true);
        break;
    case Section::People:
        setSectionActive(m_detailsCard, true);
        break;
    case Section::Metrics:
        setSectionActive(m_metricsCard, true);
        break;
    }

    QTimer::singleShot(2200, this, [this]() {
        clearSectionHighlights();
    });
}

QImage DashboardPage::currentFrameForCamera(int cameraId) const {
    const auto cleanFrameIt = m_cleanCameraFrames.find(cameraId);
    if (cleanFrameIt != m_cleanCameraFrames.end() && !cleanFrameIt->second.isNull()) {
        return cleanFrameIt->second;
    }

    const auto iterator = m_feedWidgets.find(cameraId);
    if (iterator != m_feedWidgets.end() && iterator->second != nullptr) {
        return iterator->second->currentFrame();
    }

    return {};
}

void DashboardPage::updateFrame(int cameraId, const QImage& frame) {
    m_cameraFrames[cameraId] = frame;

    const auto iterator = m_feedWidgets.find(cameraId);
    if (iterator != m_feedWidgets.end() && iterator->second != nullptr) {
        iterator->second->setFrame(frame);
    }

    const auto expandedIt = m_expandedFeedWidgets.find(cameraId);
    if (expandedIt != m_expandedFeedWidgets.end() && expandedIt->second != nullptr) {
        expandedIt->second->setFrame(frame);
    }
}

void DashboardPage::updateCleanFrame(int cameraId, const QImage& frame) {
    if (!frame.isNull()) {
        m_cleanCameraFrames[cameraId] = frame;
    }
}

void DashboardPage::updateStatus(int cameraId, bool online, const QString& message) {
    m_cameraStatusMessages[cameraId] = message;

    const auto iterator = m_feedWidgets.find(cameraId);
    if (iterator != m_feedWidgets.end() && iterator->second != nullptr) {
        iterator->second->setOnline(online, message);
    }

    const auto stateIterator = m_cameraStates.find(cameraId);
    if (stateIterator != m_cameraStates.end()) {
        stateIterator->second = online;
    }

    const auto expandedIt = m_expandedFeedWidgets.find(cameraId);
    if (expandedIt != m_expandedFeedWidgets.end() && expandedIt->second != nullptr) {
        expandedIt->second->setOnline(online, message);
    }

    if (m_controlCameraCombo != nullptr && m_controlCameraCombo->currentData().toInt() == cameraId) {
        refreshControlPanelCameraState();
    }

    updateMetrics();
}

void DashboardPage::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (m_resizeRebuildTimer != nullptr) {
        m_resizeRebuildTimer->start();
    }
}

void DashboardPage::appendEvent(const diploma::core::RecognitionEvent& event) {
    appendEventItem(event, true);
    updateDetails(event);

    if (event.recognized) {
        ++m_recognizedCount;
    } else {
        ++m_unknownCount;
    }

    if (m_eventsList->count() > 30) {
        delete m_eventsList->takeItem(m_eventsList->count() - 1);
    }

    updateMetrics();
}

void DashboardPage::appendEventItem(const core::RecognitionEvent& event, bool prepend) {
    const QString label =
        QString::fromStdString(event.personName)
        + "\n"
        + QString::fromStdString(event.cameraName)
        + "  |  "
        + QString::fromStdString(event.occurredAt);

    auto* item = new QListWidgetItem{label};
    if (prepend) {
        m_eventsList->insertItem(0, item);
    } else {
        m_eventsList->addItem(item);
    }
}

void DashboardPage::updateDetails(const core::RecognitionEvent& event) {
    m_nameValue->setText(QString::fromStdString(event.personName));
    m_roleValue->setText(QString::fromStdString(event.role));
    m_departmentValue->setText(QString::fromStdString(event.department));
    m_accessValue->setText(QString::fromStdString(event.accessLevel));
    m_cameraValue->setText(QString::fromStdString(event.cameraName));
    m_timeValue->setText(QString::fromStdString(event.occurredAt));

    const QString portraitCandidate = QString::fromStdString(
        event.portraitPath.empty() ? event.snapshotPath : event.portraitPath);

    const auto portraitImage = loadImageWithOpenCvFallback(portraitCandidate);
    if (portraitImage.isNull()) {
        m_portraitLabel->setText("No portrait");
        m_portraitLabel->setPixmap({});
        return;
    }

    m_portraitLabel->setText({});
    m_portraitLabel->setPixmap(QPixmap::fromImage(portraitImage).scaled(
        QSize{kPortraitWidth, kPortraitHeight},
        Qt::KeepAspectRatioByExpanding,
        Qt::SmoothTransformation));
}

void DashboardPage::updateMetrics() {
    int onlineCount = 0;
    for (const auto& [cameraId, isOnline] : m_cameraStates) {
        Q_UNUSED(cameraId);
        if (isOnline) {
            ++onlineCount;
        }
    }

    m_registeredProfilesValue->setText(QString::number(m_registeredProfiles));
    m_onlineCamerasValue->setText(QString::number(onlineCount));
    m_recognizedValue->setText(QString::number(m_recognizedCount));
    m_unknownValue->setText(QString::number(m_unknownCount));

    if (m_controlOnlineValue != nullptr) {
        m_controlOnlineValue->setText(QString::number(onlineCount));
    }
}

void DashboardPage::refreshControlPanelCameraState() {
    if (m_controlCameraCombo == nullptr || m_controlStatusValue == nullptr) {
        return;
    }

    const int cameraId = m_controlCameraCombo->currentData().toInt();
    if (cameraId <= 0) {
        m_controlStatusValue->setText("NO CAMERA");
        m_controlStatusValue->setObjectName("statusOffline");
    } else {
        const auto stateIt = m_cameraStates.find(cameraId);
        const bool online = stateIt != m_cameraStates.end() ? stateIt->second : false;
        const auto messageIt = m_cameraStatusMessages.find(cameraId);
        m_controlStatusValue->setText(
            messageIt != m_cameraStatusMessages.end() ? messageIt->second : QString{"WAITING"});
        m_controlStatusValue->setObjectName(online ? "statusOnline" : "statusOffline");
    }

    m_controlStatusValue->style()->unpolish(m_controlStatusValue);
    m_controlStatusValue->style()->polish(m_controlStatusValue);
    m_controlStatusValue->update();
}

void DashboardPage::rebuildSecondaryGrid() {
    if (m_secondaryGridLayout == nullptr || m_secondaryGridHost == nullptr) {
        return;
    }

    clearGridLayout(m_secondaryGridLayout, false);
    const auto stalePlaceholders =
        m_secondaryGridHost->findChildren<QLabel*>("wallPlaceholder", Qt::FindDirectChildrenOnly);
    for (auto* placeholder : stalePlaceholders) {
        placeholder->deleteLater();
    }

    for (int index = 0; index < 6; ++index) {
        m_secondaryGridLayout->setColumnStretch(index, 0);
        m_secondaryGridLayout->setRowStretch(index, 0);
    }
    for (const auto& [cameraId, feed] : m_feedWidgets) {
        Q_UNUSED(cameraId);
        if (feed != nullptr) {
            feed->hide();
        }
    }

    std::vector<int> orderedCameraIds;
    if (m_primaryCameraId > 0) {
        orderedCameraIds.push_back(m_primaryCameraId);
    }

    const auto secondaryIds = activeSecondaryCameraIds();
    orderedCameraIds.insert(orderedCameraIds.end(), secondaryIds.begin(), secondaryIds.end());

    if (m_expandGridButton != nullptr) {
        m_expandGridButton->setEnabled(!orderedCameraIds.empty());
    }

    if (orderedCameraIds.empty()) {
        auto* placeholder = new QLabel{"No cameras are enabled in app_config.yaml", m_secondaryGridHost};
        placeholder->setObjectName("wallPlaceholder");
        placeholder->setAlignment(Qt::AlignCenter);
        placeholder->setWordWrap(true);
        m_secondaryGridLayout->addWidget(placeholder, 0, 0);
        return;
    }

    auto addFeed = [this](int cameraId, int row, int column, int rowSpan, int columnSpan, bool featured) {
        const auto widgetIt = m_feedWidgets.find(cameraId);
        if (widgetIt == m_feedWidgets.end() || widgetIt->second == nullptr) {
            return;
        }

        auto* feed = widgetIt->second;
        feed->setCompactMode(!featured);
        feed->setPromotable(cameraId != m_primaryCameraId);
        feed->setMinimumHeight(featured ? 360 : 96);
        feed->setMaximumHeight(QWIDGETSIZE_MAX);
        feed->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        feed->show();
        m_secondaryGridLayout->addWidget(feed, row, column, rowSpan, columnSpan);
    };

    const int cameraCount = static_cast<int>(orderedCameraIds.size());
    const int layoutSlots = std::max(1, m_requestedGridSlots);
    if (layoutSlots <= 1 || cameraCount == 1) {
        addFeed(orderedCameraIds.front(), 0, 0, 1, 1, true);
        m_secondaryGridLayout->setRowStretch(0, 1);
        m_secondaryGridLayout->setColumnStretch(0, 1);
        return;
    }

    if (layoutSlots == 3) {
        addFeed(orderedCameraIds.front(), 0, 0, 2, 2, true);
        for (int index = 1; index < std::min(cameraCount, 3); ++index) {
            addFeed(orderedCameraIds.at(static_cast<std::size_t>(index)), index - 1, 2, 1, 1, false);
        }

        m_secondaryGridLayout->setColumnStretch(0, 3);
        m_secondaryGridLayout->setColumnStretch(1, 3);
        m_secondaryGridLayout->setColumnStretch(2, 2);
        m_secondaryGridLayout->setRowStretch(0, 1);
        m_secondaryGridLayout->setRowStretch(1, 1);
        return;
    }

    if (layoutSlots == 8) {
        addFeed(orderedCameraIds.front(), 0, 0, 3, 3, true);

        const std::vector<std::pair<int, int>> secondaryPositions{
            {0, 3},
            {1, 3},
            {2, 3},
            {3, 0},
            {3, 1},
            {3, 2},
            {3, 3},
        };

        const int visibleCount = std::min(cameraCount, 8);
        for (int index = 1; index < visibleCount; ++index) {
            const auto [row, column] = secondaryPositions.at(static_cast<std::size_t>(index - 1));
            addFeed(orderedCameraIds.at(static_cast<std::size_t>(index)), row, column, 1, 1, false);
        }

        for (int index = 0; index < 4; ++index) {
            m_secondaryGridLayout->setColumnStretch(index, 1);
            m_secondaryGridLayout->setRowStretch(index, 1);
        }
        return;
    }

    const int columns = layoutSlots >= 16 ? 4 : (layoutSlots >= 9 ? 3 : 2);
    const int visibleCount = std::min(cameraCount, layoutSlots);
    const int rows = (visibleCount + columns - 1) / columns;
    for (int index = 0; index < visibleCount; ++index) {
        const int cameraId = orderedCameraIds.at(static_cast<std::size_t>(index));
        addFeed(cameraId, index / columns, index % columns, 1, 1, false);
    }

    for (int column = 0; column < columns; ++column) {
        m_secondaryGridLayout->setColumnStretch(column, 1);
    }
    for (int row = 0; row < rows; ++row) {
        m_secondaryGridLayout->setRowStretch(row, 1);
    }
}

void DashboardPage::rebuildExpandedGrid() {
    if (m_expandedGridDialog.isNull() || m_expandedGridLayout == nullptr || m_expandedGridHost == nullptr) {
        return;
    }

    clearGridLayout(m_expandedGridLayout, true);
    m_expandedFeedWidgets.clear();

    std::vector<int> orderedCameraIds;
    if (m_primaryCameraId > 0) {
        orderedCameraIds.push_back(m_primaryCameraId);
    }

    const auto secondaryIds = activeSecondaryCameraIds();
    orderedCameraIds.insert(orderedCameraIds.end(), secondaryIds.begin(), secondaryIds.end());

    if (orderedCameraIds.empty()) {
        auto* placeholder = new QLabel{"No active cameras in config", m_expandedGridHost};
        placeholder->setObjectName("mutedText");
        placeholder->setAlignment(Qt::AlignCenter);
        placeholder->setWordWrap(true);
        m_expandedGridLayout->addWidget(placeholder, 0, 0);
        return;
    }

    const int availableWidth = std::max(m_expandedGridDialog->width() - 120, 900);
    const int columns = gridColumnsForCount(static_cast<int>(orderedCameraIds.size()), availableWidth);

    for (int index = 0; index < static_cast<int>(orderedCameraIds.size()); ++index) {
        const int cameraId = orderedCameraIds.at(static_cast<std::size_t>(index));
        const auto sourceIt = std::find_if(
            m_sources.begin(),
            m_sources.end(),
            [cameraId](const auto& source) { return source.id == cameraId; });

        QString title = QString("Camera %1").arg(cameraId);
        if (sourceIt != m_sources.end()) {
            title = QString::fromStdString(sourceIt->name);
        }
        if (cameraId == m_primaryCameraId) {
            title += "  [Primary]";
        }

        auto* feed = new CameraFeedWidget{title, m_expandedGridHost};
        feed->setPromotable(false);
        feed->setCameraId(cameraId);
        feed->setMinimumHeight(260);

        const auto frameIt = m_cameraFrames.find(cameraId);
        if (frameIt != m_cameraFrames.end() && !frameIt->second.isNull()) {
            feed->setFrame(frameIt->second);
        } else {
            feed->clearFrame("Waiting for video");
        }

        const auto stateIt = m_cameraStates.find(cameraId);
        const bool online = stateIt != m_cameraStates.end() ? stateIt->second : false;
        const auto messageIt = m_cameraStatusMessages.find(cameraId);
        feed->setOnline(online, messageIt != m_cameraStatusMessages.end() ? messageIt->second : "OFFLINE");

        const int row = index / columns;
        const int column = index % columns;
        m_expandedGridLayout->addWidget(feed, row, column);
        m_expandedFeedWidgets[cameraId] = feed;
    }

    for (int column = 0; column < columns; ++column) {
        m_expandedGridLayout->setColumnStretch(column, 1);
    }
}

void DashboardPage::showExpandedGrid() {
    if (!m_expandedGridDialog.isNull()) {
        m_expandedGridDialog->show();
        m_expandedGridDialog->raise();
        m_expandedGridDialog->activateWindow();
        rebuildExpandedGrid();
        return;
    }

    auto* dialog = new QDialog{this};
    dialog->setAttribute(Qt::WA_DeleteOnClose, true);
    dialog->setWindowTitle("All Active Cameras");
    dialog->resize(1440, 900);
    dialog->setModal(false);

    auto* rootLayout = new QVBoxLayout{dialog};
    rootLayout->setContentsMargins(14, 14, 14, 14);
    rootLayout->setSpacing(10);

    auto* hintLabel = new QLabel{
        "Live grid of all enabled cameras. The view updates together with the main dashboard.",
        dialog};
    hintLabel->setObjectName("mutedText");
    hintLabel->setWordWrap(true);
    rootLayout->addWidget(hintLabel);

    auto* scrollArea = new QScrollArea{dialog};
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    rootLayout->addWidget(scrollArea, 1);

    m_expandedGridHost = new QWidget{scrollArea};
    m_expandedGridLayout = new QGridLayout{m_expandedGridHost};
    m_expandedGridLayout->setContentsMargins(4, 4, 4, 4);
    m_expandedGridLayout->setHorizontalSpacing(10);
    m_expandedGridLayout->setVerticalSpacing(10);
    scrollArea->setWidget(m_expandedGridHost);

    m_expandedGridDialog = dialog;
    connect(dialog, &QDialog::finished, this, [this]() {
        m_expandedFeedWidgets.clear();
        m_expandedGridLayout = nullptr;
        m_expandedGridHost = nullptr;
        m_expandedGridDialog = nullptr;
    });

    rebuildExpandedGrid();
    dialog->show();
}

void DashboardPage::resetPrimaryFeed() {
    if (m_primaryFeed == nullptr) {
        return;
    }

    m_primaryFeed->setCameraId(0);
    m_primaryFeed->setTitle("Primary camera");
    m_primaryFeed->setPromotable(false);
    m_primaryFeed->setOnline(false, "DISABLED");
    m_primaryFeed->clearFrame("No active camera");
}

int DashboardPage::resolvedPrimaryCameraId() const {
    const auto enabledIt = std::find_if(
        m_sources.begin(),
        m_sources.end(),
        [this](const auto& source) { return source.id == m_primaryCameraId && source.enabled; });
    if (enabledIt != m_sources.end()) {
        return enabledIt->id;
    }

    const auto firstEnabledIt = std::find_if(
        m_sources.begin(),
        m_sources.end(),
        [](const auto& source) { return source.enabled; });
    if (firstEnabledIt != m_sources.end()) {
        return firstEnabledIt->id;
    }

    return 0;
}

std::vector<int> DashboardPage::activeSecondaryCameraIds() const {
    std::vector<int> ids;
    ids.reserve(m_sources.size());

    for (const auto& source : m_sources) {
        if (!source.enabled || source.id == m_primaryCameraId) {
            continue;
        }

        ids.push_back(source.id);
    }

    return ids;
}

int DashboardPage::secondaryGridColumns() const {
    const auto secondaryIds = activeSecondaryCameraIds();
    const int availableWidth = m_secondaryScrollArea != nullptr
        ? std::max(m_secondaryScrollArea->viewport()->width(), 320)
        : 800;
    const int availableHeight = m_secondaryScrollArea != nullptr
        ? std::max(m_secondaryScrollArea->viewport()->height(), kSecondaryMinimumHeight)
        : kSecondaryMinimumHeight;
    return gridColumnsForCount(
        static_cast<int>(secondaryIds.size()),
        availableWidth,
        availableHeight);
}

void DashboardPage::setSectionActive(QFrame* card, bool active) {
    if (card == nullptr) {
        return;
    }

    card->setProperty("sectionActive", active);
    style()->unpolish(card);
    style()->polish(card);
    card->update();
}

void DashboardPage::clearSectionHighlights() {
    setSectionActive(m_liveFeedCard, false);
    setSectionActive(m_cameraGridCard, false);
    setSectionActive(m_eventsCard, false);
    setSectionActive(m_detailsCard, false);
    setSectionActive(m_metricsCard, false);
}

} // namespace diploma::ui
