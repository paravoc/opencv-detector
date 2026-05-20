#include "RegisterPersonDialog.h"

#include "../app/Paths.h"
#include "../services/FaceEnrollmentService.h"

#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <filesystem>
#include <opencv2/imgcodecs.hpp>
#include <system_error>

namespace diploma::ui {
namespace {

constexpr int kPreviewWidth = 320;
constexpr int kPreviewHeight = 200;

std::filesystem::path makeCapturedFramePath(int cameraId) {
    const auto captureDirectory = app::Paths::projectRoot() / "data" / "runtime" / "captures";
    std::error_code errorCode;
    std::filesystem::create_directories(captureDirectory, errorCode);
    if (errorCode) {
        return {};
    }

    const auto timestamp = QDateTime::currentDateTimeUtc().toString("yyyyMMdd_hhmmss_zzz");
    return captureDirectory
        / QString("camera_%1_%2.bmp")
              .arg(cameraId)
              .arg(timestamp)
              .toStdString();
}

} // namespace

RegisterPersonDialog::RegisterPersonDialog(QWidget* parent)
    : QDialog(parent) {
    setWindowTitle("Register Person");
    resize(760, 700);

    auto* rootLayout = new QVBoxLayout{this};
    rootLayout->setContentsMargins(18, 18, 18, 18);
    rootLayout->setSpacing(14);

    auto* hintLabel = new QLabel{
        "Create a person card and attach reference photos or capture a detected face directly from a live camera.",
        this};
    hintLabel->setWordWrap(true);

    auto* formLayout = new QFormLayout{};
    formLayout->setHorizontalSpacing(14);
    formLayout->setVerticalSpacing(12);

    m_fullNameEdit = new QLineEdit{this};
    m_departmentEdit = new QLineEdit{"Security", this};
    m_roleEdit = new QLineEdit{"Employee", this};
    m_accessLevelEdit = new QLineEdit{"Standard", this};
    m_cardIdEdit = new QLineEdit{"N/A", this};

    formLayout->addRow("Full name", m_fullNameEdit);
    formLayout->addRow("Department", m_departmentEdit);
    formLayout->addRow("Role", m_roleEdit);
    formLayout->addRow("Access level", m_accessLevelEdit);
    formLayout->addRow("Card ID", m_cardIdEdit);

    auto* cameraCaptureLabel = new QLabel{"Capture from camera", this};
    cameraCaptureLabel->setObjectName("sectionLabel");

    auto* cameraCaptureLayout = new QVBoxLayout{};
    cameraCaptureLayout->setContentsMargins(0, 0, 0, 0);
    cameraCaptureLayout->setSpacing(10);

    auto* cameraControlsLayout = new QHBoxLayout{};
    cameraControlsLayout->setContentsMargins(0, 0, 0, 0);
    cameraControlsLayout->setSpacing(8);

    m_cameraCombo = new QComboBox{this};
    m_cameraCombo->setMinimumWidth(260);
    auto* previewButton = new QPushButton{"Preview detected face", this};
    auto* captureButton = new QPushButton{"Capture face from camera", this};

    cameraControlsLayout->addWidget(m_cameraCombo, 1);
    cameraControlsLayout->addWidget(previewButton);
    cameraControlsLayout->addWidget(captureButton);

    m_capturePreviewLabel = new QLabel{"No preview yet", this};
    m_capturePreviewLabel->setObjectName("feedLabel");
    m_capturePreviewLabel->setFixedHeight(kPreviewHeight);
    m_capturePreviewLabel->setMinimumWidth(kPreviewWidth);
    m_capturePreviewLabel->setAlignment(Qt::AlignCenter);

    auto* captureHintLabel = new QLabel{
        "Point the camera at the target face. The system will detect and save only the face crop, not the full frame.",
        this};
    captureHintLabel->setWordWrap(true);

    cameraCaptureLayout->addLayout(cameraControlsLayout);
    cameraCaptureLayout->addWidget(m_capturePreviewLabel);
    cameraCaptureLayout->addWidget(captureHintLabel);

    auto* photosLabel = new QLabel{"Reference face images", this};
    m_imagesList = new QListWidget{this};

    auto* photoButtonsLayout = new QHBoxLayout{};
    photoButtonsLayout->setContentsMargins(0, 0, 0, 0);
    photoButtonsLayout->setSpacing(8);

    auto* addPhotosButton = new QPushButton{"Add photos...", this};
    auto* removePhotoButton = new QPushButton{"Remove selected", this};
    photoButtonsLayout->addWidget(addPhotosButton);
    photoButtonsLayout->addWidget(removePhotoButton);
    photoButtonsLayout->addStretch();

    auto* buttonBox =
        new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this};

    rootLayout->addWidget(hintLabel);
    rootLayout->addLayout(formLayout);
    rootLayout->addWidget(cameraCaptureLabel);
    rootLayout->addLayout(cameraCaptureLayout);
    rootLayout->addWidget(photosLabel);
    rootLayout->addWidget(m_imagesList, 1);
    rootLayout->addLayout(photoButtonsLayout);
    rootLayout->addWidget(buttonBox);

    connect(addPhotosButton, &QPushButton::clicked, this, &RegisterPersonDialog::selectImages);
    connect(removePhotoButton, &QPushButton::clicked, this, &RegisterPersonDialog::removeSelectedImage);
    connect(
        m_cameraCombo,
        &QComboBox::currentIndexChanged,
        this,
        [this](int) {
            m_capturePreviewLabel->setText("No preview yet");
            m_capturePreviewLabel->setPixmap({});
        });
    connect(previewButton, &QPushButton::clicked, this, &RegisterPersonDialog::refreshCameraPreview);
    connect(captureButton, &QPushButton::clicked, this, &RegisterPersonDialog::captureFromCamera);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &RegisterPersonDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &RegisterPersonDialog::reject);
}

void RegisterPersonDialog::setDetectionConfig(const diploma::core::DetectionConfig& detectionConfig) {
    m_detectionConfig = detectionConfig;
}

void RegisterPersonDialog::setCameraSources(
    const std::vector<diploma::core::VideoSourceConfig>& sources,
    int preferredCameraId) {
    m_cameraCombo->clear();

    int preferredIndex = -1;
    int currentIndex = 0;

    for (const auto& source : sources) {
        if (!source.enabled) {
            continue;
        }

        m_cameraCombo->addItem(QString::fromStdString(source.name), source.id);
        if (source.id == preferredCameraId) {
            preferredIndex = currentIndex;
        }
        ++currentIndex;
    }

    if (preferredIndex >= 0) {
        m_cameraCombo->setCurrentIndex(preferredIndex);
    }

    const bool hasSources = m_cameraCombo->count() > 0;
    m_cameraCombo->setEnabled(hasSources);
    if (!hasSources) {
        m_capturePreviewLabel->setText("No configured camera");
        m_capturePreviewLabel->setPixmap({});
    }
}

void RegisterPersonDialog::setCameraSnapshotProvider(CameraSnapshotProvider provider) {
    m_cameraSnapshotProvider = std::move(provider);
}

QString RegisterPersonDialog::fullName() const {
    return m_fullNameEdit->text().trimmed();
}

QString RegisterPersonDialog::department() const {
    return m_departmentEdit->text().trimmed();
}

QString RegisterPersonDialog::role() const {
    return m_roleEdit->text().trimmed();
}

QString RegisterPersonDialog::accessLevel() const {
    return m_accessLevelEdit->text().trimmed();
}

QString RegisterPersonDialog::cardId() const {
    return m_cardIdEdit->text().trimmed();
}

QStringList RegisterPersonDialog::imagePaths() const {
    QStringList paths;
    for (int index = 0; index < m_imagesList->count(); ++index) {
        paths.push_back(m_imagesList->item(index)->text());
    }
    return paths;
}

void RegisterPersonDialog::accept() {
    if (fullName().isEmpty()) {
        QMessageBox::warning(this, "Invalid person", "Enter the full name of the person.");
        return;
    }

    if (imagePaths().isEmpty()) {
        QMessageBox::warning(this, "Invalid person", "Attach at least one reference photo.");
        return;
    }

    QDialog::accept();
}

void RegisterPersonDialog::selectImages() {
    const auto selectedFiles = QFileDialog::getOpenFileNames(
        this,
        "Select face photos",
        QString{},
        "Image Files (*.jpg *.jpeg *.png *.bmp);;All Files (*.*)");

    for (const auto& filePath : selectedFiles) {
        if (filePath.isEmpty()) {
            continue;
        }

        const auto matches = m_imagesList->findItems(filePath, Qt::MatchExactly);
        if (matches.empty()) {
            m_imagesList->addItem(filePath);
        }
    }
}

void RegisterPersonDialog::removeSelectedImage() {
    qDeleteAll(m_imagesList->selectedItems());
}

void RegisterPersonDialog::refreshCameraPreview() {
    const int cameraId = selectedCameraId();
    if (cameraId < 0) {
        QMessageBox::warning(
            this,
            "Camera preview",
            "No camera is selected.");
        return;
    }

    if (!m_cameraSnapshotProvider) {
        QMessageBox::warning(
            this,
            "Camera preview",
            "Camera snapshot provider is unavailable.");
        return;
    }

    const auto frame = m_cameraSnapshotProvider(cameraId);
    if (frame.isNull()) {
        QMessageBox::warning(
            this,
            "Camera preview",
            "No frame is available from the selected camera yet. Wait until the feed is live.");
        return;
    }

    const auto faceResult =
        services::FaceEnrollmentService::extractReferenceFace(frame, m_detectionConfig);
    if (!faceResult.has_value()) {
        QMessageBox::warning(
            this,
            "Camera preview",
            QString::fromStdString(faceResult.error()));
        return;
    }

    m_capturePreviewLabel->setText({});
    m_capturePreviewLabel->setPixmap(QPixmap::fromImage(faceResult.value()).scaled(
        m_capturePreviewLabel->size(),
        Qt::KeepAspectRatio,
        Qt::SmoothTransformation));
}

void RegisterPersonDialog::captureFromCamera() {
    const int cameraId = selectedCameraId();
    if (cameraId < 0) {
        QMessageBox::warning(
            this,
            "Capture from camera",
            "No camera is selected.");
        return;
    }

    if (!m_cameraSnapshotProvider) {
        QMessageBox::warning(
            this,
            "Capture from camera",
            "Camera snapshot provider is unavailable.");
        return;
    }

    const auto frame = m_cameraSnapshotProvider(cameraId);
    if (frame.isNull()) {
        QMessageBox::warning(
            this,
            "Capture from camera",
            "No live frame is available from the selected camera.");
        return;
    }

    const auto faceResult =
        services::FaceEnrollmentService::extractReferenceFace(frame, m_detectionConfig);
    if (!faceResult.has_value()) {
        QMessageBox::warning(
            this,
            "Capture from camera",
            QString::fromStdString(faceResult.error()));
        return;
    }

    const auto faceMatResult =
        services::FaceEnrollmentService::extractReferenceFaceMat(frame, m_detectionConfig);
    if (!faceMatResult.has_value()) {
        QMessageBox::warning(
            this,
            "Capture from camera",
            QString::fromStdString(faceMatResult.error()));
        return;
    }

    const auto filePath = makeCapturedFramePath(cameraId);
    if (filePath.empty() || !cv::imwrite(filePath.string(), faceMatResult.value())) {
        QMessageBox::warning(
            this,
            "Capture from camera",
            "Failed to save captured face crop.");
        return;
    }

    const auto qFilePath = QString::fromStdString(filePath.string());
    const auto matches = m_imagesList->findItems(qFilePath, Qt::MatchExactly);
    if (matches.empty()) {
        m_imagesList->addItem(qFilePath);
    }

    m_capturePreviewLabel->setText({});
    m_capturePreviewLabel->setPixmap(QPixmap::fromImage(faceResult.value()).scaled(
        m_capturePreviewLabel->size(),
        Qt::KeepAspectRatio,
        Qt::SmoothTransformation));
}

int RegisterPersonDialog::selectedCameraId() const {
    if (m_cameraCombo == nullptr || m_cameraCombo->currentIndex() < 0) {
        return -1;
    }

    return m_cameraCombo->currentData().toInt();
}

} // namespace diploma::ui
