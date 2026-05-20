#include "AddSourceDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace diploma::ui {

AddSourceDialog::AddSourceDialog(int suggestedCameraIndex, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle("Add Camera Source");
    resize(520, 280);

    auto* rootLayout = new QVBoxLayout{this};
    rootLayout->setContentsMargins(18, 18, 18, 18);
    rootLayout->setSpacing(14);

    auto* hintLabel = new QLabel{
        "Connect a local USB camera, an HTTP stream or a video file source.",
        this};
    hintLabel->setWordWrap(true);

    auto* formLayout = new QFormLayout{};
    formLayout->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    formLayout->setFormAlignment(Qt::AlignTop);
    formLayout->setHorizontalSpacing(14);
    formLayout->setVerticalSpacing(12);

    m_nameEdit = new QLineEdit{"External Camera", this};
    formLayout->addRow("Display name", m_nameEdit);

    m_typeCombo = new QComboBox{this};
    m_typeCombo->addItem("USB / Local camera", "camera_index");
    m_typeCombo->addItem("HTTP camera", "http");
    m_typeCombo->addItem("Video file", "video_file");
    formLayout->addRow("Source type", m_typeCombo);

    m_valueStack = new QStackedWidget{this};

    auto* cameraPage = new QWidget{m_valueStack};
    auto* cameraLayout = new QFormLayout{cameraPage};
    cameraLayout->setContentsMargins(0, 0, 0, 0);
    m_cameraIndexSpin = new QSpinBox{cameraPage};
    m_cameraIndexSpin->setRange(0, 32);
    m_cameraIndexSpin->setValue(std::max(0, suggestedCameraIndex));
    cameraLayout->addRow("Camera index", m_cameraIndexSpin);
    m_valueStack->addWidget(cameraPage);

    auto* httpPage = new QWidget{m_valueStack};
    auto* httpLayout = new QFormLayout{httpPage};
    httpLayout->setContentsMargins(0, 0, 0, 0);
    m_httpEdit = new QLineEdit{"http://192.168.1.100:8080/video", httpPage};
    httpLayout->addRow("HTTP URL", m_httpEdit);
    m_valueStack->addWidget(httpPage);

    auto* videoPage = new QWidget{m_valueStack};
    auto* videoLayout = new QVBoxLayout{videoPage};
    videoLayout->setContentsMargins(0, 0, 0, 0);
    videoLayout->setSpacing(8);
    m_videoFileEdit = new QLineEdit{videoPage};
    m_browseButton = new QPushButton{"Browse...", videoPage};
    auto* browseRow = new QHBoxLayout{};
    browseRow->setContentsMargins(0, 0, 0, 0);
    browseRow->setSpacing(8);
    browseRow->addWidget(m_videoFileEdit, 1);
    browseRow->addWidget(m_browseButton);
    videoLayout->addLayout(browseRow);
    m_valueStack->addWidget(videoPage);

    formLayout->addRow("Connection", m_valueStack);

    auto* buttonBox =
        new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this};

    rootLayout->addWidget(hintLabel);
    rootLayout->addLayout(formLayout);
    rootLayout->addStretch();
    rootLayout->addWidget(buttonBox);

    connect(m_typeCombo, &QComboBox::currentIndexChanged, this, [this]() { updateMode(); });
    connect(m_browseButton, &QPushButton::clicked, this, &AddSourceDialog::browseVideoFile);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &AddSourceDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &AddSourceDialog::reject);

    updateMode();
}

QString AddSourceDialog::sourceName() const {
    return m_nameEdit->text().trimmed();
}

QString AddSourceDialog::sourceKind() const {
    return m_typeCombo->currentData().toString();
}

QString AddSourceDialog::sourceValue() const {
    const auto kind = sourceKind();
    if (kind == "camera_index") {
        return QString::number(m_cameraIndexSpin->value());
    }
    if (kind == "http") {
        return m_httpEdit->text().trimmed();
    }
    return m_videoFileEdit->text().trimmed();
}

void AddSourceDialog::accept() {
    if (sourceName().isEmpty()) {
        QMessageBox::warning(this, "Invalid source", "Enter a display name for the camera source.");
        return;
    }

    const auto value = sourceValue();
    if (value.isEmpty()) {
        QMessageBox::warning(this, "Invalid source", "Specify the camera connection value.");
        return;
    }

    QDialog::accept();
}

void AddSourceDialog::updateMode() {
    m_valueStack->setCurrentIndex(m_typeCombo->currentIndex());
}

void AddSourceDialog::browseVideoFile() {
    const auto selectedFile = QFileDialog::getOpenFileName(
        this,
        "Select video file",
        QString{},
        "Video Files (*.mp4 *.avi *.mov *.mkv);;All Files (*.*)");

    if (!selectedFile.isEmpty()) {
        m_videoFileEdit->setText(selectedFile);
    }
}

} // namespace diploma::ui
