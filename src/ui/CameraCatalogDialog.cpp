#include "CameraCatalogDialog.h"

#include <QAbstractItemView>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

namespace diploma::ui {
namespace {

QString sourceKindText(diploma::core::SourceKind sourceKind) {
    switch (sourceKind) {
    case diploma::core::SourceKind::CameraIndex:
        return "Local camera";
    case diploma::core::SourceKind::Http:
        return "HTTP stream";
    case diploma::core::SourceKind::VideoFile:
        return "Video file";
    case diploma::core::SourceKind::Rtsp:
        return "Legacy RTSP";
    }

    return "Unknown";
}

QTableWidgetItem* makeCell(const QString& text) {
    auto* item = new QTableWidgetItem{text};
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

QString maskedConnectionText(const diploma::core::VideoSourceConfig& source) {
    if (source.connection.isConfigured()) {
        const auto protocol = source.connection.protocol.empty()
            ? (source.kind == diploma::core::SourceKind::Rtsp ? "rtsp" : "http")
            : source.connection.protocol;

        QString text = QString::fromStdString(protocol) + "://";
        if (!source.connection.username.empty()) {
            text += QString::fromStdString(source.connection.username);
            if (!source.connection.password.empty()) {
                text += ":***";
            }
            text += "@";
        }

        text += QString::fromStdString(source.connection.host);
        if (source.connection.port > 0) {
            text += ":" + QString::number(source.connection.port);
        }

        if (!source.connection.path.empty()) {
            const auto path = QString::fromStdString(source.connection.path);
            text += path.startsWith("/") ? path : "/" + path;
        }

        return text;
    }

    return QString::fromStdString(source.resolvedValue());
}

} // namespace

CameraCatalogDialog::CameraCatalogDialog(QWidget* parent)
    : QDialog(parent) {
    setWindowTitle("Configured Cameras");
    resize(980, 520);

    auto* rootLayout = new QVBoxLayout{this};
    rootLayout->setContentsMargins(18, 18, 18, 18);
    rootLayout->setSpacing(12);

    m_hintLabel = new QLabel{this};
    m_hintLabel->setWordWrap(true);

    m_sourcesTable = new QTableWidget{this};
    m_sourcesTable->setColumnCount(6);
    m_sourcesTable->setHorizontalHeaderLabels({
        "ID",
        "Name",
        "Type",
        "Connection",
        "Enabled",
        "Primary"
    });
    m_sourcesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_sourcesTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_sourcesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_sourcesTable->verticalHeader()->setVisible(false);
    m_sourcesTable->horizontalHeader()->setStretchLastSection(true);
    m_sourcesTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);

    auto* buttonBox = new QDialogButtonBox{QDialogButtonBox::Close, this};

    rootLayout->addWidget(m_hintLabel);
    rootLayout->addWidget(m_sourcesTable, 1);
    rootLayout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
}

void CameraCatalogDialog::setConfig(const core::AppConfig& config, const QString& configPath) {
    m_hintLabel->setText(
        QString("All camera sources are parsed from the config file:\n%1\n\n"
                "Use the field enabled: true/false for each camera, save the YAML file, "
                "then click Reload Config in the main window.")
            .arg(configPath));

    m_sourcesTable->setRowCount(static_cast<int>(config.sources.size()));

    for (int row = 0; row < static_cast<int>(config.sources.size()); ++row) {
        const auto& source = config.sources.at(static_cast<std::size_t>(row));
        m_sourcesTable->setItem(row, 0, makeCell(QString::number(source.id)));
        m_sourcesTable->setItem(row, 1, makeCell(QString::fromStdString(source.name)));
        m_sourcesTable->setItem(row, 2, makeCell(sourceKindText(source.kind)));
        m_sourcesTable->setItem(row, 3, makeCell(maskedConnectionText(source)));
        m_sourcesTable->setItem(row, 4, makeCell(source.enabled ? "Yes" : "No"));
        m_sourcesTable->setItem(
            row,
            5,
            makeCell(source.id == config.ui.primaryCameraId ? "Primary" : ""));
    }

    if (!config.sources.empty()) {
        m_sourcesTable->selectRow(0);
    }
}

} // namespace diploma::ui
