#include "MainWindow.h"

#include "../app/Paths.h"
#include "CameraCatalogDialog.h"
#include "DashboardPage.h"
#include "EventLogDialog.h"
#include "PeopleDirectoryDialog.h"
#include "RegisterPersonDialog.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <system_error>

namespace diploma::ui {
namespace {

constexpr int kTableRowHeight = 58;
constexpr int kArchivePageLimit = 50;

QPushButton* createNavButton(
    const QString& text,
    bool checked,
    QWidget* parent,
    bool checkable = true) {
    auto* button = new QPushButton{text, parent};
    button->setCheckable(checkable);
    button->setChecked(checkable && checked);
    button->setObjectName("navButton");
    button->setMinimumHeight(44);
    return button;
}

QPushButton* createActionButton(
    const QString& text,
    QWidget* parent,
    const char* objectName = "actionButton") {
    auto* button = new QPushButton{text, parent};
    button->setObjectName(objectName);
    button->setMinimumHeight(40);
    return button;
}

QPushButton* createGhostButton(const QString& text, QWidget* parent) {
    return createActionButton(text, parent, "ghostButton");
}

QLabel* createHeaderBadge(const QString& text, QWidget* parent) {
    auto* label = new QLabel{text, parent};
    label->setObjectName("headerBadge");
    return label;
}

QLabel* createPageTitle(const QString& title, QWidget* parent) {
    auto* label = new QLabel{title, parent};
    label->setObjectName("pageTitle");
    return label;
}

QLabel* createMutedText(const QString& text, QWidget* parent) {
    auto* label = new QLabel{text, parent};
    label->setObjectName("mutedText");
    return label;
}

QLabel* createStatusBadge(const QString& text, const QString& status, QWidget* parent) {
    auto* label = new QLabel{text, parent};
    label->setObjectName("statusBadge");
    label->setProperty("status", status);
    label->setAlignment(Qt::AlignCenter);
    return label;
}

QFrame* createPanel(QWidget* parent) {
    auto* panel = new QFrame{parent};
    panel->setObjectName("modernPanel");
    return panel;
}

QLineEdit* createSearchBox(const QString& placeholder, QWidget* parent) {
    auto* input = new QLineEdit{parent};
    input->setObjectName("searchBox");
    input->setPlaceholderText(placeholder);
    input->setMinimumHeight(42);
    return input;
}

QLineEdit* createLineEdit(const QString& text, QWidget* parent) {
    auto* input = new QLineEdit{parent};
    input->setObjectName("modernLineEdit");
    input->setText(text);
    input->setMinimumHeight(42);
    return input;
}

QCheckBox* createCheckBox(const QString& text, bool checked, QWidget* parent) {
    auto* checkBox = new QCheckBox{text, parent};
    checkBox->setObjectName("modernSwitch");
    checkBox->setChecked(checked);
    return checkBox;
}

QComboBox* createCombo(const QStringList& values, QWidget* parent) {
    auto* combo = new QComboBox{parent};
    combo->setObjectName("modernCombo");
    combo->addItems(values);
    combo->setMinimumHeight(42);
    return combo;
}

QTableWidget* createTable(const QStringList& headers, QWidget* parent) {
    auto* table = new QTableWidget{parent};
    table->setObjectName("modernTable");
    table->setColumnCount(headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setStretchLastSection(true);
    table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setShowGrid(false);
    table->setAlternatingRowColors(false);
    table->setFocusPolicy(Qt::NoFocus);
    table->setMinimumHeight(360);
    return table;
}

QTableWidgetItem* setTableText(QTableWidget* table, int row, int column, const QString& text) {
    auto* item = new QTableWidgetItem{text};
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    table->setItem(row, column, item);
    return item;
}

void setEmptyTable(QTableWidget* table, const QString& message) {
    if (table == nullptr) {
        return;
    }

    table->clearContents();
    table->clearSpans();
    table->setRowCount(1);
    const int columns = std::max(1, table->columnCount());
    table->setSpan(0, 0, 1, columns);
    auto* item = setTableText(table, 0, 0, message);
    item->setTextAlignment(Qt::AlignCenter);
    table->setRowHeight(0, 76);
}

QFrame* createMetricCard(
    const QString& title,
    QLabel*& valueLabel,
    const QString& subtitle,
    QWidget* parent) {
    auto* card = createPanel(parent);
    auto* layout = new QVBoxLayout{card};
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(6);

    layout->addWidget(createMutedText(title, card));
    valueLabel = new QLabel{"0", card};
    valueLabel->setObjectName("metricValue");
    layout->addWidget(valueLabel);

    auto* subtitleLabel = new QLabel{subtitle, card};
    subtitleLabel->setObjectName("successText");
    layout->addWidget(subtitleLabel);
    return card;
}

QFrame* createSettingsCard(const QString& title, QWidget* parent) {
    auto* card = createPanel(parent);
    auto* layout = new QVBoxLayout{card};
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(10);

    auto* titleLabel = new QLabel{title, card};
    titleLabel->setObjectName("cardTitle");
    layout->addWidget(titleLabel);
    return card;
}

QVBoxLayout* panelBody(QFrame* panel) {
    return qobject_cast<QVBoxLayout*>(panel->layout());
}

void addFormRow(QVBoxLayout* layout, const QString& label, QWidget* editor, QWidget* parent) {
    layout->addWidget(createMutedText(label, parent));
    layout->addWidget(editor);
}

QCursor createCustomCursor() {
    QPixmap pixmap{32, 32};
    pixmap.fill(Qt::transparent);

    QPainter painter{&pixmap};
    painter.setRenderHint(QPainter::Antialiasing, true);

    QPainterPath arrow;
    arrow.moveTo(4.0, 3.0);
    arrow.lineTo(4.0, 23.0);
    arrow.lineTo(9.0, 18.5);
    arrow.lineTo(12.5, 27.5);
    arrow.lineTo(16.5, 25.8);
    arrow.lineTo(12.7, 17.2);
    arrow.lineTo(20.0, 17.0);
    arrow.closeSubpath();

    painter.fillPath(arrow, QColor{"#d7efff"});
    painter.setPen(QPen{QColor{"#0d2336"}, 1.8});
    painter.drawPath(arrow);
    return QCursor{pixmap, 4, 3};
}

QString formatIssues(const std::vector<std::string>& issues) {
    if (issues.empty()) {
        return {};
    }

    QStringList lines;
    lines.push_back(QString::fromStdString(issues.front()));
    if (issues.size() > 1) {
        lines.push_back(QString("+%1 warning(s)").arg(static_cast<int>(issues.size() - 1)));
    }

    return lines.join("  ");
}

QFrame* createWarningBanner(const std::vector<std::string>& issues, QWidget* parent) {
    auto* frame = new QFrame{parent};
    frame->setObjectName("warningBanner");

    auto* layout = new QVBoxLayout{frame};
    layout->setContentsMargins(14, 10, 14, 10);
    layout->setSpacing(4);
    layout->addWidget(createStatusBadge(
        QString("Безопасный режим: %1 предупреждений").arg(issues.size()),
        "warning",
        frame));

    auto* bodyLabel = new QLabel{formatIssues(issues), frame};
    bodyLabel->setObjectName("warningText");
    bodyLabel->setWordWrap(true);
    layout->addWidget(bodyLabel);
    return frame;
}

QString pathToQString(const std::filesystem::path& path) {
#ifdef _WIN32
    return QString::fromStdWString(path.wstring());
#else
    return QString::fromStdString(path.string());
#endif
}

std::filesystem::path pathFromQString(const QString& text) {
#ifdef _WIN32
    return std::filesystem::path{text.toStdWString()};
#else
    return std::filesystem::path{text.toStdString()};
#endif
}

void setPreviewImage(QLabel* label, const std::filesystem::path& path, const QString& fallback) {
    if (label == nullptr) {
        return;
    }

    std::error_code errorCode;
    if (!path.empty() && std::filesystem::exists(path, errorCode) && !errorCode) {
        QPixmap pixmap{pathToQString(path)};
        if (!pixmap.isNull()) {
            const QSize targetSize = label->size().isEmpty() ? QSize{320, 220} : label->size();
            label->setPixmap(pixmap.scaled(targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            label->setText({});
            return;
        }
    }

    label->setPixmap({});
    label->setText(fallback);
}

std::filesystem::path firstAvailableImage(const core::FaceProfile& profile) {
    if (!profile.previewImagePath.empty()) {
        return profile.previewImagePath;
    }
    if (!profile.referenceImagePaths.empty()) {
        return profile.referenceImagePaths.front();
    }
    return {};
}

QString sourceKindLabel(const core::VideoSourceConfig& source) {
    switch (source.kind) {
    case core::SourceKind::CameraIndex:
        return "Локальная камера";
    case core::SourceKind::Http:
        return "HTTP stream";
    case core::SourceKind::Rtsp:
        return "RTSP stream";
    case core::SourceKind::VideoFile:
        return "Видеофайл";
    }
    return "Камера";
}

QString sourceAddress(const core::VideoSourceConfig& source) {
    if (!source.connection.host.empty()) {
        QString address = QString::fromStdString(source.connection.host);
        if (source.connection.port > 0) {
            address += QString(":%1").arg(source.connection.port);
        }
        return address;
    }
    if (source.kind == core::SourceKind::CameraIndex) {
        return source.value.empty() ? "0" : QString::fromStdString(source.value);
    }
    if (!source.value.empty()) {
        return QString::fromStdString(source.value);
    }
    return "-";
}

QString sourceConnectionText(const core::VideoSourceConfig& source) {
    if (source.connection.isConfigured()) {
        auto text = QString::fromStdString(source.connection.buildUrl());
        if (!source.connection.password.empty()) {
            text.replace(QString::fromStdString(source.connection.password), "***");
        }
        return text;
    }
    return sourceAddress(source);
}

QString eventTypeLabel(const core::RecognitionEvent& event) {
    return event.recognized ? "Распознавание" : "Неизвестное лицо";
}

QString eventDescription(const core::RecognitionEvent& event) {
    if (!event.message.empty()) {
        return QString::fromStdString(event.message);
    }

    if (event.recognized) {
        return QString("Распознан профиль \"%1\". Сходство: %2%")
            .arg(QString::fromStdString(event.personName))
            .arg(QString::number(event.similarity * 100.0, 'f', 1));
    }

    return "Лицо обнаружено, совпадение с зарегистрированными профилями не найдено.";
}

int safeIntFromLine(const QLineEdit* edit, int fallback, int minValue, int maxValue) {
    if (edit == nullptr) {
        return fallback;
    }

    bool ok = false;
    const int value = edit->text().trimmed().toInt(&ok);
    return ok ? std::clamp(value, minValue, maxValue) : fallback;
}

double safeDoubleFromLine(const QLineEdit* edit, double fallback, double minValue, double maxValue) {
    if (edit == nullptr) {
        return fallback;
    }

    bool ok = false;
    const double value = edit->text().trimmed().toDouble(&ok);
    if (!ok || !std::isfinite(value)) {
        return fallback;
    }
    return std::clamp(value, minValue, maxValue);
}

std::vector<std::filesystem::path> collectSnapshotImages(const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> paths;
    std::error_code errorCode;
    if (!std::filesystem::exists(directory, errorCode) || errorCode) {
        return paths;
    }

    for (const auto& entry : std::filesystem::directory_iterator{directory, errorCode}) {
        if (errorCode) {
            break;
        }
        if (!entry.is_regular_file()) {
            continue;
        }
        const auto extension = entry.path().extension().string();
        if (extension == ".jpg" || extension == ".jpeg" || extension == ".png" || extension == ".bmp") {
            paths.push_back(entry.path());
        }
    }

    std::ranges::sort(paths, [](const auto& left, const auto& right) {
        std::error_code leftError;
        std::error_code rightError;
        return std::filesystem::last_write_time(left, leftError)
            > std::filesystem::last_write_time(right, rightError);
    });
    return paths;
}

} // namespace

MainWindow::MainWindow(
    const core::AppConfig& config,
    int registeredProfiles,
    const std::vector<core::FaceProfile>& profiles,
    const std::vector<core::RecognitionEvent>& recentEvents,
    const std::vector<std::string>& startupIssues,
    QWidget* parent)
    : QMainWindow(parent)
    , m_currentConfig(config)
    , m_profiles(profiles)
    , m_recentEvents(recentEvents) {
    setObjectName("mainWindow");
    setWindowTitle(QString::fromStdString(config.applicationName));
    resize(1780, 1040);
    setCursor(createCustomCursor());

    auto* centralWidget = new QWidget{this};
    auto* rootLayout = new QHBoxLayout{centralWidget};
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    auto* sidebar = new QFrame{centralWidget};
    sidebar->setObjectName("sidebar");
    sidebar->setFixedWidth(232);
    auto* sidebarLayout = new QVBoxLayout{sidebar};
    sidebarLayout->setContentsMargins(16, 18, 16, 16);
    sidebarLayout->setSpacing(8);

    auto* brandFrame = new QFrame{sidebar};
    brandFrame->setObjectName("brandFrame");
    auto* brandLayout = new QHBoxLayout{brandFrame};
    brandLayout->setContentsMargins(0, 0, 0, 0);
    brandLayout->setSpacing(12);
    auto* brandMark = new QLabel{"SV", brandFrame};
    brandMark->setObjectName("brandMark");
    auto* brandLabel = new QLabel{"Видеонаблюдение", brandFrame};
    brandLabel->setObjectName("brandLabel");
    brandLayout->addWidget(brandMark);
    brandLayout->addWidget(brandLabel, 1);

    auto* monitoringButton = createNavButton("Мониторинг", true, sidebar);
    auto* archiveButton = createNavButton("Архив", false, sidebar);
    auto* eventsButton = createNavButton("События", false, sidebar);
    auto* camerasButton = createNavButton("Камеры", false, sidebar);
    auto* devicesButton = createNavButton("Устройства", false, sidebar);
    auto* usersButton = createNavButton("Пользователи", false, sidebar);
    auto* alertsButton = createNavButton("Тревоги", false, sidebar);
    auto* reportsButton = createNavButton("Отчёты", false, sidebar);
    auto* settingsButton = createNavButton("Настройки", false, sidebar);
    auto* sidebarToggleButton = createNavButton("Свернуть", false, sidebar, false);

    sidebarLayout->addWidget(brandFrame);
    sidebarLayout->addSpacing(16);
    sidebarLayout->addWidget(monitoringButton);
    sidebarLayout->addWidget(archiveButton);
    sidebarLayout->addWidget(eventsButton);
    sidebarLayout->addWidget(camerasButton);
    sidebarLayout->addWidget(devicesButton);
    sidebarLayout->addWidget(usersButton);
    sidebarLayout->addWidget(alertsButton);
    sidebarLayout->addWidget(reportsButton);
    sidebarLayout->addWidget(settingsButton);
    sidebarLayout->addStretch();

    auto* systemPanel = new QFrame{sidebar};
    systemPanel->setObjectName("sidebarSystemPanel");
    auto* systemLayout = new QVBoxLayout{systemPanel};
    systemLayout->setContentsMargins(8, 8, 8, 8);
    systemLayout->setSpacing(8);
    systemLayout->addWidget(new QLabel{"Система", systemPanel});
    systemLayout->addWidget(createMutedText("Сервер:     Онлайн", systemPanel));
    systemLayout->addWidget(createMutedText(QString("Камеры:      %1").arg(config.sources.size()), systemPanel));
    systemLayout->addWidget(createMutedText(QString("Профили:     %1").arg(registeredProfiles), systemPanel));
    sidebarLayout->addWidget(systemPanel);
    sidebarLayout->addWidget(sidebarToggleButton);

    const auto sidebarExpanded = std::make_shared<bool>(true);
    const auto allNavButtons = std::make_shared<std::vector<QPushButton*>>(std::vector<QPushButton*>{
        monitoringButton, archiveButton, eventsButton, camerasButton, devicesButton,
        usersButton, alertsButton, reportsButton, settingsButton});
    const auto applySidebarMode = [=](bool expanded) {
        *sidebarExpanded = expanded;
        sidebar->setFixedWidth(expanded ? 232 : 72);
        brandLabel->setVisible(expanded);
        systemPanel->setVisible(expanded);
        monitoringButton->setText(expanded ? "Мониторинг" : "M");
        archiveButton->setText(expanded ? "Архив" : "A");
        eventsButton->setText(expanded ? "События" : "E");
        camerasButton->setText(expanded ? "Камеры" : "C");
        devicesButton->setText(expanded ? "Устройства" : "D");
        usersButton->setText(expanded ? "Пользователи" : "U");
        alertsButton->setText(expanded ? "Тревоги" : "!");
        reportsButton->setText(expanded ? "Отчёты" : "R");
        settingsButton->setText(expanded ? "Настройки" : "S");
        sidebarToggleButton->setText(expanded ? "Свернуть" : ">");
    };
    connect(sidebarToggleButton, &QPushButton::clicked, this, [=]() {
        applySidebarMode(!*sidebarExpanded);
    });

    auto* contentFrame = new QFrame{centralWidget};
    contentFrame->setObjectName("contentFrame");
    auto* contentLayout = new QVBoxLayout{contentFrame};
    contentLayout->setContentsMargins(18, 18, 18, 18);
    contentLayout->setSpacing(14);

    auto* topBar = new QFrame{contentFrame};
    topBar->setObjectName("modernTopBar");
    auto* topBarLayout = new QHBoxLayout{topBar};
    topBarLayout->setContentsMargins(6, 0, 6, 0);
    topBarLayout->setSpacing(12);

    auto* searchInput = createSearchBox("Поиск камер, событий...", topBar);
    searchInput->setMaximumWidth(410);
    m_activeSourcesChipValue = createHeaderBadge("0 камер", topBar);
    m_registeredProfilesChipValue = createHeaderBadge("0 профилей", topBar);
    auto* appGridButton = createGhostButton("▦", topBar);
    auto* notificationButton = createGhostButton("●", topBar);
    auto* adminAvatar = new QLabel{"A", topBar};
    adminAvatar->setObjectName("adminAvatar");
    auto* adminText = new QLabel{"Администратор\nadmin", topBar};
    adminText->setObjectName("adminLabel");

    topBarLayout->addWidget(searchInput);
    topBarLayout->addStretch();
    topBarLayout->addWidget(m_activeSourcesChipValue);
    topBarLayout->addWidget(m_registeredProfilesChipValue);
    topBarLayout->addWidget(appGridButton);
    topBarLayout->addWidget(notificationButton);
    topBarLayout->addWidget(adminAvatar);
    topBarLayout->addWidget(adminText);

    auto* stack = new QStackedWidget{contentFrame};
    stack->setObjectName("mainStack");

    QPushButton* startMonitoringButton = nullptr;
    QPushButton* stopMonitoringButton = nullptr;
    QPushButton* reloadConfigButton = nullptr;
    QPushButton* registerPersonButton = nullptr;
    QPushButton* eventLogButton = nullptr;
    QPushButton* peopleDirectoryButton = nullptr;
    QPushButton* configuredCamerasButton = nullptr;

    auto* monitoringPage = new QWidget{stack};
    auto* monitoringLayout = new QVBoxLayout{monitoringPage};
    monitoringLayout->setContentsMargins(0, 0, 0, 0);
    monitoringLayout->setSpacing(12);
    auto* monitoringHeader = new QHBoxLayout{};
    monitoringHeader->addWidget(createPageTitle("Мониторинг", monitoringPage));
    monitoringHeader->addStretch();
    startMonitoringButton = createActionButton("Старт", monitoringPage);
    stopMonitoringButton = createActionButton("Стоп", monitoringPage, "secondaryActionButton");
    reloadConfigButton = createActionButton("Обновить YAML", monitoringPage, "secondaryActionButton");
    monitoringHeader->addWidget(startMonitoringButton);
    monitoringHeader->addWidget(stopMonitoringButton);
    monitoringHeader->addWidget(reloadConfigButton);
    monitoringLayout->addLayout(monitoringHeader);
    m_dashboard = new DashboardPage{monitoringPage};
    m_dashboard->setSources(config.sources, config.ui.primaryCameraId);
    m_dashboard->setRegisteredProfiles(registeredProfiles);
    m_dashboard->loadRecentEvents(recentEvents);
    monitoringLayout->addWidget(m_dashboard, 1);
    stack->addWidget(monitoringPage);

    auto* archivePage = new QWidget{stack};
    auto* archiveLayout = new QVBoxLayout{archivePage};
    archiveLayout->setContentsMargins(0, 0, 0, 0);
    archiveLayout->setSpacing(14);
    auto* archiveHeader = new QHBoxLayout{};
    archiveHeader->addWidget(createPageTitle("Архив", archivePage));
    archiveHeader->addStretch();
    auto* openArchiveButton = createActionButton("Открыть папку снимков", archivePage);
    archiveHeader->addWidget(openArchiveButton);
    archiveLayout->addLayout(archiveHeader);
    auto* archivePanel = createPanel(archivePage);
    auto* archivePanelLayout = new QVBoxLayout{archivePanel};
    archivePanelLayout->setContentsMargins(14, 14, 14, 14);
    auto* archiveFilterRow = new QHBoxLayout{};
    m_archiveSearchEdit = createSearchBox("Поиск по последним снимкам...", archivePanel);
    archiveFilterRow->addWidget(m_archiveSearchEdit, 1);
    archivePanelLayout->addLayout(archiveFilterRow);
    m_archiveTable = createTable({"Превью", "Файл", "Путь", "Источник"}, archivePanel);
    archivePanelLayout->addWidget(m_archiveTable);
    archiveLayout->addWidget(archivePanel, 1);
    stack->addWidget(archivePage);

    auto* eventsPage = new QWidget{stack};
    auto* eventsLayout = new QVBoxLayout{eventsPage};
    eventsLayout->setContentsMargins(0, 0, 0, 0);
    eventsLayout->setSpacing(14);
    auto* eventsHeader = new QHBoxLayout{};
    eventsHeader->addWidget(createPageTitle("События", eventsPage));
    eventsHeader->addStretch();
    eventLogButton = createActionButton("Открыть полный журнал", eventsPage);
    eventsHeader->addWidget(eventLogButton);
    eventsLayout->addLayout(eventsHeader);
    auto* eventsBody = new QHBoxLayout{};
    auto* eventsTablePanel = createPanel(eventsPage);
    auto* eventsTableLayout = new QVBoxLayout{eventsTablePanel};
    eventsTableLayout->setContentsMargins(14, 14, 14, 14);
    auto* eventsFilterRow = new QHBoxLayout{};
    m_eventSearchEdit = createSearchBox("Поиск событий...", eventsTablePanel);
    m_eventTypeFilter = createCombo({"Все типы событий", "Распознано", "Неизвестные"}, eventsTablePanel);
    eventsFilterRow->addWidget(m_eventSearchEdit, 2);
    eventsFilterRow->addWidget(m_eventTypeFilter, 1);
    eventsFilterRow->addWidget(createCombo({"Все камеры"}, eventsTablePanel), 1);
    eventsTableLayout->addLayout(eventsFilterRow);
    m_eventsTable = createTable({"Время", "Тип события", "Камера / объект", "Описание", "Уровень", "Статус"}, eventsTablePanel);
    eventsTableLayout->addWidget(m_eventsTable, 1);
    auto* eventDetail = createPanel(eventsPage);
    auto* eventDetailLayout = new QVBoxLayout{eventDetail};
    eventDetailLayout->setContentsMargins(18, 18, 18, 18);
    eventDetailLayout->setSpacing(12);
    eventDetailLayout->addWidget(new QLabel{"Детали события", eventDetail});
    m_eventPreviewLabel = new QLabel{"Событие не выбрано", eventDetail};
    m_eventPreviewLabel->setObjectName("previewBox");
    m_eventPreviewLabel->setMinimumHeight(220);
    m_eventPreviewLabel->setAlignment(Qt::AlignCenter);
    eventDetailLayout->addWidget(m_eventPreviewLabel);
    eventDetailLayout->addWidget(createMutedText("Тип события", eventDetail));
    m_eventDetailTitle = new QLabel{"Нет данных", eventDetail};
    eventDetailLayout->addWidget(m_eventDetailTitle);
    eventDetailLayout->addWidget(createMutedText("Описание", eventDetail));
    m_eventDetailText = new QLabel{"Журнал будет заполнен реальными событиями распознавания.", eventDetail};
    m_eventDetailText->setWordWrap(true);
    eventDetailLayout->addWidget(m_eventDetailText);
    eventDetailLayout->addStretch();
    eventsBody->addWidget(eventsTablePanel, 3);
    eventsBody->addWidget(eventDetail, 1);
    eventsLayout->addLayout(eventsBody, 1);
    stack->addWidget(eventsPage);

    auto* camerasPage = new QWidget{stack};
    auto* camerasLayout = new QVBoxLayout{camerasPage};
    camerasLayout->setContentsMargins(0, 0, 0, 0);
    camerasLayout->setSpacing(14);
    auto* camerasHeader = new QHBoxLayout{};
    camerasHeader->addWidget(createPageTitle("Камеры", camerasPage));
    camerasHeader->addStretch();
    configuredCamerasButton = createActionButton("Конфигурация камер", camerasPage);
    camerasHeader->addWidget(configuredCamerasButton);
    camerasLayout->addLayout(camerasHeader);
    auto* camerasBody = new QHBoxLayout{};
    auto* camerasTablePanel = createPanel(camerasPage);
    auto* camerasTableLayout = new QVBoxLayout{camerasTablePanel};
    camerasTableLayout->setContentsMargins(14, 14, 14, 14);
    auto* camerasFilterRow = new QHBoxLayout{};
    m_cameraSearchEdit = createSearchBox("Поиск по камерам...", camerasTablePanel);
    m_cameraStateFilter = createCombo({"Все источники", "Включенные", "Отключенные"}, camerasTablePanel);
    camerasFilterRow->addWidget(m_cameraSearchEdit, 2);
    camerasFilterRow->addWidget(m_cameraStateFilter, 1);
    camerasTableLayout->addLayout(camerasFilterRow);
    m_camerasTable = createTable({"ID", "Название", "Тип", "Адрес", "Статус", "Действия"}, camerasTablePanel);
    camerasTableLayout->addWidget(m_camerasTable, 1);
    auto* cameraDetail = createPanel(camerasPage);
    auto* cameraDetailLayout = new QVBoxLayout{cameraDetail};
    cameraDetailLayout->setContentsMargins(18, 18, 18, 18);
    cameraDetailLayout->setSpacing(12);
    m_cameraDetailTitle = new QLabel{"Камера не выбрана", cameraDetail};
    m_cameraDetailTitle->setObjectName("cardTitle");
    cameraDetailLayout->addWidget(m_cameraDetailTitle);
    m_cameraPreviewLabel = new QLabel{"Нет кадра", cameraDetail};
    m_cameraPreviewLabel->setObjectName("previewBox");
    m_cameraPreviewLabel->setMinimumHeight(250);
    m_cameraPreviewLabel->setAlignment(Qt::AlignCenter);
    cameraDetailLayout->addWidget(m_cameraPreviewLabel);
    cameraDetailLayout->addWidget(createMutedText("Информация", cameraDetail));
    m_cameraDetailInfo = new QLabel{"Камеры подхватываются только из app_config.yaml.", cameraDetail};
    m_cameraDetailInfo->setWordWrap(true);
    cameraDetailLayout->addWidget(m_cameraDetailInfo);
    cameraDetailLayout->addStretch();
    camerasBody->addWidget(camerasTablePanel, 2);
    camerasBody->addWidget(cameraDetail, 1);
    camerasLayout->addLayout(camerasBody, 1);
    stack->addWidget(camerasPage);

    auto* devicesPage = new QWidget{stack};
    auto* devicesLayout = new QVBoxLayout{devicesPage};
    devicesLayout->setContentsMargins(0, 0, 0, 0);
    devicesLayout->setSpacing(14);
    devicesLayout->addWidget(createPageTitle("Устройства", devicesPage));
    auto* metricsRow = new QHBoxLayout{};
    metricsRow->addWidget(createMetricCard("Камер всего", m_totalCamerasMetric, "Из YAML-конфига", devicesPage));
    metricsRow->addWidget(createMetricCard("Включено", m_enabledCamerasMetric, "Активные источники", devicesPage));
    metricsRow->addWidget(createMetricCard("Профилей", m_profilesMetric, "Из watchlist", devicesPage));
    metricsRow->addWidget(createMetricCard("Событий", m_eventsMetric, "Из журнала", devicesPage));
    devicesLayout->addLayout(metricsRow);
    auto* devicesPanel = createPanel(devicesPage);
    auto* devicesPanelLayout = new QVBoxLayout{devicesPanel};
    devicesPanelLayout->setContentsMargins(14, 14, 14, 14);
    auto* devicesFilterRow = new QHBoxLayout{};
    m_deviceSearchEdit = createSearchBox("Поиск устройств...", devicesPanel);
    m_deviceStateFilter = createCombo({"Все состояния", "Включенные", "Отключенные"}, devicesPanel);
    devicesFilterRow->addWidget(m_deviceSearchEdit, 2);
    devicesFilterRow->addWidget(m_deviceStateFilter, 1);
    devicesPanelLayout->addLayout(devicesFilterRow);
    m_devicesTable = createTable({"Устройство", "Тип", "Адрес", "Источник данных", "Статус", "Модель"}, devicesPanel);
    devicesPanelLayout->addWidget(m_devicesTable);
    devicesLayout->addWidget(devicesPanel, 1);
    stack->addWidget(devicesPage);

    auto* usersPage = new QWidget{stack};
    auto* usersLayout = new QVBoxLayout{usersPage};
    usersLayout->setContentsMargins(0, 0, 0, 0);
    usersLayout->setSpacing(14);
    auto* usersHeader = new QHBoxLayout{};
    usersHeader->addWidget(createPageTitle("Пользователи", usersPage));
    usersHeader->addStretch();
    registerPersonButton = createActionButton("Добавить пользователя", usersPage);
    peopleDirectoryButton = createActionButton("Открыть каталог", usersPage, "secondaryActionButton");
    usersHeader->addWidget(registerPersonButton);
    usersHeader->addWidget(peopleDirectoryButton);
    usersLayout->addLayout(usersHeader);
    auto* usersBody = new QHBoxLayout{};
    auto* usersPanel = createPanel(usersPage);
    auto* usersPanelLayout = new QVBoxLayout{usersPanel};
    usersPanelLayout->setContentsMargins(14, 14, 14, 14);
    usersPanelLayout->setSpacing(12);
    auto* usersFilterRow = new QHBoxLayout{};
    m_userSearchEdit = createSearchBox("Поиск по ФИО, роли, отделу...", usersPanel);
    m_userRoleFilter = createCombo({"Все роли", "Employee", "Visitor"}, usersPanel);
    usersFilterRow->addWidget(m_userSearchEdit, 2);
    usersFilterRow->addWidget(m_userRoleFilter, 1);
    m_usersCountBadge = createHeaderBadge("Всего: 0", usersPanel);
    usersFilterRow->addWidget(m_usersCountBadge);
    usersPanelLayout->addLayout(usersFilterRow);
    m_usersTable = createTable({"Пользователь", "Отдел", "Роль", "Доступ", "Card ID", "Фото", "Действия"}, usersPanel);
    usersPanelLayout->addWidget(m_usersTable, 1);
    auto* userDetail = createPanel(usersPage);
    auto* userDetailLayout = new QVBoxLayout{userDetail};
    userDetailLayout->setContentsMargins(18, 18, 18, 18);
    userDetailLayout->setSpacing(12);
    userDetailLayout->addWidget(new QLabel{"Информация о пользователе", userDetail});
    m_userAvatarLabel = new QLabel{"-", userDetail};
    m_userAvatarLabel->setObjectName("previewBox");
    m_userAvatarLabel->setMinimumHeight(260);
    m_userAvatarLabel->setAlignment(Qt::AlignCenter);
    userDetailLayout->addWidget(m_userAvatarLabel);
    m_userNameLabel = new QLabel{"Пользователь не выбран", userDetail};
    m_userNameLabel->setObjectName("cardTitle");
    userDetailLayout->addWidget(m_userNameLabel);
    m_userMetaLabel = new QLabel{"Выберите профиль в таблице.", userDetail};
    m_userMetaLabel->setWordWrap(true);
    userDetailLayout->addWidget(m_userMetaLabel);
    userDetailLayout->addStretch();
    usersBody->addWidget(usersPanel, 3);
    usersBody->addWidget(userDetail, 1);
    usersLayout->addLayout(usersBody, 1);
    stack->addWidget(usersPage);

    auto* alertsPage = new QWidget{stack};
    auto* alertsLayout = new QVBoxLayout{alertsPage};
    alertsLayout->setContentsMargins(0, 0, 0, 0);
    alertsLayout->setSpacing(14);
    alertsLayout->addWidget(createPageTitle("Тревоги", alertsPage));
    auto* alertsPanel = createPanel(alertsPage);
    auto* alertsPanelLayout = new QVBoxLayout{alertsPanel};
    alertsPanelLayout->setContentsMargins(14, 14, 14, 14);
    m_alertsTable = createTable({"Время", "Камера", "Описание", "Статус"}, alertsPanel);
    alertsPanelLayout->addWidget(m_alertsTable);
    alertsLayout->addWidget(alertsPanel, 1);
    stack->addWidget(alertsPage);

    auto* reportsPage = new QWidget{stack};
    auto* reportsLayout = new QVBoxLayout{reportsPage};
    reportsLayout->setContentsMargins(0, 0, 0, 0);
    reportsLayout->setSpacing(14);
    reportsLayout->addWidget(createPageTitle("Отчёты", reportsPage));
    auto* reportsPanel = createPanel(reportsPage);
    auto* reportsPanelLayout = new QVBoxLayout{reportsPanel};
    reportsPanelLayout->setContentsMargins(14, 14, 14, 14);
    m_reportsTable = createTable({"Показатель", "Значение", "Источник"}, reportsPanel);
    reportsPanelLayout->addWidget(m_reportsTable);
    reportsLayout->addWidget(reportsPanel, 1);
    stack->addWidget(reportsPage);

    auto* settingsPage = new QWidget{stack};
    auto* settingsOuterLayout = new QVBoxLayout{settingsPage};
    settingsOuterLayout->setContentsMargins(0, 0, 0, 0);
    settingsOuterLayout->setSpacing(14);
    auto* settingsHeader = new QHBoxLayout{};
    settingsHeader->addWidget(createPageTitle("Настройки", settingsPage));
    settingsHeader->addStretch();
    auto* saveRawConfigButton = createActionButton("Сохранить YAML", settingsPage, "secondaryActionButton");
    settingsHeader->addWidget(saveRawConfigButton);
    auto* saveSettingsButton = createActionButton("Сохранить настройки", settingsPage);
    settingsHeader->addWidget(saveSettingsButton);
    settingsOuterLayout->addLayout(settingsHeader);
    auto* settingsScroll = new QScrollArea{settingsPage};
    settingsScroll->setWidgetResizable(true);
    settingsScroll->setFrameShape(QFrame::NoFrame);
    auto* settingsHost = new QWidget{settingsScroll};
    auto* settingsGrid = new QGridLayout{settingsHost};
    settingsGrid->setContentsMargins(0, 0, 0, 0);
    settingsGrid->setHorizontalSpacing(18);
    settingsGrid->setVerticalSpacing(18);

    auto* generalCard = createSettingsCard("Общие настройки", settingsHost);
    m_appNameEdit = createLineEdit({}, generalCard);
    m_primaryCameraEdit = createLineEdit({}, generalCard);
    m_refreshIntervalEdit = createLineEdit({}, generalCard);
    addFormRow(panelBody(generalCard), "Название системы", m_appNameEdit, generalCard);
    addFormRow(panelBody(generalCard), "ID основной камеры", m_primaryCameraEdit, generalCard);
    addFormRow(panelBody(generalCard), "Интервал обновления UI, мс", m_refreshIntervalEdit, generalCard);

    auto* databaseCard = createSettingsCard("PostgreSQL", settingsHost);
    m_dbHostEdit = createLineEdit({}, databaseCard);
    m_dbPortEdit = createLineEdit({}, databaseCard);
    m_dbNameEdit = createLineEdit({}, databaseCard);
    m_dbUserEdit = createLineEdit({}, databaseCard);
    m_dbPasswordEdit = createLineEdit({}, databaseCard);
    m_dbPasswordEdit->setEchoMode(QLineEdit::Password);
    m_dbSslModeEdit = createLineEdit({}, databaseCard);
    m_dbSyncCheck = createCheckBox("Синхронизировать watchlist при запуске", true, databaseCard);
    addFormRow(panelBody(databaseCard), "Host", m_dbHostEdit, databaseCard);
    addFormRow(panelBody(databaseCard), "Port", m_dbPortEdit, databaseCard);
    addFormRow(panelBody(databaseCard), "Database", m_dbNameEdit, databaseCard);
    addFormRow(panelBody(databaseCard), "User", m_dbUserEdit, databaseCard);
    addFormRow(panelBody(databaseCard), "Password", m_dbPasswordEdit, databaseCard);
    addFormRow(panelBody(databaseCard), "SSL mode", m_dbSslModeEdit, databaseCard);
    panelBody(databaseCard)->addWidget(m_dbSyncCheck);

    auto* detectionCard = createSettingsCard("Распознавание", settingsHost);
    m_processEveryEdit = createLineEdit({}, detectionCard);
    m_thresholdEdit = createLineEdit({}, detectionCard);
    m_stableSecondsEdit = createLineEdit({}, detectionCard);
    m_cooldownEdit = createLineEdit({}, detectionCard);
    m_minFaceSizeEdit = createLineEdit({}, detectionCard);
    m_cascadePathEdit = createLineEdit({}, detectionCard);
    m_saveUnknownFacesCheck = createCheckBox("Сохранять неизвестные лица", true, detectionCard);
    addFormRow(panelBody(detectionCard), "Обрабатывать каждый N-й кадр", m_processEveryEdit, detectionCard);
    addFormRow(panelBody(detectionCard), "Порог сходства 0..1", m_thresholdEdit, detectionCard);
    addFormRow(panelBody(detectionCard), "Стабильное лицо, сек", m_stableSecondsEdit, detectionCard);
    addFormRow(panelBody(detectionCard), "Cooldown события, сек", m_cooldownEdit, detectionCard);
    addFormRow(panelBody(detectionCard), "Минимальный размер лица", m_minFaceSizeEdit, detectionCard);
    addFormRow(panelBody(detectionCard), "Haar cascade path", m_cascadePathEdit, detectionCard);
    panelBody(detectionCard)->addWidget(m_saveUnknownFacesCheck);

    auto* storageCard = createSettingsCard("Хранилище", settingsHost);
    m_watchlistDirectoryEdit = createLineEdit({}, storageCard);
    m_snapshotsDirectoryEdit = createLineEdit({}, storageCard);
    addFormRow(panelBody(storageCard), "Каталог watchlist", m_watchlistDirectoryEdit, storageCard);
    addFormRow(panelBody(storageCard), "Каталог снимков", m_snapshotsDirectoryEdit, storageCard);

    auto* rawConfigCard = createSettingsCard("app_config.yaml", settingsHost);
    m_rawConfigEditor = new QPlainTextEdit{rawConfigCard};
    m_rawConfigEditor->setObjectName("rawConfigEditor");
    m_rawConfigEditor->setMinimumHeight(360);
    m_rawConfigEditor->setLineWrapMode(QPlainTextEdit::NoWrap);
    panelBody(rawConfigCard)->addWidget(m_rawConfigEditor);
    panelBody(rawConfigCard)->addWidget(createMutedText(
        "Здесь можно напрямую включать и выключать камеры, менять IP, порты, пороги распознавания и пути хранения.",
        rawConfigCard));

    settingsGrid->addWidget(generalCard, 0, 0);
    settingsGrid->addWidget(databaseCard, 0, 1);
    settingsGrid->addWidget(detectionCard, 0, 2);
    settingsGrid->addWidget(storageCard, 1, 0, 1, 3);
    settingsGrid->addWidget(rawConfigCard, 2, 0, 1, 3);
    settingsScroll->setWidget(settingsHost);
    settingsOuterLayout->addWidget(settingsScroll, 1);
    stack->addWidget(settingsPage);

    if (!startupIssues.empty()) {
        contentLayout->addWidget(createWarningBanner(startupIssues, contentFrame));
    }
    contentLayout->addWidget(topBar);
    contentLayout->addWidget(stack, 1);

    const auto setActivePage = [=](QPushButton* activeButton, int pageIndex, const QString& searchPlaceholder) {
        for (auto* button : *allNavButtons) {
            button->setChecked(button == activeButton);
        }
        stack->setCurrentIndex(pageIndex);
        searchInput->setPlaceholderText(searchPlaceholder);
    };

    connect(monitoringButton, &QPushButton::clicked, this, [=]() {
        setActivePage(monitoringButton, 0, "Поиск камер, событий...");
    });
    connect(archiveButton, &QPushButton::clicked, this, [=]() {
        updateArchivePage();
        setActivePage(archiveButton, 1, "Поиск в архиве...");
    });
    connect(eventsButton, &QPushButton::clicked, this, [=]() {
        setActivePage(eventsButton, 2, "Поиск событий...");
    });
    connect(camerasButton, &QPushButton::clicked, this, [=]() {
        setActivePage(camerasButton, 3, "Поиск камер...");
    });
    connect(devicesButton, &QPushButton::clicked, this, [=]() {
        setActivePage(devicesButton, 4, "Поиск устройств...");
    });
    connect(usersButton, &QPushButton::clicked, this, [=]() {
        setActivePage(usersButton, 5, "Поиск пользователей...");
    });
    connect(alertsButton, &QPushButton::clicked, this, [=]() {
        updateAlertsPage();
        setActivePage(alertsButton, 6, "Поиск тревог...");
    });
    connect(reportsButton, &QPushButton::clicked, this, [=]() {
        updateReportsPage();
        setActivePage(reportsButton, 7, "Поиск отчётов...");
    });
    connect(settingsButton, &QPushButton::clicked, this, [=]() {
        populateSettingsEditors();
        setActivePage(settingsButton, 8, "Поиск настроек...");
    });

    connect(openArchiveButton, &QPushButton::clicked, this, [this]() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(pathToQString(m_currentConfig.storage.snapshotsDirectory)));
    });
    connect(saveSettingsButton, &QPushButton::clicked, this, [this]() {
        emit settingsSaveRequested(collectSettingsConfig());
    });
    connect(saveRawConfigButton, &QPushButton::clicked, this, [this]() {
        if (m_rawConfigEditor != nullptr) {
            emit rawConfigSaveRequested(m_rawConfigEditor->toPlainText());
        }
    });
    connect(
        m_dashboard,
        &DashboardPage::primaryCameraRequested,
        this,
        [this](int cameraId) { emit primaryCameraRequested(cameraId); });
    connect(startMonitoringButton, &QPushButton::clicked, this, [this]() {
        emit startMonitoringRequested();
    });
    connect(stopMonitoringButton, &QPushButton::clicked, this, [this]() {
        emit stopMonitoringRequested();
    });
    connect(reloadConfigButton, &QPushButton::clicked, this, [this]() {
        emit reloadConfigRequested();
    });
    connect(configuredCamerasButton, &QPushButton::clicked, this, [this]() {
        emit cameraCatalogRequested();
    });
    connect(eventLogButton, &QPushButton::clicked, this, [this]() {
        emit eventLogRequested();
    });
    connect(peopleDirectoryButton, &QPushButton::clicked, this, [this]() {
        emit peopleDirectoryRequested();
    });
    connect(registerPersonButton, &QPushButton::clicked, this, [this]() {
        RegisterPersonDialog dialog{this};
        dialog.setDetectionConfig(m_currentConfig.detection);
        dialog.setCameraSources(m_currentConfig.sources, m_currentConfig.ui.primaryCameraId);
        dialog.setCameraSnapshotProvider([this](int cameraId) {
            if (m_dashboard == nullptr) {
                return QImage{};
            }
            return m_dashboard->currentFrameForCamera(cameraId);
        });

        if (dialog.exec() == QDialog::Accepted) {
            emit registerPersonRequested(
                dialog.fullName(),
                dialog.department(),
                dialog.role(),
                dialog.accessLevel(),
                dialog.cardId(),
                dialog.imagePaths());
        }
    });

    connect(m_camerasTable, &QTableWidget::currentCellChanged, this, [this](int row) {
        selectCameraRow(row);
    });
    connect(m_eventsTable, &QTableWidget::currentCellChanged, this, [this](int row) {
        selectEventRow(row);
    });
    connect(m_usersTable, &QTableWidget::currentCellChanged, this, [this](int row) {
        selectUserRow(row);
    });

    const auto refilterTables = [this]() { applyTableFilters(); };
    connect(m_cameraSearchEdit, &QLineEdit::textChanged, this, [refilterTables](const QString&) { refilterTables(); });
    connect(
        m_cameraStateFilter,
        static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
        this,
        refilterTables);
    connect(m_deviceSearchEdit, &QLineEdit::textChanged, this, [refilterTables](const QString&) { refilterTables(); });
    connect(
        m_deviceStateFilter,
        static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
        this,
        refilterTables);
    connect(m_userSearchEdit, &QLineEdit::textChanged, this, [refilterTables](const QString&) { refilterTables(); });
    connect(
        m_userRoleFilter,
        static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
        this,
        refilterTables);
    connect(m_eventSearchEdit, &QLineEdit::textChanged, this, [refilterTables](const QString&) { refilterTables(); });
    connect(
        m_eventTypeFilter,
        static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
        this,
        refilterTables);
    connect(m_archiveSearchEdit, &QLineEdit::textChanged, this, [refilterTables](const QString&) { refilterTables(); });

    rootLayout->addWidget(sidebar);
    rootLayout->addWidget(contentFrame, 1);
    setCentralWidget(centralWidget);

    updateSummary(config, registeredProfiles);
    updateCamerasPage();
    updateDevicesPage();
    updateEventsPage();
    updateUsersPage();
    updateArchivePage();
    updateAlertsPage();
    updateReportsPage();
    populateSettingsEditors();

    statusBar()->showMessage("Панель оператора готова.", 2500);
}

DashboardPage* MainWindow::dashboard() const {
    return m_dashboard;
}

void MainWindow::refreshOperationalData(
    const core::AppConfig& config,
    int registeredProfiles,
    const std::vector<core::FaceProfile>& profiles,
    const std::vector<core::RecognitionEvent>& recentEvents) {
    m_currentConfig = config;
    m_profiles = profiles;
    m_recentEvents = recentEvents;
    updateSummary(config, registeredProfiles);
    if (m_dashboard != nullptr) {
        m_dashboard->setSources(config.sources, config.ui.primaryCameraId);
        m_dashboard->setRegisteredProfiles(registeredProfiles);
        m_dashboard->loadRecentEvents(recentEvents);
    }
    updateCamerasPage();
    updateDevicesPage();
    updateEventsPage();
    updateUsersPage();
    updateArchivePage();
    updateAlertsPage();
    updateReportsPage();
    populateSettingsEditors();
}

void MainWindow::appendRecognitionEvent(const core::RecognitionEvent& event) {
    m_recentEvents.insert(m_recentEvents.begin(), event);
    if (m_recentEvents.size() > 200) {
        m_recentEvents.resize(200);
    }
    updateEventsPage();
    updateAlertsPage();
    updateReportsPage();
    updateSummary(m_currentConfig, static_cast<int>(m_profiles.size()));
}

void MainWindow::showCameraCatalog(const core::AppConfig& config) {
    CameraCatalogDialog dialog{this};
    dialog.setConfig(config, pathToQString(app::Paths::configPath()));
    dialog.exec();
}

void MainWindow::showEventLog(const std::vector<core::RecognitionEvent>& events) {
    EventLogDialog dialog{this};
    dialog.setEvents(events);
    dialog.exec();
}

void MainWindow::showPeopleDirectory(const std::vector<core::FaceProfile>& profiles) {
    PeopleDirectoryDialog dialog{this};
    dialog.setProfiles(profiles);
    connect(
        &dialog,
        &PeopleDirectoryDialog::deleteRequested,
        this,
        &MainWindow::deletePersonRequested);
    dialog.exec();
}

void MainWindow::updateSummary(const core::AppConfig& config, int registeredProfiles) {
    const int enabledSources = static_cast<int>(std::count_if(
        config.sources.begin(),
        config.sources.end(),
        [](const auto& source) { return source.enabled; }));

    if (m_registeredProfilesChipValue != nullptr) {
        m_registeredProfilesChipValue->setText(QString("%1 профил(ей)").arg(registeredProfiles));
    }
    if (m_activeSourcesChipValue != nullptr) {
        m_activeSourcesChipValue->setText(QString("%1 камер(ы)").arg(enabledSources));
    }
    if (m_usersCountBadge != nullptr) {
        m_usersCountBadge->setText(QString("Всего: %1").arg(m_profiles.size()));
    }
}

void MainWindow::updateCamerasPage() {
    if (m_camerasTable == nullptr) {
        return;
    }
    if (m_currentConfig.sources.empty()) {
        setEmptyTable(m_camerasTable, "В app_config.yaml не настроено ни одной камеры.");
        selectCameraRow(-1);
        return;
    }

    m_camerasTable->clearContents();
    m_camerasTable->clearSpans();
    m_camerasTable->setRowCount(static_cast<int>(m_currentConfig.sources.size()));
    for (int row = 0; row < static_cast<int>(m_currentConfig.sources.size()); ++row) {
        const auto& source = m_currentConfig.sources.at(static_cast<std::size_t>(row));
        auto* idItem = setTableText(m_camerasTable, row, 0, QString::number(source.id));
        idItem->setData(Qt::UserRole, source.id);
        setTableText(m_camerasTable, row, 1, QString::fromStdString(source.name));
        setTableText(m_camerasTable, row, 2, sourceKindLabel(source));
        setTableText(m_camerasTable, row, 3, sourceAddress(source));
        m_camerasTable->setCellWidget(
            row,
            4,
            createStatusBadge(source.enabled ? "Включена" : "Отключена", source.enabled ? "online" : "danger", m_camerasTable));

        auto* actions = new QWidget{m_camerasTable};
        auto* actionsLayout = new QHBoxLayout{actions};
        actionsLayout->setContentsMargins(0, 0, 0, 0);
        auto* makePrimaryButton = createGhostButton("Основная", actions);
        makePrimaryButton->setEnabled(source.enabled);
        connect(makePrimaryButton, &QPushButton::clicked, this, [this, cameraId = source.id]() {
            emit primaryCameraRequested(cameraId);
        });
        actionsLayout->addWidget(makePrimaryButton);
        m_camerasTable->setCellWidget(row, 5, actions);
        m_camerasTable->setRowHeight(row, kTableRowHeight);
    }

    m_camerasTable->setCurrentCell(0, 0);
    selectCameraRow(0);
    applyTableFilters();
}

void MainWindow::updateDevicesPage() {
    const int totalSources = static_cast<int>(m_currentConfig.sources.size());
    const int enabledSources = static_cast<int>(std::count_if(
        m_currentConfig.sources.begin(),
        m_currentConfig.sources.end(),
        [](const auto& source) { return source.enabled; }));

    if (m_totalCamerasMetric != nullptr) {
        m_totalCamerasMetric->setText(QString::number(totalSources));
    }
    if (m_enabledCamerasMetric != nullptr) {
        m_enabledCamerasMetric->setText(QString::number(enabledSources));
    }
    if (m_profilesMetric != nullptr) {
        m_profilesMetric->setText(QString::number(m_profiles.size()));
    }
    if (m_eventsMetric != nullptr) {
        m_eventsMetric->setText(QString::number(m_recentEvents.size()));
    }

    if (m_devicesTable == nullptr) {
        return;
    }
    if (m_currentConfig.sources.empty()) {
        setEmptyTable(m_devicesTable, "Нет устройств: список формируется из app_config.yaml.");
        return;
    }

    m_devicesTable->clearContents();
    m_devicesTable->clearSpans();
    m_devicesTable->setRowCount(static_cast<int>(m_currentConfig.sources.size()));
    for (int row = 0; row < static_cast<int>(m_currentConfig.sources.size()); ++row) {
        const auto& source = m_currentConfig.sources.at(static_cast<std::size_t>(row));
        setTableText(m_devicesTable, row, 0, QString::fromStdString(source.name));
        setTableText(m_devicesTable, row, 1, "Камера");
        setTableText(m_devicesTable, row, 2, sourceAddress(source));
        setTableText(m_devicesTable, row, 3, "app_config.yaml");
        m_devicesTable->setCellWidget(
            row,
            4,
            createStatusBadge(source.enabled ? "Включена" : "Отключена", source.enabled ? "online" : "danger", m_devicesTable));
        setTableText(m_devicesTable, row, 5, sourceKindLabel(source));
        m_devicesTable->setRowHeight(row, kTableRowHeight);
    }
    applyTableFilters();
}

void MainWindow::updateEventsPage() {
    if (m_eventsTable == nullptr) {
        return;
    }
    if (m_recentEvents.empty()) {
        setEmptyTable(m_eventsTable, "Событий пока нет. Они появятся после распознавания лиц.");
        selectEventRow(-1);
        return;
    }

    m_eventsTable->clearContents();
    m_eventsTable->clearSpans();
    m_eventsTable->setRowCount(static_cast<int>(m_recentEvents.size()));
    for (int row = 0; row < static_cast<int>(m_recentEvents.size()); ++row) {
        const auto& event = m_recentEvents.at(static_cast<std::size_t>(row));
        auto* item = setTableText(m_eventsTable, row, 0, QString::fromStdString(event.occurredAt));
        item->setData(Qt::UserRole, row);
        setTableText(m_eventsTable, row, 1, eventTypeLabel(event));
        setTableText(m_eventsTable, row, 2, QString::fromStdString(event.cameraName));
        setTableText(m_eventsTable, row, 3, eventDescription(event));
        m_eventsTable->setCellWidget(
            row,
            4,
            createStatusBadge(event.recognized ? "Инфо" : "Средний", event.recognized ? "info" : "warning", m_eventsTable));
        m_eventsTable->setCellWidget(row, 5, createStatusBadge("Обработано", "online", m_eventsTable));
        m_eventsTable->setRowHeight(row, kTableRowHeight);
    }
    m_eventsTable->setCurrentCell(0, 0);
    selectEventRow(0);
    applyTableFilters();
}

void MainWindow::updateUsersPage() {
    if (m_usersCountBadge != nullptr) {
        m_usersCountBadge->setText(QString("Всего: %1").arg(m_profiles.size()));
    }
    if (m_usersTable == nullptr) {
        return;
    }
    if (m_profiles.empty()) {
        setEmptyTable(m_usersTable, "Зарегистрированных пользователей нет. Добавьте человека через камеру или фото.");
        selectUserRow(-1);
        return;
    }

    m_usersTable->clearContents();
    m_usersTable->clearSpans();
    m_usersTable->setRowCount(static_cast<int>(m_profiles.size()));
    for (int row = 0; row < static_cast<int>(m_profiles.size()); ++row) {
        const auto& profile = m_profiles.at(static_cast<std::size_t>(row));
        auto* nameItem = setTableText(m_usersTable, row, 0, QString::fromStdString(profile.fullName));
        nameItem->setData(Qt::UserRole, row);
        setTableText(m_usersTable, row, 1, QString::fromStdString(profile.department));
        setTableText(m_usersTable, row, 2, QString::fromStdString(profile.role));
        setTableText(m_usersTable, row, 3, QString::fromStdString(profile.accessLevel));
        setTableText(m_usersTable, row, 4, QString::fromStdString(profile.cardId));
        setTableText(m_usersTable, row, 5, QString::number(profile.referenceImagePaths.size()));

        auto* actions = new QWidget{m_usersTable};
        auto* actionsLayout = new QHBoxLayout{actions};
        actionsLayout->setContentsMargins(0, 0, 0, 0);
        auto* deleteButton = createActionButton("Удалить", actions, "dangerButton");
        connect(deleteButton, &QPushButton::clicked, this, [this, row]() {
            if (row < 0 || row >= static_cast<int>(m_profiles.size())) {
                return;
            }
            const auto& profile = m_profiles.at(static_cast<std::size_t>(row));
            emit deletePersonRequested(
                QString::fromStdString(profile.fullName),
                pathToQString(profile.profileDirectory));
        });
        actionsLayout->addWidget(deleteButton);
        m_usersTable->setCellWidget(row, 6, actions);
        m_usersTable->setRowHeight(row, kTableRowHeight);
    }
    m_usersTable->setCurrentCell(0, 0);
    selectUserRow(0);
    applyTableFilters();
}

void MainWindow::updateArchivePage() {
    if (m_archiveTable == nullptr) {
        return;
    }

    const auto images = collectSnapshotImages(m_currentConfig.storage.snapshotsDirectory);
    if (images.empty()) {
        setEmptyTable(m_archiveTable, "Архив снимков пуст.");
        return;
    }

    m_archiveTable->clearContents();
    m_archiveTable->clearSpans();
    const int rowCount = std::min(kArchivePageLimit, static_cast<int>(images.size()));
    m_archiveTable->setRowCount(rowCount);
    for (int row = 0; row < rowCount; ++row) {
        const auto& path = images.at(static_cast<std::size_t>(row));
        auto* thumbnail = new QLabel{m_archiveTable};
        thumbnail->setObjectName("archiveThumb");
        thumbnail->setAlignment(Qt::AlignCenter);
        const QPixmap pixmap{pathToQString(path)};
        if (!pixmap.isNull()) {
            thumbnail->setPixmap(pixmap.scaled(96, 54, Qt::KeepAspectRatio, Qt::FastTransformation));
        } else {
            thumbnail->setText("-");
        }

        m_archiveTable->setCellWidget(row, 0, thumbnail);
        setTableText(m_archiveTable, row, 1, path.filename().string().c_str());
        setTableText(m_archiveTable, row, 2, pathToQString(path));
        setTableText(m_archiveTable, row, 3, "snapshots_directory");
        m_archiveTable->setRowHeight(row, 68);
    }
    applyTableFilters();
}

void MainWindow::updateAlertsPage() {
    if (m_alertsTable == nullptr) {
        return;
    }

    std::vector<core::RecognitionEvent> alerts;
    std::copy_if(
        m_recentEvents.begin(),
        m_recentEvents.end(),
        std::back_inserter(alerts),
        [](const auto& event) { return !event.recognized; });

    if (alerts.empty()) {
        setEmptyTable(m_alertsTable, "Активных тревог нет.");
        return;
    }

    m_alertsTable->clearContents();
    m_alertsTable->clearSpans();
    m_alertsTable->setRowCount(static_cast<int>(alerts.size()));
    for (int row = 0; row < static_cast<int>(alerts.size()); ++row) {
        const auto& event = alerts.at(static_cast<std::size_t>(row));
        setTableText(m_alertsTable, row, 0, QString::fromStdString(event.occurredAt));
        setTableText(m_alertsTable, row, 1, QString::fromStdString(event.cameraName));
        setTableText(m_alertsTable, row, 2, eventDescription(event));
        m_alertsTable->setCellWidget(row, 3, createStatusBadge("Требует проверки", "warning", m_alertsTable));
        m_alertsTable->setRowHeight(row, kTableRowHeight);
    }
}

void MainWindow::updateReportsPage() {
    if (m_reportsTable == nullptr) {
        return;
    }

    const int enabledSources = static_cast<int>(std::count_if(
        m_currentConfig.sources.begin(),
        m_currentConfig.sources.end(),
        [](const auto& source) { return source.enabled; }));
    const int recognizedEvents = static_cast<int>(std::count_if(
        m_recentEvents.begin(),
        m_recentEvents.end(),
        [](const auto& event) { return event.recognized; }));
    const int unknownEvents = static_cast<int>(m_recentEvents.size()) - recognizedEvents;

    const std::vector<std::tuple<QString, QString, QString>> rows{
        {"Камеры в конфигурации", QString::number(m_currentConfig.sources.size()), "app_config.yaml"},
        {"Включенные камеры", QString::number(enabledSources), "app_config.yaml"},
        {"Пользователи", QString::number(m_profiles.size()), "data/watchlist"},
        {"События распознавания", QString::number(m_recentEvents.size()), "PostgreSQL / runtime"},
        {"Распознано", QString::number(recognizedEvents), "recognition_events"},
        {"Неизвестные лица", QString::number(unknownEvents), "recognition_events"}
    };

    m_reportsTable->clearContents();
    m_reportsTable->clearSpans();
    m_reportsTable->setRowCount(static_cast<int>(rows.size()));
    for (int row = 0; row < static_cast<int>(rows.size()); ++row) {
        const auto& [name, value, source] = rows.at(static_cast<std::size_t>(row));
        setTableText(m_reportsTable, row, 0, name);
        setTableText(m_reportsTable, row, 1, value);
        setTableText(m_reportsTable, row, 2, source);
        m_reportsTable->setRowHeight(row, kTableRowHeight);
    }
}

void MainWindow::selectCameraRow(int row) {
    if (row < 0 || row >= static_cast<int>(m_currentConfig.sources.size())) {
        if (m_cameraDetailTitle != nullptr) {
            m_cameraDetailTitle->setText("Камера не выбрана");
        }
        if (m_cameraDetailInfo != nullptr) {
            m_cameraDetailInfo->setText("Камеры подхватываются только из app_config.yaml.");
        }
        if (m_cameraPreviewLabel != nullptr) {
            m_cameraPreviewLabel->setPixmap({});
            m_cameraPreviewLabel->setText("Нет кадра");
        }
        return;
    }

    const auto& source = m_currentConfig.sources.at(static_cast<std::size_t>(row));
    if (m_cameraDetailTitle != nullptr) {
        m_cameraDetailTitle->setText(QString::fromStdString(source.name));
    }
    if (m_cameraDetailInfo != nullptr) {
        m_cameraDetailInfo->setText(QString(
            "ID: %1\nТип: %2\nПодключение: %3\nСтатус в конфиге: %4\nОсновная: %5")
            .arg(source.id)
            .arg(sourceKindLabel(source))
            .arg(sourceConnectionText(source))
            .arg(source.enabled ? "включена" : "отключена")
            .arg(source.id == m_currentConfig.ui.primaryCameraId ? "да" : "нет"));
    }
    if (m_dashboard != nullptr && m_cameraPreviewLabel != nullptr) {
        const QImage frame = m_dashboard->currentFrameForCamera(source.id);
        if (!frame.isNull()) {
            m_cameraPreviewLabel->setPixmap(QPixmap::fromImage(frame).scaled(
                m_cameraPreviewLabel->size(),
                Qt::KeepAspectRatio,
                Qt::SmoothTransformation));
            m_cameraPreviewLabel->setText({});
        } else {
            m_cameraPreviewLabel->setPixmap({});
            m_cameraPreviewLabel->setText("Кадр ещё не получен");
        }
    }
}

void MainWindow::selectUserRow(int row) {
    if (row < 0 || row >= static_cast<int>(m_profiles.size())) {
        if (m_userNameLabel != nullptr) {
            m_userNameLabel->setText("Пользователь не выбран");
        }
        if (m_userMetaLabel != nullptr) {
            m_userMetaLabel->setText("Выберите профиль в таблице.");
        }
        if (m_userAvatarLabel != nullptr) {
            m_userAvatarLabel->setPixmap({});
            m_userAvatarLabel->setText("-");
        }
        return;
    }

    const auto& profile = m_profiles.at(static_cast<std::size_t>(row));
    if (m_userNameLabel != nullptr) {
        m_userNameLabel->setText(QString::fromStdString(profile.fullName));
    }
    if (m_userMetaLabel != nullptr) {
        m_userMetaLabel->setText(QString(
            "Отдел: %1\nРоль: %2\nДоступ: %3\nCard ID: %4\nФото: %5\nКаталог: %6")
            .arg(QString::fromStdString(profile.department))
            .arg(QString::fromStdString(profile.role))
            .arg(QString::fromStdString(profile.accessLevel))
            .arg(QString::fromStdString(profile.cardId))
            .arg(profile.referenceImagePaths.size())
            .arg(pathToQString(profile.profileDirectory)));
    }
    setPreviewImage(m_userAvatarLabel, firstAvailableImage(profile), "Нет фотографии");
}

void MainWindow::selectEventRow(int row) {
    if (row < 0 || row >= static_cast<int>(m_recentEvents.size())) {
        if (m_eventDetailTitle != nullptr) {
            m_eventDetailTitle->setText("Нет данных");
        }
        if (m_eventDetailText != nullptr) {
            m_eventDetailText->setText("Журнал будет заполнен реальными событиями распознавания.");
        }
        if (m_eventPreviewLabel != nullptr) {
            m_eventPreviewLabel->setPixmap({});
            m_eventPreviewLabel->setText("Событие не выбрано");
        }
        return;
    }

    const auto& event = m_recentEvents.at(static_cast<std::size_t>(row));
    if (m_eventDetailTitle != nullptr) {
        m_eventDetailTitle->setText(eventTypeLabel(event));
    }
    if (m_eventDetailText != nullptr) {
        m_eventDetailText->setText(QString(
            "Время: %1\nКамера: %2\nПрофиль: %3\nСходство: %4%\n\n%5")
            .arg(QString::fromStdString(event.occurredAt))
            .arg(QString::fromStdString(event.cameraName))
            .arg(QString::fromStdString(event.personName.empty() ? "Unknown" : event.personName))
            .arg(QString::number(event.similarity * 100.0, 'f', 1))
            .arg(eventDescription(event)));
    }
    const auto previewPath = !event.portraitPath.empty() ? event.portraitPath : event.snapshotPath;
    setPreviewImage(m_eventPreviewLabel, std::filesystem::path{previewPath}, "Нет снимка");
}

void MainWindow::applyTableFilters() {
    const auto rowContains = [](const QTableWidget* table, int row, const QString& needle) {
        if (needle.isEmpty()) {
            return true;
        }

        for (int column = 0; column < table->columnCount(); ++column) {
            const auto* item = table->item(row, column);
            if (item != nullptr && item->text().toLower().contains(needle)) {
                return true;
            }
        }
        return false;
    };

    const auto firstVisibleRow = [](const QTableWidget* table) {
        if (table == nullptr) {
            return -1;
        }

        for (int row = 0; row < table->rowCount(); ++row) {
            if (!table->isRowHidden(row)) {
                return row;
            }
        }
        return -1;
    };

    if (m_camerasTable != nullptr && !m_currentConfig.sources.empty()) {
        const auto search = m_cameraSearchEdit != nullptr
            ? m_cameraSearchEdit->text().trimmed().toLower()
            : QString{};
        const int state = m_cameraStateFilter != nullptr ? m_cameraStateFilter->currentIndex() : 0;

        for (int row = 0; row < m_camerasTable->rowCount(); ++row) {
            if (row >= static_cast<int>(m_currentConfig.sources.size())) {
                m_camerasTable->setRowHidden(row, false);
                continue;
            }

            const auto& source = m_currentConfig.sources.at(static_cast<std::size_t>(row));
            const QString sourceText = QString("%1 %2 %3 %4")
                .arg(QString::fromStdString(source.name))
                .arg(sourceKindLabel(source))
                .arg(sourceAddress(source))
                .arg(sourceConnectionText(source))
                .toLower();
            const bool matchesSearch = search.isEmpty() || sourceText.contains(search);
            const bool matchesState =
                state == 0 || (state == 1 && source.enabled) || (state == 2 && !source.enabled);
            m_camerasTable->setRowHidden(row, !(matchesSearch && matchesState));
        }

        if (m_camerasTable->currentRow() < 0 || m_camerasTable->isRowHidden(m_camerasTable->currentRow())) {
            const int row = firstVisibleRow(m_camerasTable);
            if (row >= 0) {
                m_camerasTable->setCurrentCell(row, 0);
                selectCameraRow(row);
            } else {
                selectCameraRow(-1);
            }
        }
    }

    if (m_devicesTable != nullptr && !m_currentConfig.sources.empty()) {
        const auto search = m_deviceSearchEdit != nullptr
            ? m_deviceSearchEdit->text().trimmed().toLower()
            : QString{};
        const int state = m_deviceStateFilter != nullptr ? m_deviceStateFilter->currentIndex() : 0;

        for (int row = 0; row < m_devicesTable->rowCount(); ++row) {
            if (row >= static_cast<int>(m_currentConfig.sources.size())) {
                m_devicesTable->setRowHidden(row, false);
                continue;
            }

            const auto& source = m_currentConfig.sources.at(static_cast<std::size_t>(row));
            const bool matchesSearch = rowContains(m_devicesTable, row, search)
                || sourceConnectionText(source).toLower().contains(search);
            const bool matchesState =
                state == 0 || (state == 1 && source.enabled) || (state == 2 && !source.enabled);
            m_devicesTable->setRowHidden(row, !(matchesSearch && matchesState));
        }
    }

    if (m_usersTable != nullptr && !m_profiles.empty()) {
        const auto search = m_userSearchEdit != nullptr
            ? m_userSearchEdit->text().trimmed().toLower()
            : QString{};
        const QString role = m_userRoleFilter != nullptr && m_userRoleFilter->currentIndex() > 0
            ? m_userRoleFilter->currentText().trimmed().toLower()
            : QString{};
        int visibleRows = 0;

        for (int row = 0; row < m_usersTable->rowCount(); ++row) {
            if (row >= static_cast<int>(m_profiles.size())) {
                m_usersTable->setRowHidden(row, false);
                continue;
            }

            const auto& profile = m_profiles.at(static_cast<std::size_t>(row));
            const QString profileText = QString("%1 %2 %3 %4 %5")
                .arg(QString::fromStdString(profile.fullName))
                .arg(QString::fromStdString(profile.department))
                .arg(QString::fromStdString(profile.role))
                .arg(QString::fromStdString(profile.accessLevel))
                .arg(QString::fromStdString(profile.cardId))
                .toLower();
            const bool matchesSearch = search.isEmpty() || profileText.contains(search);
            const bool matchesRole = role.isEmpty()
                || QString::fromStdString(profile.role).toLower() == role;
            const bool visible = matchesSearch && matchesRole;
            m_usersTable->setRowHidden(row, !visible);
            if (visible) {
                ++visibleRows;
            }
        }

        if (m_usersCountBadge != nullptr) {
            m_usersCountBadge->setText(QString("Всего: %1 / %2").arg(visibleRows).arg(m_profiles.size()));
        }

        if (m_usersTable->currentRow() < 0 || m_usersTable->isRowHidden(m_usersTable->currentRow())) {
            const int row = firstVisibleRow(m_usersTable);
            if (row >= 0) {
                m_usersTable->setCurrentCell(row, 0);
                selectUserRow(row);
            } else {
                selectUserRow(-1);
            }
        }
    }

    if (m_eventsTable != nullptr && !m_recentEvents.empty()) {
        const auto search = m_eventSearchEdit != nullptr
            ? m_eventSearchEdit->text().trimmed().toLower()
            : QString{};
        const int type = m_eventTypeFilter != nullptr ? m_eventTypeFilter->currentIndex() : 0;

        for (int row = 0; row < m_eventsTable->rowCount(); ++row) {
            if (row >= static_cast<int>(m_recentEvents.size())) {
                m_eventsTable->setRowHidden(row, false);
                continue;
            }

            const auto& event = m_recentEvents.at(static_cast<std::size_t>(row));
            const QString eventText = QString("%1 %2 %3 %4 %5")
                .arg(QString::fromStdString(event.occurredAt))
                .arg(eventTypeLabel(event))
                .arg(QString::fromStdString(event.cameraName))
                .arg(QString::fromStdString(event.personName))
                .arg(eventDescription(event))
                .toLower();
            const bool matchesSearch = search.isEmpty() || eventText.contains(search);
            const bool matchesType =
                type == 0 || (type == 1 && event.recognized) || (type == 2 && !event.recognized);
            m_eventsTable->setRowHidden(row, !(matchesSearch && matchesType));
        }

        if (m_eventsTable->currentRow() < 0 || m_eventsTable->isRowHidden(m_eventsTable->currentRow())) {
            const int row = firstVisibleRow(m_eventsTable);
            if (row >= 0) {
                m_eventsTable->setCurrentCell(row, 0);
                selectEventRow(row);
            } else {
                selectEventRow(-1);
            }
        }
    }

    if (m_archiveTable != nullptr && m_archiveTable->rowCount() > 0) {
        const auto search = m_archiveSearchEdit != nullptr
            ? m_archiveSearchEdit->text().trimmed().toLower()
            : QString{};
        for (int row = 0; row < m_archiveTable->rowCount(); ++row) {
            m_archiveTable->setRowHidden(row, !rowContains(m_archiveTable, row, search));
        }
    }
}

void MainWindow::loadRawConfigEditor() {
    if (m_rawConfigEditor == nullptr) {
        return;
    }

    QFile file{pathToQString(app::Paths::configPath())};
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        m_rawConfigEditor->setPlainText("# app_config.yaml could not be opened for reading.");
        return;
    }

    m_rawConfigEditor->setPlainText(QString::fromUtf8(file.readAll()));
}

void MainWindow::populateSettingsEditors() {
    if (m_appNameEdit == nullptr) {
        return;
    }

    m_appNameEdit->setText(QString::fromStdString(m_currentConfig.applicationName));
    m_primaryCameraEdit->setText(QString::number(m_currentConfig.ui.primaryCameraId));
    m_refreshIntervalEdit->setText(QString::number(m_currentConfig.ui.refreshIntervalMs));
    m_dbHostEdit->setText(QString::fromStdString(m_currentConfig.database.host));
    m_dbPortEdit->setText(QString::number(m_currentConfig.database.port));
    m_dbNameEdit->setText(QString::fromStdString(m_currentConfig.database.name));
    m_dbUserEdit->setText(QString::fromStdString(m_currentConfig.database.user));
    m_dbPasswordEdit->setText(QString::fromStdString(m_currentConfig.database.password));
    m_dbSslModeEdit->setText(QString::fromStdString(m_currentConfig.database.sslmode));
    m_dbSyncCheck->setChecked(m_currentConfig.database.syncWatchlistOnStartup);
    m_processEveryEdit->setText(QString::number(m_currentConfig.detection.processEveryNthFrame));
    m_thresholdEdit->setText(QString::number(m_currentConfig.detection.recognitionThreshold, 'f', 3));
    m_stableSecondsEdit->setText(QString::number(m_currentConfig.detection.stableFaceSeconds, 'f', 2));
    m_cooldownEdit->setText(QString::number(m_currentConfig.detection.eventCooldownSeconds));
    m_minFaceSizeEdit->setText(QString::number(m_currentConfig.detection.minFaceSize));
    m_cascadePathEdit->setText(pathToQString(m_currentConfig.detection.cascadePath));
    m_saveUnknownFacesCheck->setChecked(m_currentConfig.detection.saveUnknownFaces);
    m_watchlistDirectoryEdit->setText(pathToQString(m_currentConfig.storage.watchlistDirectory));
    m_snapshotsDirectoryEdit->setText(pathToQString(m_currentConfig.storage.snapshotsDirectory));
    loadRawConfigEditor();
}

core::AppConfig MainWindow::collectSettingsConfig() const {
    auto config = m_currentConfig;
    config.applicationName = m_appNameEdit->text().trimmed().toStdString();
    if (config.applicationName.empty()) {
        config.applicationName = "SecureVision Diploma";
    }

    config.ui.primaryCameraId = safeIntFromLine(m_primaryCameraEdit, config.ui.primaryCameraId, 1, 9999);
    config.ui.refreshIntervalMs = safeIntFromLine(m_refreshIntervalEdit, config.ui.refreshIntervalMs, 10, 1000);
    config.database.host = m_dbHostEdit->text().trimmed().toStdString();
    config.database.port = safeIntFromLine(m_dbPortEdit, config.database.port, 1, 65535);
    config.database.name = m_dbNameEdit->text().trimmed().toStdString();
    config.database.user = m_dbUserEdit->text().trimmed().toStdString();
    config.database.password = m_dbPasswordEdit->text().toStdString();
    config.database.sslmode = m_dbSslModeEdit->text().trimmed().toStdString();
    config.database.syncWatchlistOnStartup = m_dbSyncCheck->isChecked();
    config.detection.processEveryNthFrame = safeIntFromLine(m_processEveryEdit, config.detection.processEveryNthFrame, 1, 30);
    config.detection.recognitionThreshold = safeDoubleFromLine(m_thresholdEdit, config.detection.recognitionThreshold, 0.1, 0.99);
    config.detection.stableFaceSeconds = safeDoubleFromLine(m_stableSecondsEdit, config.detection.stableFaceSeconds, 0.1, 10.0);
    config.detection.eventCooldownSeconds = safeIntFromLine(m_cooldownEdit, config.detection.eventCooldownSeconds, 0, 3600);
    config.detection.minFaceSize = safeIntFromLine(m_minFaceSizeEdit, config.detection.minFaceSize, 24, 1000);
    config.detection.cascadePath = pathFromQString(m_cascadePathEdit->text().trimmed());
    config.detection.saveUnknownFaces = m_saveUnknownFacesCheck->isChecked();
    config.storage.watchlistDirectory = pathFromQString(m_watchlistDirectoryEdit->text().trimmed());
    config.storage.snapshotsDirectory = pathFromQString(m_snapshotsDirectoryEdit->text().trimmed());
    return config;
}

} // namespace diploma::ui
