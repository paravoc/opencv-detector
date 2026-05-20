#pragma once

#include "../core/AppConfig.h"

#include <QDialog>
#include <QImage>
#include <QStringList>

#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;

namespace diploma::ui {

class RegisterPersonDialog final : public QDialog {
    Q_OBJECT

public:
    using CameraSnapshotProvider = std::function<QImage(int)>;

    explicit RegisterPersonDialog(QWidget* parent = nullptr);

    void setDetectionConfig(const diploma::core::DetectionConfig& detectionConfig);
    void setCameraSources(
        const std::vector<diploma::core::VideoSourceConfig>& sources,
        int preferredCameraId);
    void setCameraSnapshotProvider(CameraSnapshotProvider provider);

    QString fullName() const;
    QString department() const;
    QString role() const;
    QString accessLevel() const;
    QString cardId() const;
    QStringList imagePaths() const;

protected:
    void accept() override;

private:
    void selectImages();
    void removeSelectedImage();
    void refreshCameraPreview();
    void captureFromCamera();
    int selectedCameraId() const;

    QLineEdit* m_fullNameEdit{nullptr};
    QLineEdit* m_departmentEdit{nullptr};
    QLineEdit* m_roleEdit{nullptr};
    QLineEdit* m_accessLevelEdit{nullptr};
    QLineEdit* m_cardIdEdit{nullptr};
    QComboBox* m_cameraCombo{nullptr};
    QLabel* m_capturePreviewLabel{nullptr};
    QListWidget* m_imagesList{nullptr};
    diploma::core::DetectionConfig m_detectionConfig;
    CameraSnapshotProvider m_cameraSnapshotProvider;
};

} // namespace diploma::ui
