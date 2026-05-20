#include "Application.h"

#include "Paths.h"
#include "../infrastructure/ConfigLoader.h"
#include "../infrastructure/ProfileCatalogLoader.h"
#include "../infrastructure/WatchlistLoader.h"
#include "../services/FaceEnrollmentService.h"
#include "../services/SnapshotService.h"
#include "../services/SurveillanceService.h"
#include "../storage/PgRepository.h"
#include "../ui/DashboardPage.h"
#include "../ui/LoadingDialog.h"
#include "../ui/MainWindow.h"

#include <QApplication>
#include <QByteArray>
#include <QCoreApplication>
#include <QMessageBox>
#include <QStatusBar>
#include <QStringList>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <opencv2/imgcodecs.hpp>
#include <sstream>
#include <system_error>
#include <utility>

namespace diploma::app {
namespace {

using json = nlohmann::json;

bool pathExists(const std::filesystem::path& path) {
    if (path.empty()) {
        return false;
    }

    std::error_code errorCode;
    return std::filesystem::exists(path, errorCode) && !errorCode;
}

bool isPathInsideDirectory(
    const std::filesystem::path& child,
    const std::filesystem::path& parent) {
    std::error_code errorCode;
    const auto absoluteChild = std::filesystem::weakly_canonical(child, errorCode);
    if (errorCode) {
        return false;
    }

    errorCode.clear();
    const auto absoluteParent = std::filesystem::weakly_canonical(parent, errorCode);
    if (errorCode) {
        return false;
    }

    if (absoluteChild == absoluteParent) {
        return false;
    }

    errorCode.clear();
    const auto relativePath = std::filesystem::relative(absoluteChild, absoluteParent, errorCode);
    if (errorCode || relativePath.empty()) {
        return false;
    }

    const auto relativeString = relativePath.generic_string();
    return relativeString != "."
        && !relativeString.starts_with("..")
        && relativePath.is_relative();
}

bool hasSourceId(const core::AppConfig& config, int sourceId) {
    return std::any_of(
        config.sources.begin(),
        config.sources.end(),
        [sourceId](const auto& source) { return source.id == sourceId; });
}

std::filesystem::path pathFromQString(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path{value.toStdWString()};
#else
    return std::filesystem::path{value.toStdString()};
#endif
}

std::string stringFromQString(const QString& value) {
    return value.trimmed().toStdString();
}

std::string makeProfileDirectorySlug(const std::string& fullName) {
    std::string slug;
    slug.reserve(fullName.size());

    bool lastUnderscore = false;
    for (const auto character : fullName) {
        const auto unsignedCharacter = static_cast<unsigned char>(character);
        if (std::isalnum(unsignedCharacter)) {
            slug.push_back(static_cast<char>(std::tolower(unsignedCharacter)));
            lastUnderscore = false;
            continue;
        }

        if (!lastUnderscore) {
            slug.push_back('_');
            lastUnderscore = true;
        }
    }

    while (!slug.empty() && slug.front() == '_') {
        slug.erase(slug.begin());
    }

    while (!slug.empty() && slug.back() == '_') {
        slug.pop_back();
    }

    if (slug.empty()) {
        slug = "person";
    }

    return slug;
}

std::filesystem::path makeUniqueProfileDirectory(
    const std::filesystem::path& watchlistDirectory,
    const std::string& fullName) {
    const auto baseSlug = makeProfileDirectorySlug(fullName);
    auto candidate = watchlistDirectory / baseSlug;
    int suffix = 2;

    std::error_code errorCode;
    while (std::filesystem::exists(candidate, errorCode)) {
        errorCode.clear();
        candidate = watchlistDirectory / (baseSlug + "_" + std::to_string(suffix));
        ++suffix;
    }

    return candidate;
}

std::expected<void, std::string> writeProfileMetadata(
    const std::filesystem::path& profileDirectory,
    const std::string& fullName,
    const std::string& department,
    const std::string& role,
    const std::string& accessLevel,
    const std::string& cardId) {
    std::ofstream stream{profileDirectory / "profile.json"};
    if (!stream.is_open()) {
        return std::unexpected("Failed to create profile metadata file.");
    }

    const json document = {
        {"full_name", fullName},
        {"department", department.empty() ? "Security" : department},
        {"role", role.empty() ? "Employee" : role},
        {"access_level", accessLevel.empty() ? "Standard" : accessLevel},
        {"card_id", cardId.empty() ? "N/A" : cardId}
    };

    try {
        stream << document.dump(2);
    } catch (const std::exception& exception) {
        return std::unexpected(
            "Failed to write profile metadata: " + std::string{exception.what()});
    }

    return {};
}

int countProfilesOnDisk(const std::filesystem::path& watchlistDirectory) {
    std::error_code errorCode;
    if (!std::filesystem::exists(watchlistDirectory, errorCode) || errorCode) {
        return 0;
    }

    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator{watchlistDirectory, errorCode}) {
        if (errorCode) {
            break;
        }

        if (entry.is_directory()) {
            ++count;
        }
    }

    return count;
}

} // namespace

Application::Application() = default;

Application::~Application() = default;

void Application::setStartupProgressCallback(StartupProgressCallback callback) {
    m_startupProgressCallback = std::move(callback);
}

void Application::reportStartupProgress(int percent, const std::string& message) {
    if (m_startupProgressCallback) {
        m_startupProgressCallback(percent, message);
    }
}

std::expected<void, std::string> Application::initialize() {
    m_startupIssues.clear();
    m_repository.reset();
    m_snapshotService.reset();
    m_surveillanceService.reset();
    m_mainWindow.reset();
    m_watchlistProfiles.clear();

    reportStartupProgress(4, "Загрузка конфигурации...");
    try {
        const auto configResult = infrastructure::ConfigLoader::load(Paths::configPath());
        if (configResult.has_value()) {
            m_config = configResult.value();
        } else {
            addStartupIssue("Config warning: " + configResult.error() + ". Using fallback defaults.");
            m_config = makeFallbackConfig();
        }
    } catch (const std::exception& exception) {
        addStartupIssue(
            "Config warning: startup configuration threw an exception: "
            + std::string{exception.what()}
            + ". Using fallback defaults.");
        m_config = makeFallbackConfig();
    } catch (...) {
        addStartupIssue("Config warning: unknown configuration error. Using fallback defaults.");
        m_config = makeFallbackConfig();
    }

    sanitizeConfig();

    reportStartupProgress(16, "Подготовка каталогов данных...");
    std::error_code errorCode;
    std::filesystem::create_directories(m_config.storage.watchlistDirectory, errorCode);
    if (errorCode) {
        addStartupIssue(
            "Storage warning: failed to prepare watchlist directory "
            + m_config.storage.watchlistDirectory.string()
            + " ("
            + errorCode.message()
            + ").");
    }

    errorCode.clear();
    std::filesystem::create_directories(m_config.storage.snapshotsDirectory, errorCode);
    if (errorCode) {
        addStartupIssue(
            "Storage warning: failed to prepare snapshot directory "
            + m_config.storage.snapshotsDirectory.string()
            + " ("
            + errorCode.message()
            + ").");
    }

    std::vector<core::FaceProfile> watchlistProfiles;
    reportStartupProgress(28, "Загрузка базы эталонных лиц...");
    try {
        const auto watchlistResult = infrastructure::WatchlistLoader::load(m_config);
        if (watchlistResult.has_value()) {
            watchlistProfiles = watchlistResult.value();
            m_watchlistProfiles = watchlistProfiles;
        } else {
            addStartupIssue("Watchlist warning: " + watchlistResult.error());
        }
    } catch (const std::exception& exception) {
        addStartupIssue(
            "Watchlist warning: loader threw an exception: " + std::string{exception.what()});
    } catch (...) {
        addStartupIssue("Watchlist warning: loader threw an unknown exception.");
    }

    reportStartupProgress(42, "Подключение к PostgreSQL...");
    try {
        auto repository = std::make_shared<storage::PgRepository>(m_config.database);
        const auto initResult = repository->initialize();
        if (initResult.has_value()) {
            m_repository = std::move(repository);
        } else {
            const auto errorText = initResult.error();
            if (errorText.find("\"vector\"") != std::string::npos
                || errorText.find("pgvector") != std::string::npos) {
                addStartupIssue(
                    "Database notice: pgvector is not installed in PostgreSQL. "
                    "Local watchlist recognition fallback is active.");
            } else {
                addStartupIssue("Database warning: " + errorText);
            }
        }
    } catch (const std::exception& exception) {
        addStartupIssue(
            "Database warning: repository initialization threw an exception: "
            + std::string{exception.what()});
    } catch (...) {
        addStartupIssue("Database warning: repository initialization threw an unknown exception.");
    }

    if (m_repository && m_config.database.syncWatchlistOnStartup) {
        reportStartupProgress(54, "Синхронизация профилей и эмбеддингов...");
        try {
            const auto syncResult = m_repository->syncProfiles(watchlistProfiles);
            if (!syncResult.has_value()) {
                addStartupIssue("Database warning: watchlist sync failed: " + syncResult.error());
            }
        } catch (const std::exception& exception) {
            addStartupIssue(
                "Database warning: watchlist sync threw an exception: "
                + std::string{exception.what()});
        } catch (...) {
            addStartupIssue("Database warning: watchlist sync threw an unknown exception.");
        }
    }

    std::vector<core::RecognitionEvent> recentEvents;
    int registeredProfiles = countProfilesOnDisk(m_config.storage.watchlistDirectory);
    auto profileCatalog = loadProfileCatalog();

    reportStartupProgress(66, "Загрузка последних событий...");
    if (m_repository) {
        try {
            const auto recentEventsResult = m_repository->recentEvents(20);
            if (recentEventsResult.has_value()) {
                recentEvents = recentEventsResult.value();
            } else {
                addStartupIssue(
                    "Database warning: recent events could not be loaded: "
                    + recentEventsResult.error());
            }
        } catch (const std::exception& exception) {
            addStartupIssue(
                "Database warning: loading recent events threw an exception: "
                + std::string{exception.what()});
        } catch (...) {
            addStartupIssue("Database warning: loading recent events threw an unknown exception.");
        }

        try {
            const auto profileCountResult = m_repository->profileCount();
            if (profileCountResult.has_value()) {
                registeredProfiles = profileCountResult.value();
            } else {
                addStartupIssue(
                    "Database warning: profile count is unavailable: "
                    + profileCountResult.error());
            }
        } catch (const std::exception& exception) {
            addStartupIssue(
                "Database warning: loading profile count threw an exception: "
                + std::string{exception.what()});
        } catch (...) {
            addStartupIssue("Database warning: loading profile count threw an unknown exception.");
        }
    }

    if (!m_repository) {
        registeredProfiles = static_cast<int>(profileCatalog.size());
    }

    if (registeredProfiles <= 0) {
        addStartupIssue(
            "Recognition notice: no reference faces are registered. Use Register Person to add watchlist profiles.");
    }

    reportStartupProgress(76, "Подготовка хранилища снимков...");
    try {
        m_snapshotService =
            std::make_shared<services::SnapshotService>(m_config.storage.snapshotsDirectory);
    } catch (const std::exception& exception) {
        addStartupIssue(
            "Snapshot warning: snapshot service is disabled: " + std::string{exception.what()});
    } catch (...) {
        addStartupIssue("Snapshot warning: snapshot service is disabled by an unknown error.");
    }

    reportStartupProgress(84, "Подготовка видеопотоков камер...");
    try {
        m_surveillanceService = std::make_unique<services::SurveillanceService>(
            m_config,
            m_repository,
            m_snapshotService,
            m_watchlistProfiles);
    } catch (const std::exception& exception) {
        addStartupIssue(
            "Video warning: surveillance service is disabled: " + std::string{exception.what()});
    } catch (...) {
        addStartupIssue("Video warning: surveillance service is disabled by an unknown error.");
    }

    reportStartupProgress(92, "Создание интерфейса оператора...");
    try {
        m_mainWindow = std::make_unique<ui::MainWindow>(
            m_config,
            registeredProfiles,
            profileCatalog,
            recentEvents,
            m_startupIssues);
    } catch (const std::exception& exception) {
        return std::unexpected(
            "Failed to create main window: " + std::string{exception.what()});
    } catch (...) {
        return std::unexpected("Failed to create main window: unknown error");
    }

    attachSurveillanceSignals();
    reportStartupProgress(100, "Система готова.");

    if (m_mainWindow) {
        QObject::connect(
            m_mainWindow.get(),
            &ui::MainWindow::cameraCatalogRequested,
            m_mainWindow.get(),
            [this]() { handleCameraCatalogRequest(); });

        QObject::connect(
            m_mainWindow.get(),
            &ui::MainWindow::primaryCameraRequested,
            m_mainWindow.get(),
            [this](int cameraId) { handlePrimaryCameraRequest(cameraId); });

        QObject::connect(
            m_mainWindow.get(),
            &ui::MainWindow::registerPersonRequested,
            m_mainWindow.get(),
            [this](const QString& fullName,
                   const QString& department,
                   const QString& role,
                   const QString& accessLevel,
                   const QString& cardId,
                   const QStringList& imagePaths) {
                handleRegisterPerson(
                    fullName,
                    department,
                    role,
                    accessLevel,
                    cardId,
                    imagePaths);
            });

        QObject::connect(
            m_mainWindow.get(),
            &ui::MainWindow::eventLogRequested,
            m_mainWindow.get(),
            [this]() { handleEventLogRequest(); });

        QObject::connect(
            m_mainWindow.get(),
            &ui::MainWindow::peopleDirectoryRequested,
            m_mainWindow.get(),
            [this]() { handlePeopleDirectoryRequest(); });

        QObject::connect(
            m_mainWindow.get(),
            &ui::MainWindow::deletePersonRequested,
            m_mainWindow.get(),
            [this](const QString& fullName, const QString& profileDirectory) {
                handleDeletePersonRequest(fullName, profileDirectory);
            });

        QObject::connect(
            m_mainWindow.get(),
            &ui::MainWindow::reloadConfigRequested,
            m_mainWindow.get(),
            [this]() { handleReloadConfig(); });

        QObject::connect(
            m_mainWindow.get(),
            &ui::MainWindow::settingsSaveRequested,
            m_mainWindow.get(),
            [this](const core::AppConfig& updatedConfig) {
                handleSettingsSaveRequest(updatedConfig);
            });

        QObject::connect(
            m_mainWindow.get(),
            &ui::MainWindow::rawConfigSaveRequested,
            m_mainWindow.get(),
            [this](const QString& yamlText) {
                handleRawConfigSaveRequest(yamlText);
            });

        QObject::connect(
            m_mainWindow.get(),
            &ui::MainWindow::startMonitoringRequested,
            m_mainWindow.get(),
            [this]() {
                ui::LoadingDialog loadingDialog{
                    "Запуск мониторинга",
                    "Подготовка потоков камер",
                    m_mainWindow.get()};
                loadingDialog.show();
                loadingDialog.setProgress(20, "Проверка видеосервиса...");

                if (!ensureSurveillanceService()) {
                    loadingDialog.close();
                    QMessageBox::warning(
                        m_mainWindow.get(),
                        "Monitoring",
                        "Video monitoring service is unavailable.");
                    return;
                }

                loadingDialog.setProgress(72, "Запуск потоков камер...");
                m_surveillanceService->start();
                loadingDialog.setProgress(100, "Мониторинг запущен.");
                loadingDialog.close();
                m_mainWindow->statusBar()->showMessage("Monitoring started.", 3000);
            });

        QObject::connect(
            m_mainWindow.get(),
            &ui::MainWindow::stopMonitoringRequested,
            m_mainWindow.get(),
            [this]() {
                if (!m_surveillanceService) {
                    QMessageBox::information(
                        m_mainWindow.get(),
                        "Monitoring",
                        "Monitoring is already stopped.");
                    return;
                }

                m_surveillanceService->stop();
                for (const auto& source : m_config.sources) {
                    if (source.enabled) {
                        m_mainWindow->dashboard()->updateStatus(
                            source.id,
                            false,
                            "STOPPED");
                    }
                }

                m_mainWindow->statusBar()->showMessage("Monitoring stopped.", 3000);
            });
    }

    return {};
}

void Application::start() {
    if (m_mainWindow) {
        m_mainWindow->show();
    }
    if (m_surveillanceService) {
        m_surveillanceService->start();
    }
}

void Application::shutdown() {
    if (m_surveillanceService) {
        m_surveillanceService->stop();
    }
}

void Application::attachSurveillanceSignals() {
    if (!m_surveillanceService || !m_mainWindow) {
        return;
    }

    QObject::connect(
        m_surveillanceService.get(),
        &services::SurveillanceService::frameReady,
        m_mainWindow->dashboard(),
        &ui::DashboardPage::updateFrame,
        Qt::UniqueConnection);

    QObject::connect(
        m_surveillanceService.get(),
        &services::SurveillanceService::cleanFrameReady,
        m_mainWindow->dashboard(),
        &ui::DashboardPage::updateCleanFrame,
        Qt::UniqueConnection);

    QObject::connect(
        m_surveillanceService.get(),
        &services::SurveillanceService::statusChanged,
        m_mainWindow->dashboard(),
        &ui::DashboardPage::updateStatus,
        Qt::UniqueConnection);

    QObject::connect(
        m_surveillanceService.get(),
        &services::SurveillanceService::eventRaised,
        m_mainWindow->dashboard(),
        &ui::DashboardPage::appendEvent,
        Qt::UniqueConnection);

    QObject::connect(
        m_surveillanceService.get(),
        &services::SurveillanceService::eventRaised,
        m_mainWindow.get(),
        &ui::MainWindow::appendRecognitionEvent,
        Qt::UniqueConnection);

    QObject::connect(
        QCoreApplication::instance(),
        &QCoreApplication::aboutToQuit,
        m_surveillanceService.get(),
        &services::SurveillanceService::stop,
        Qt::UniqueConnection);
}

bool Application::ensureSurveillanceService() {
    if (m_surveillanceService) {
        attachSurveillanceSignals();
        return true;
    }

    try {
        m_surveillanceService = std::make_unique<services::SurveillanceService>(
            m_config,
            m_repository,
            m_snapshotService,
            m_watchlistProfiles);
        attachSurveillanceSignals();
        return true;
    } catch (const std::exception& exception) {
        if (m_mainWindow) {
            m_mainWindow->statusBar()->showMessage(
                QString::fromStdString(
                    "Monitoring service error: " + std::string{exception.what()}),
                5000);
        }
    } catch (...) {
        if (m_mainWindow) {
            m_mainWindow->statusBar()->showMessage(
                "Monitoring service error: unknown initialization failure",
                5000);
        }
    }

    return false;
}

void Application::refreshOperationalData() {
    if (!m_mainWindow) {
        return;
    }

    std::vector<core::RecognitionEvent> recentEvents;
    int registeredProfiles = countProfilesOnDisk(m_config.storage.watchlistDirectory);
    auto profileCatalog = loadProfileCatalog();

    if (m_repository) {
        try {
            const auto recentEventsResult = m_repository->recentEvents(50);
            if (recentEventsResult.has_value()) {
                recentEvents = recentEventsResult.value();
            } else {
                m_mainWindow->statusBar()->showMessage(
                    QString::fromStdString(
                        "Event log warning: " + recentEventsResult.error()),
                    5000);
            }
        } catch (const std::exception& exception) {
            m_mainWindow->statusBar()->showMessage(
                QString::fromStdString(
                    "Event log warning: " + std::string{exception.what()}),
                5000);
        } catch (...) {
            m_mainWindow->statusBar()->showMessage(
                "Event log warning: unknown error while loading events",
                5000);
        }

        try {
            const auto profileCountResult = m_repository->profileCount();
            if (profileCountResult.has_value()) {
                registeredProfiles = profileCountResult.value();
            } else {
                m_mainWindow->statusBar()->showMessage(
                    QString::fromStdString(
                        "Profile count warning: " + profileCountResult.error()),
                    5000);
            }
        } catch (const std::exception& exception) {
            m_mainWindow->statusBar()->showMessage(
                QString::fromStdString(
                    "Profile count warning: " + std::string{exception.what()}),
                5000);
        } catch (...) {
            m_mainWindow->statusBar()->showMessage(
                "Profile count warning: unknown error while loading profiles",
                5000);
        }
    }

    if (!m_repository) {
        registeredProfiles = static_cast<int>(profileCatalog.size());
    }

    m_mainWindow->refreshOperationalData(m_config, registeredProfiles, profileCatalog, recentEvents);
}

void Application::handleCameraCatalogRequest() {
    if (!m_mainWindow) {
        return;
    }

    m_mainWindow->showCameraCatalog(m_config);
}

void Application::handlePrimaryCameraRequest(int cameraId) {
    const auto iterator = std::find_if(
        m_config.sources.begin(),
        m_config.sources.end(),
        [cameraId](const auto& source) { return source.id == cameraId && source.enabled; });
    if (iterator == m_config.sources.end()) {
        if (m_mainWindow) {
            m_mainWindow->statusBar()->showMessage(
                "Primary camera switch failed: selected camera is unavailable.",
                4000);
        }
        return;
    }

    m_config.ui.primaryCameraId = cameraId;
    const auto saveResult =
    infrastructure::ConfigLoader::save(m_config, Paths::configPath());
    if (!saveResult.has_value() && m_mainWindow) {
        m_mainWindow->statusBar()->showMessage(
            QString::fromStdString("Config warning: " + saveResult.error()),
            5000);
    }

    if (m_mainWindow) {
        m_mainWindow->dashboard()->setPrimaryCamera(cameraId);
        m_mainWindow->statusBar()->showMessage(
            QString("Primary camera changed to \"%1\".")
                .arg(QString::fromStdString(iterator->name)),
            3000);
    }
}

void Application::handleRegisterPerson(
    const QString& fullName,
    const QString& department,
    const QString& role,
    const QString& accessLevel,
    const QString& cardId,
    const QStringList& imagePaths) {
    if (imagePaths.isEmpty()) {
        QMessageBox::warning(
            m_mainWindow.get(),
            "Register Person",
            "Select at least one photo for the watchlist.");
        return;
    }

    const auto fullNameText = stringFromQString(fullName);
    const auto departmentText = stringFromQString(department);
    const auto roleText = stringFromQString(role);
    const auto accessLevelText = stringFromQString(accessLevel);
    const auto cardIdText = stringFromQString(cardId);

    ui::LoadingDialog loadingDialog{
        "Регистрация человека",
        "Подготовка эталонных изображений лица",
        m_mainWindow.get()};
    loadingDialog.show();
    loadingDialog.setProgress(4, "Проверка введённых данных...");

    auto profileDirectory =
        makeUniqueProfileDirectory(m_config.storage.watchlistDirectory, fullNameText);

    loadingDialog.setProgress(12, "Создание каталога профиля...");
    std::error_code errorCode;
    std::filesystem::create_directories(profileDirectory, errorCode);
    if (errorCode) {
        loadingDialog.close();
        QMessageBox::warning(
            m_mainWindow.get(),
            "Register Person",
            QString::fromStdString(
                "Failed to create watchlist folder: " + errorCode.message()));
        return;
    }

    loadingDialog.setProgress(22, "Сохранение карточки человека...");
    const auto metadataResult = writeProfileMetadata(
        profileDirectory,
        fullNameText,
        departmentText,
        roleText,
        accessLevelText,
        cardIdText);
    if (!metadataResult.has_value()) {
        loadingDialog.close();
        QMessageBox::warning(
            m_mainWindow.get(),
            "Register Person",
            QString::fromStdString(metadataResult.error()));
        return;
    }

    int copiedImages = 0;
    QStringList copyWarnings;
    const int imageCount = static_cast<int>(imagePaths.size());

    for (int index = 0; index < imageCount; ++index) {
        const int progressDenominator = std::max(1, imageCount);
        const int startProgress = 28 + (index * 48) / progressDenominator;
        const int endProgress = 28 + ((index + 1) * 48) / progressDenominator;
        loadingDialog.setProgress(
            startProgress,
            QString("Поиск лица на фото %1 из %2...")
                .arg(index + 1)
                .arg(imageCount));

        const auto sourcePath = pathFromQString(imagePaths.at(index));
        cv::Mat image = cv::imread(sourcePath.string(), cv::IMREAD_COLOR);
        if (image.empty()) {
            copyWarnings.push_back(QString::fromStdString(
                sourcePath.filename().string() + ": failed to open image."));
            continue;
        }

        const auto preparedFace =
            services::FaceEnrollmentService::extractReferenceFace(image, m_config.detection);
        if (!preparedFace.has_value()) {
            copyWarnings.push_back(QString::fromStdString(
                sourcePath.filename().string() + ": " + preparedFace.error()));
            continue;
        }

        std::ostringstream fileName;
        fileName << "face_" << std::setfill('0') << std::setw(2) << (index + 1) << ".bmp";
        const auto targetPath = profileDirectory / fileName.str();

        if (!cv::imwrite(targetPath.string(), preparedFace.value())) {
            copyWarnings.push_back(QString::fromStdString(
                sourcePath.filename().string() + ": failed to save face crop."));
            continue;
        }

        ++copiedImages;
        loadingDialog.setProgress(
            endProgress,
            QString("Эталонное лицо %1 из %2 сохранено.")
                .arg(index + 1)
                .arg(imageCount));
    }

    if (copiedImages == 0) {
        loadingDialog.close();
        QMessageBox::warning(
            m_mainWindow.get(),
            "Register Person",
            "No reference photos were copied to the watchlist.");
        return;
    }

    if (m_repository) {
        loadingDialog.setProgress(82, "Синхронизация эмбеддингов с PostgreSQL...");
        try {
            const auto profileEmbeddings =
                infrastructure::WatchlistLoader::loadProfileDirectory(m_config, profileDirectory);
            if (profileEmbeddings.has_value()) {
                if (profileEmbeddings->empty()) {
                    copyWarnings.push_back("Database sync warning: no embeddings were produced for this profile.");
                } else {
                    m_watchlistProfiles.insert(
                        m_watchlistProfiles.end(),
                        profileEmbeddings->begin(),
                        profileEmbeddings->end());
                    const auto syncResult =
                        m_repository->upsertProfileEmbeddings(profileEmbeddings.value());
                    if (!syncResult.has_value()) {
                        copyWarnings.push_back(
                            QString::fromStdString("Database sync warning: " + syncResult.error()));
                    }
                }
            } else {
                copyWarnings.push_back(
                    QString::fromStdString("Watchlist reload warning: " + profileEmbeddings.error()));
            }
        } catch (const std::exception& exception) {
            copyWarnings.push_back(
                QString::fromStdString(
                    "Database sync warning: " + std::string{exception.what()}));
        } catch (...) {
            copyWarnings.push_back("Database sync warning: unknown error");
        }
    } else {
        copyWarnings.push_back("Database is unavailable. The profile was saved on disk only.");
        const auto profileEmbeddings =
            infrastructure::WatchlistLoader::loadProfileDirectory(m_config, profileDirectory);
        if (profileEmbeddings.has_value()) {
            m_watchlistProfiles.insert(
                m_watchlistProfiles.end(),
                profileEmbeddings->begin(),
                profileEmbeddings->end());
        }
    }

    loadingDialog.setProgress(94, "Обновление интерфейса и списков...");
    refreshOperationalData();
    loadingDialog.setProgress(100, "Профиль добавлен.");
    loadingDialog.close();

    QString message = QString("Profile \"%1\" registered with %2 photo(s).")
                          .arg(fullName.trimmed())
                          .arg(copiedImages);
    if (!copyWarnings.isEmpty()) {
        message += "\n\nWarnings:\n" + copyWarnings.join('\n');
    }

    QMessageBox::information(m_mainWindow.get(), "Register Person", message);
    m_mainWindow->statusBar()->showMessage(
        QString("Profile \"%1\" registered.").arg(fullName.trimmed()),
        5000);
}

void Application::handlePeopleDirectoryRequest() {
    if (!m_mainWindow) {
        return;
    }

    ui::LoadingDialog loadingDialog{
        "Пользователи",
        "Загрузка зарегистрированных людей",
        m_mainWindow.get()};
    loadingDialog.show();
    loadingDialog.setProgress(25, "Чтение каталога watchlist...");

    const auto profilesResult =
        infrastructure::ProfileCatalogLoader::load(m_config.storage.watchlistDirectory);
    if (!profilesResult.has_value()) {
        loadingDialog.close();
        QMessageBox::warning(
            m_mainWindow.get(),
            "People Directory",
            QString::fromStdString(profilesResult.error()));
        return;
    }

    loadingDialog.setProgress(100, "Список пользователей готов.");
    loadingDialog.close();
    m_mainWindow->showPeopleDirectory(profilesResult.value());
}

void Application::handleDeletePersonRequest(
    const QString& fullName,
    const QString& profileDirectory) {
    if (!m_mainWindow) {
        return;
    }

    const auto fullNameText = stringFromQString(fullName);
    const auto profileDirectoryPath = pathFromQString(profileDirectory);

    if (fullNameText.empty() || profileDirectoryPath.empty()) {
        QMessageBox::warning(
            m_mainWindow.get(),
            "Delete Person",
            "Cannot delete the selected person because profile metadata is incomplete.");
        return;
    }

    if (!isPathInsideDirectory(profileDirectoryPath, m_config.storage.watchlistDirectory)) {
        QMessageBox::warning(
            m_mainWindow.get(),
            "Delete Person",
            "Refusing to delete a directory outside the configured watchlist folder.");
        return;
    }

    std::error_code pathErrorCode;
    if (!std::filesystem::is_directory(profileDirectoryPath, pathErrorCode) || pathErrorCode) {
        QMessageBox::warning(
            m_mainWindow.get(),
            "Delete Person",
            "The selected profile directory does not exist.");
        return;
    }

    const auto confirmation = QMessageBox::question(
        m_mainWindow.get(),
        "Delete Person",
        QString("Delete \"%1\" and all reference embeddings? Recognition events will remain in the log.")
            .arg(fullName.trimmed()),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (confirmation != QMessageBox::Yes) {
        return;
    }

    ui::LoadingDialog loadingDialog{
        "Удаление человека",
        "Удаление фотографий и эмбеддингов",
        m_mainWindow.get()};
    loadingDialog.show();
    loadingDialog.setProgress(15, "Удаление эмбеддингов из PostgreSQL...");

    QStringList warnings;

    if (m_repository) {
        try {
            const auto deleteResult =
                m_repository->deleteProfileEmbeddings(fullNameText, profileDirectoryPath.string());
            if (!deleteResult.has_value()) {
                warnings.push_back(
                    QString::fromStdString("Database delete warning: " + deleteResult.error()));
            }
        } catch (const std::exception& exception) {
            warnings.push_back(
                QString::fromStdString(
                    "Database delete warning: " + std::string{exception.what()}));
        } catch (...) {
            warnings.push_back("Database delete warning: unknown error");
        }
    }

    loadingDialog.setProgress(42, "Удаление каталога профиля...");
    std::error_code errorCode;
    const auto removedEntries = std::filesystem::remove_all(profileDirectoryPath, errorCode);
    if (errorCode) {
        loadingDialog.close();
        QMessageBox::warning(
            m_mainWindow.get(),
            "Delete Person",
            QString::fromStdString("Failed to delete profile folder: " + errorCode.message()));
        return;
    }

    if (removedEntries == 0) {
        warnings.push_back("Profile folder was already empty or missing.");
    }

    std::erase_if(
        m_watchlistProfiles,
        [&](const core::FaceProfile& profile) {
            return profile.fullName == fullNameText
                || profile.profileDirectory == profileDirectoryPath;
        });

    loadingDialog.setProgress(70, "Обновление списка профилей...");

    loadingDialog.setProgress(92, "Обновление интерфейса...");
    refreshOperationalData();
    loadingDialog.setProgress(100, "Профиль удалён.");
    loadingDialog.close();

    QString message = QString("Profile \"%1\" was deleted.").arg(fullName.trimmed());
    if (!warnings.isEmpty()) {
        message += "\n\nWarnings:\n" + warnings.join('\n');
    }

    QMessageBox::information(m_mainWindow.get(), "Delete Person", message);
    m_mainWindow->statusBar()->showMessage(
        QString("Profile \"%1\" deleted.").arg(fullName.trimmed()),
        5000);
}

void Application::handleEventLogRequest() {
    if (!m_mainWindow) {
        return;
    }

    std::vector<core::RecognitionEvent> events;

    ui::LoadingDialog loadingDialog{
        "Журнал событий",
        "Загрузка последних распознаваний и событий",
        m_mainWindow.get()};
    loadingDialog.show();
    loadingDialog.setProgress(20, "Запрос событий из PostgreSQL...");

    if (m_repository) {
        try {
            const auto recentEventsResult = m_repository->recentEvents(100);
            if (recentEventsResult.has_value()) {
                events = recentEventsResult.value();
            } else {
                loadingDialog.close();
                QMessageBox::warning(
                    m_mainWindow.get(),
                    "Event Log",
                    QString::fromStdString(recentEventsResult.error()));
                return;
            }
        } catch (const std::exception& exception) {
            loadingDialog.close();
            QMessageBox::warning(
                m_mainWindow.get(),
                "Event Log",
                QString::fromStdString(std::string{exception.what()}));
            return;
        } catch (...) {
            loadingDialog.close();
            QMessageBox::warning(
                m_mainWindow.get(),
                "Event Log",
                "Unknown error while loading the event log.");
            return;
        }
    }

    loadingDialog.setProgress(100, "Журнал готов.");
    loadingDialog.close();
    m_mainWindow->showEventLog(events);
}

void Application::handleSettingsSaveRequest(const core::AppConfig& config) {
    if (!m_mainWindow) {
        return;
    }

    m_config = config;
    sanitizeConfig();

    const auto saveResult = infrastructure::ConfigLoader::save(m_config, Paths::configPath());
    if (!saveResult.has_value()) {
        QMessageBox::warning(
            m_mainWindow.get(),
            "Settings",
            QString::fromStdString("Failed to save app_config.yaml: " + saveResult.error()));
        return;
    }

    m_mainWindow->statusBar()->showMessage(
        "Settings saved to app_config.yaml. Applying configuration...",
        3000);
    handleReloadConfig();
}

void Application::handleRawConfigSaveRequest(const QString& yamlText) {
    if (!m_mainWindow) {
        return;
    }

    const QByteArray bytes = yamlText.toUtf8();
    const auto configPath = Paths::configPath();
    auto temporaryPath = configPath;
    temporaryPath += ".tmp";

    std::ofstream stream{temporaryPath, std::ios::binary | std::ios::trunc};
    if (!stream.is_open()) {
        QMessageBox::warning(
            m_mainWindow.get(),
            "Settings",
            "Failed to open app_config.yaml for writing.");
        return;
    }

    stream.write(bytes.constData(), bytes.size());
    stream.close();
    if (!stream) {
        QMessageBox::warning(
            m_mainWindow.get(),
            "Settings",
            "Failed to write app_config.yaml.");
        return;
    }

    const auto validationResult = infrastructure::ConfigLoader::load(temporaryPath);
    if (!validationResult.has_value()) {
        std::error_code cleanupError;
        std::filesystem::remove(temporaryPath, cleanupError);
        QMessageBox::warning(
            m_mainWindow.get(),
            "Settings",
            QString::fromStdString("YAML was not saved: " + validationResult.error()));
        return;
    }

    std::error_code copyError;
    std::filesystem::copy_file(
        temporaryPath,
        configPath,
        std::filesystem::copy_options::overwrite_existing,
        copyError);
    std::error_code cleanupError;
    std::filesystem::remove(temporaryPath, cleanupError);
    if (copyError) {
        QMessageBox::warning(
            m_mainWindow.get(),
            "Settings",
            QString::fromStdString("Failed to replace app_config.yaml: " + copyError.message()));
        return;
    }

    m_mainWindow->statusBar()->showMessage(
        "YAML saved to app_config.yaml. Applying configuration...",
        3000);
    handleReloadConfig();
}

std::vector<core::FaceProfile> Application::loadProfileCatalog() const {
    try {
        const auto profilesResult =
            infrastructure::ProfileCatalogLoader::load(m_config.storage.watchlistDirectory);
        if (profilesResult.has_value()) {
            return profilesResult.value();
        }
    } catch (...) {
        // The GUI must stay available even if the catalog cannot be read.
    }

    return {};
}

void Application::handleReloadConfig() {
    if (!m_mainWindow) {
        return;
    }

    ui::LoadingDialog loadingDialog{
        "Перезагрузка конфигурации",
        "Применение YAML, камер и базы данных",
        m_mainWindow.get()};
    loadingDialog.show();
    loadingDialog.setProgress(5, "Чтение app_config.yaml...");

    const auto configResult = infrastructure::ConfigLoader::load(Paths::configPath());
    if (!configResult.has_value()) {
        loadingDialog.close();
        QMessageBox::warning(
            m_mainWindow.get(),
            "Reload Config",
            QString::fromStdString(configResult.error()));
        return;
    }

    m_config = configResult.value();
    sanitizeConfig();

    loadingDialog.setProgress(18, "Проверка каталогов данных...");
    std::error_code errorCode;
    std::filesystem::create_directories(m_config.storage.watchlistDirectory, errorCode);
    errorCode.clear();
    std::filesystem::create_directories(m_config.storage.snapshotsDirectory, errorCode);

    std::vector<core::FaceProfile> watchlistProfiles;
    loadingDialog.setProgress(30, "Загрузка watchlist...");
    try {
        const auto watchlistResult = infrastructure::WatchlistLoader::load(m_config);
        if (watchlistResult.has_value()) {
            watchlistProfiles = watchlistResult.value();
            m_watchlistProfiles = watchlistProfiles;
        } else {
            m_mainWindow->statusBar()->showMessage(
                QString::fromStdString("Watchlist warning: " + watchlistResult.error()),
                5000);
            m_watchlistProfiles.clear();
        }
    } catch (const std::exception& exception) {
        m_mainWindow->statusBar()->showMessage(
            QString::fromStdString(
                "Watchlist warning: " + std::string{exception.what()}),
            5000);
    } catch (...) {
        m_mainWindow->statusBar()->showMessage(
            "Watchlist warning: unknown reload error",
            5000);
    }

    m_repository.reset();
    loadingDialog.setProgress(45, "Подключение к PostgreSQL...");
    try {
        auto repository = std::make_shared<storage::PgRepository>(m_config.database);
        const auto initResult = repository->initialize();
        if (initResult.has_value()) {
            m_repository = std::move(repository);
        } else {
            const auto errorText = initResult.error();
            const bool pgvectorMissing =
                errorText.find("\"vector\"") != std::string::npos
                || errorText.find("pgvector") != std::string::npos;
            m_mainWindow->statusBar()->showMessage(
                pgvectorMissing
                    ? "PostgreSQL pgvector is unavailable. Local watchlist recognition fallback is active."
                    : QString::fromStdString("Database warning: " + errorText),
                5000);
        }
    } catch (const std::exception& exception) {
        m_mainWindow->statusBar()->showMessage(
            QString::fromStdString(
                "Database warning: " + std::string{exception.what()}),
            5000);
    } catch (...) {
        m_mainWindow->statusBar()->showMessage(
            "Database warning: unknown reload error",
            5000);
    }

    if (m_repository && m_config.database.syncWatchlistOnStartup) {
        loadingDialog.setProgress(58, "Синхронизация профилей...");
        try {
            const auto syncResult = m_repository->syncProfiles(watchlistProfiles);
            if (!syncResult.has_value()) {
                m_mainWindow->statusBar()->showMessage(
                    QString::fromStdString("Database warning: " + syncResult.error()),
                    5000);
            }
        } catch (const std::exception& exception) {
            m_mainWindow->statusBar()->showMessage(
                QString::fromStdString(
                    "Database warning: " + std::string{exception.what()}),
                5000);
        } catch (...) {
            m_mainWindow->statusBar()->showMessage(
                "Database warning: unknown sync error",
                5000);
        }
    }

    if (!m_repository && watchlistProfiles.empty()) {
        m_mainWindow->statusBar()->showMessage(
            "Recognition notice: no reference faces are registered.",
            5000);
    } else if (watchlistProfiles.empty()) {
        try {
            const auto profileCountResult = m_repository->profileCount();
            if (profileCountResult.has_value() && profileCountResult.value() <= 0) {
                m_mainWindow->statusBar()->showMessage(
                    "Recognition notice: no reference faces are registered.",
                    5000);
            }
        } catch (...) {
            m_mainWindow->statusBar()->showMessage(
                "Recognition notice: no reference faces are registered.",
                5000);
        }
    }

    m_snapshotService.reset();
    loadingDialog.setProgress(70, "Подготовка снимков...");
    try {
        m_snapshotService =
            std::make_shared<services::SnapshotService>(m_config.storage.snapshotsDirectory);
    } catch (const std::exception& exception) {
        m_mainWindow->statusBar()->showMessage(
            QString::fromStdString(
                "Snapshot warning: " + std::string{exception.what()}),
            5000);
    } catch (...) {
        m_mainWindow->statusBar()->showMessage(
            "Snapshot warning: unknown reload error",
            5000);
    }

    if (m_surveillanceService) {
        loadingDialog.setProgress(78, "Остановка старых потоков камер...");
        m_surveillanceService->stop();
    }

    m_surveillanceService.reset();
    loadingDialog.setProgress(86, "Запуск видеопотоков камер...");
    try {
        m_surveillanceService = std::make_unique<services::SurveillanceService>(
            m_config,
            m_repository,
            m_snapshotService,
            m_watchlistProfiles);
        attachSurveillanceSignals();
        m_surveillanceService->start();
    } catch (const std::exception& exception) {
        loadingDialog.close();
        QMessageBox::warning(
            m_mainWindow.get(),
            "Reload Config",
            QString::fromStdString(
                "Video monitoring service is unavailable: "
                + std::string{exception.what()}));
        refreshOperationalData();
        return;
    } catch (...) {
        loadingDialog.close();
        QMessageBox::warning(
            m_mainWindow.get(),
            "Reload Config",
            "Video monitoring service is unavailable: unknown error.");
        refreshOperationalData();
        return;
    }

    loadingDialog.setProgress(96, "Обновление интерфейса...");
    refreshOperationalData();
    loadingDialog.setProgress(100, "Конфигурация применена.");
    loadingDialog.close();
    m_mainWindow->statusBar()->showMessage("Configuration reloaded from file.", 3000);
}

void Application::addStartupIssue(std::string issue) {
    if (issue.empty()) {
        return;
    }

    const auto iterator =
        std::find(m_startupIssues.begin(), m_startupIssues.end(), issue);
    if (iterator == m_startupIssues.end()) {
        m_startupIssues.push_back(std::move(issue));
    }
}

void Application::sanitizeConfig() {
    const auto fallbackConfig = makeFallbackConfig();

    if (m_config.applicationName.empty()) {
        m_config.applicationName = fallbackConfig.applicationName;
    }

    if (m_config.storage.watchlistDirectory.empty()) {
        m_config.storage.watchlistDirectory = fallbackConfig.storage.watchlistDirectory;
        addStartupIssue("Config warning: watchlist directory is missing. Using default path.");
    }

    if (m_config.storage.snapshotsDirectory.empty()) {
        m_config.storage.snapshotsDirectory = fallbackConfig.storage.snapshotsDirectory;
        addStartupIssue("Config warning: snapshot directory is missing. Using default path.");
    }

    if (m_config.detection.cascadePath.empty()) {
        m_config.detection.cascadePath = fallbackConfig.detection.cascadePath;
        addStartupIssue("Config warning: cascade path is missing. Using bundled detector model.");
    }

    if (m_config.antiSpoofing.modelPath.empty()) {
        m_config.antiSpoofing.modelPath = fallbackConfig.antiSpoofing.modelPath;
        addStartupIssue("Config warning: anti-spoofing model path is missing. Using bundled model.");
    }

    if (m_config.antiSpoofing.secondaryModelPath.empty()) {
        m_config.antiSpoofing.secondaryModelPath = fallbackConfig.antiSpoofing.secondaryModelPath;
        addStartupIssue("Config warning: secondary anti-spoofing model path is missing. Using bundled model.");
    }

    if (m_config.antiSpoofing.phoneModelPath.empty()) {
        m_config.antiSpoofing.phoneModelPath = fallbackConfig.antiSpoofing.phoneModelPath;
        addStartupIssue("Config warning: phone detector model path is missing. Using bundled model.");
    }

    if (m_config.detection.processEveryNthFrame < 1) {
        m_config.detection.processEveryNthFrame = 1;
        addStartupIssue("Config warning: process_every_nth_frame was invalid and was reset to 1.");
    }

    if (m_config.detection.recognitionThreshold < 0.0
        || m_config.detection.recognitionThreshold > 1.0) {
        m_config.detection.recognitionThreshold = fallbackConfig.detection.recognitionThreshold;
        addStartupIssue(
            "Config warning: recognition threshold was outside the 0..1 range and was reset.");
    }

    if (m_config.detection.stableFaceSeconds <= 0.0
        || m_config.detection.stableFaceSeconds > 10.0) {
        m_config.detection.stableFaceSeconds = fallbackConfig.detection.stableFaceSeconds;
        addStartupIssue(
            "Config warning: stable_face_seconds was invalid and was reset.");
    }

    if (m_config.detection.eventCooldownSeconds < 0) {
        m_config.detection.eventCooldownSeconds = 0;
        addStartupIssue("Config warning: event cooldown was negative and was reset to 0.");
    }

    if (m_config.detection.minFaceSize < 24) {
        m_config.detection.minFaceSize = std::max(24, fallbackConfig.detection.minFaceSize);
        addStartupIssue("Config warning: minimum face size was too small and was reset.");
    }

    if (m_config.antiSpoofing.spoofThreshold < 0.0
        || m_config.antiSpoofing.spoofThreshold > 1.0) {
        m_config.antiSpoofing.spoofThreshold = fallbackConfig.antiSpoofing.spoofThreshold;
        addStartupIssue("Config warning: anti-spoofing spoof threshold was reset.");
    }

    if (m_config.antiSpoofing.liveThreshold < 0.0
        || m_config.antiSpoofing.liveThreshold > 1.0) {
        m_config.antiSpoofing.liveThreshold = fallbackConfig.antiSpoofing.liveThreshold;
        addStartupIssue("Config warning: anti-spoofing live threshold was reset.");
    }

    if (m_config.antiSpoofing.cropScale < 1.0 || m_config.antiSpoofing.cropScale > 6.0) {
        m_config.antiSpoofing.cropScale = fallbackConfig.antiSpoofing.cropScale;
        addStartupIssue("Config warning: anti-spoofing crop scale was reset.");
    }

    if (m_config.antiSpoofing.secondaryCropScale < 1.0
        || m_config.antiSpoofing.secondaryCropScale > 6.0) {
        m_config.antiSpoofing.secondaryCropScale = fallbackConfig.antiSpoofing.secondaryCropScale;
        addStartupIssue("Config warning: secondary anti-spoofing crop scale was reset.");
    }

    if (m_config.antiSpoofing.screenThreshold < 0.0
        || m_config.antiSpoofing.screenThreshold > 1.0) {
        m_config.antiSpoofing.screenThreshold = fallbackConfig.antiSpoofing.screenThreshold;
        addStartupIssue("Config warning: anti-spoofing screen threshold was reset.");
    }

    if (m_config.antiSpoofing.displayThreshold < 0.0
        || m_config.antiSpoofing.displayThreshold > 1.0) {
        m_config.antiSpoofing.displayThreshold = fallbackConfig.antiSpoofing.displayThreshold;
        addStartupIssue("Config warning: display spoof threshold was reset.");
    }

    if (m_config.antiSpoofing.displaySearchScale < 2.5
        || m_config.antiSpoofing.displaySearchScale > 12.0) {
        m_config.antiSpoofing.displaySearchScale = fallbackConfig.antiSpoofing.displaySearchScale;
        addStartupIssue("Config warning: display spoof search scale was reset.");
    }

    if (m_config.antiSpoofing.phoneConfidenceThreshold < 0.0
        || m_config.antiSpoofing.phoneConfidenceThreshold > 1.0) {
        m_config.antiSpoofing.phoneConfidenceThreshold =
            fallbackConfig.antiSpoofing.phoneConfidenceThreshold;
        addStartupIssue("Config warning: phone detector confidence threshold was reset.");
    }

    if (m_config.antiSpoofing.phoneNmsThreshold < 0.0
        || m_config.antiSpoofing.phoneNmsThreshold > 1.0) {
        m_config.antiSpoofing.phoneNmsThreshold = fallbackConfig.antiSpoofing.phoneNmsThreshold;
        addStartupIssue("Config warning: phone detector NMS threshold was reset.");
    }

    if (m_config.antiSpoofing.phoneFaceOverlapThreshold < 0.0
        || m_config.antiSpoofing.phoneFaceOverlapThreshold > 1.0) {
        m_config.antiSpoofing.phoneFaceOverlapThreshold =
            fallbackConfig.antiSpoofing.phoneFaceOverlapThreshold;
        addStartupIssue("Config warning: phone detector face overlap threshold was reset.");
    }

    if (m_config.ui.refreshIntervalMs <= 0) {
        m_config.ui.refreshIntervalMs = fallbackConfig.ui.refreshIntervalMs;
        addStartupIssue("Config warning: refresh interval was invalid and was reset.");
    }

    if (m_config.sources.empty()) {
        m_config.sources = fallbackConfig.sources;
        addStartupIssue("Config warning: no video sources were configured. Using fallback sources.");
    }

    int generatedId = 1;
    bool hasEnabledSource = false;

    for (auto& source : m_config.sources) {
        if (source.id <= 0) {
            source.id = generatedId;
            addStartupIssue("Config warning: one of the sources had no valid id and was renumbered.");
        }

        if (source.name.empty()) {
            source.name = "Source " + std::to_string(source.id);
        }

        if (source.kind == core::SourceKind::CameraIndex && source.value.empty()) {
            source.value = "0";
        }

        if ((source.kind == core::SourceKind::Http || source.kind == core::SourceKind::Rtsp)
            && source.connection.protocol.empty()
            && source.connection.isConfigured()) {
            source.connection.protocol =
                source.kind == core::SourceKind::Rtsp ? "rtsp" : "http";
        }

        if ((source.kind == core::SourceKind::Http || source.kind == core::SourceKind::Rtsp)
            && source.value.empty()
            && source.connection.isConfigured()) {
            source.value = source.connection.buildUrl();
        }

        if ((source.kind == core::SourceKind::Http || source.kind == core::SourceKind::Rtsp)
            && source.value.empty()) {
            addStartupIssue(
                "Source warning: network source '" + source.name + "' has an empty URL.");
        }

        if (source.enabled) {
            hasEnabledSource = true;
        }

        if (source.kind == core::SourceKind::VideoFile) {
            if (source.value.empty()) {
                addStartupIssue(
                    "Source warning: video file source '" + source.name + "' has an empty path.");
            } else if (!pathExists(source.value)) {
                addStartupIssue(
                    "Source warning: video file for '" + source.name + "' was not found: "
                    + source.value);
            }
        }

        ++generatedId;
    }

    if (!hasEnabledSource) {
        m_config.ui.primaryCameraId = 0;
        addStartupIssue(
            "Config warning: all video sources are disabled in app_config.yaml. The GUI will stay available, but no camera streams will be started.");
    } else {
        const auto primaryEnabledIt = std::find_if(
            m_config.sources.begin(),
            m_config.sources.end(),
            [this](const auto& source) {
                return source.id == m_config.ui.primaryCameraId && source.enabled;
            });

        if (primaryEnabledIt == m_config.sources.end()) {
            const auto firstEnabledIt = std::find_if(
                m_config.sources.begin(),
                m_config.sources.end(),
                [](const auto& source) { return source.enabled; });

            if (firstEnabledIt != m_config.sources.end()) {
                m_config.ui.primaryCameraId = firstEnabledIt->id;
                addStartupIssue(
                    "Config warning: primary camera id was invalid or disabled. The first enabled source is now primary.");
            }
        }
    }

    if (!m_config.sources.empty() && m_config.ui.primaryCameraId > 0
        && !hasSourceId(m_config, m_config.ui.primaryCameraId)) {
        m_config.ui.primaryCameraId = 0;
        addStartupIssue(
            "Config warning: primary camera id was not found in the current camera list.");
    }

    if (!pathExists(m_config.detection.cascadePath)) {
        addStartupIssue(
            "Detector warning: cascade file was not found at "
            + m_config.detection.cascadePath.string()
            + ". Live video will stay available, but face detection will be disabled.");
    }

    if (m_config.antiSpoofing.enabled && !pathExists(m_config.antiSpoofing.modelPath)) {
        addStartupIssue(
            "Anti-spoofing warning: model was not found at "
            + m_config.antiSpoofing.modelPath.string()
            + ". Recognition will continue without spoofing checks.");
    }

    if (m_config.antiSpoofing.enabled && !pathExists(m_config.antiSpoofing.secondaryModelPath)) {
        addStartupIssue(
            "Anti-spoofing warning: secondary model was not found at "
            + m_config.antiSpoofing.secondaryModelPath.string()
            + ". Ensemble will run with available models only.");
    }

    if (m_config.antiSpoofing.enabled
        && m_config.antiSpoofing.phoneDetectionEnabled
        && !pathExists(m_config.antiSpoofing.phoneModelPath)) {
        addStartupIssue(
            "Anti-spoofing warning: phone detector model was not found at "
            + m_config.antiSpoofing.phoneModelPath.string()
            + ". Phone-on-screen attacks will be checked only by face and contour heuristics.");
    }
}

core::AppConfig Application::makeFallbackConfig() const {
    core::AppConfig config;
    const auto root = Paths::projectRoot();

    config.applicationName = "SecureVision Diploma";
    config.database.host = "127.0.0.1";
    config.database.port = 5432;
    config.database.name = "opencv_detector";
    config.database.user = "opencv_detector";
    config.database.password = "opencv_detector";
    config.database.sslmode = "disable";
    config.database.syncWatchlistOnStartup = true;

    config.storage.watchlistDirectory = root / "data" / "watchlist";
    config.storage.snapshotsDirectory = root / "data" / "runtime" / "snapshots";

    config.detection.processEveryNthFrame = 1;
    config.detection.recognitionThreshold = 0.62;
    config.detection.stableFaceSeconds = 1.0;
    config.detection.eventCooldownSeconds = 6;
    config.detection.minFaceSize = 80;
    config.detection.saveUnknownFaces = true;
    config.detection.cascadePath =
        root / "assets" / "models" / "haarcascade_frontalface_default.xml";

    config.antiSpoofing.enabled = true;
    config.antiSpoofing.modelPath = root / "assets" / "models" / "MiniFASNetV2.onnx";
    config.antiSpoofing.secondaryModelPath = root / "assets" / "models" / "MiniFASNetV1SE.onnx";
    config.antiSpoofing.phoneModelPath =
        root / "assets" / "models" / "object_detection_yolox_2022nov_int8.onnx";
    config.antiSpoofing.spoofThreshold = 0.55;
    config.antiSpoofing.liveThreshold = 0.60;
    config.antiSpoofing.cropScale = 2.7;
    config.antiSpoofing.secondaryCropScale = 4.0;
    config.antiSpoofing.screenCheckEnabled = true;
    config.antiSpoofing.screenThreshold = 0.32;
    config.antiSpoofing.displayDetectionEnabled = true;
    config.antiSpoofing.displayThreshold = 0.30;
    config.antiSpoofing.displaySearchScale = 7.5;
    config.antiSpoofing.phoneDetectionEnabled = true;
    config.antiSpoofing.phoneConfidenceThreshold = 0.35;
    config.antiSpoofing.phoneNmsThreshold = 0.45;
    config.antiSpoofing.phoneFaceOverlapThreshold = 0.12;
    config.antiSpoofing.blockSpoofedFaces = true;

    config.ui.primaryCameraId = 1;
    config.ui.refreshIntervalMs = 33;

    config.sources.push_back(
        core::VideoSourceConfig{1, "Local Camera", core::SourceKind::CameraIndex, "0", true});

    return config;
}

} // namespace diploma::app
