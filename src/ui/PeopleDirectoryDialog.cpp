#include "PeopleDirectoryDialog.h"

#include <QAbstractItemView>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

namespace diploma::ui {
namespace {

QTableWidgetItem* makeCell(const QString& text) {
    auto* item = new QTableWidgetItem{text};
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

QStringList toQStringList(const std::vector<std::filesystem::path>& paths) {
    QStringList values;
    for (const auto& path : paths) {
        values.push_back(QString::fromStdString(path.string()));
    }
    return values;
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

void setPreviewImage(QLabel* label, const QString& path) {
    if (label == nullptr) {
        return;
    }

    const auto previewImage = loadImageWithOpenCvFallback(path);
    if (previewImage.isNull()) {
        label->setText("No preview");
        label->setPixmap({});
        return;
    }

    label->setText({});
    label->setPixmap(QPixmap::fromImage(previewImage).scaled(
        QSize{260, 320},
        Qt::KeepAspectRatio,
        Qt::SmoothTransformation));
}

} // namespace

PeopleDirectoryDialog::PeopleDirectoryDialog(QWidget* parent)
    : QDialog(parent) {
    setWindowTitle("People Directory");
    resize(1120, 620);

    auto* rootLayout = new QVBoxLayout{this};
    rootLayout->setContentsMargins(18, 18, 18, 18);
    rootLayout->setSpacing(12);

    auto* hintLabel = new QLabel{
        "Registered people are read from the watchlist directory and shown here for operator review.",
        this};
    hintLabel->setWordWrap(true);

    auto* contentLayout = new QHBoxLayout{};
    contentLayout->setSpacing(14);

    m_peopleTable = new QTableWidget{this};
    m_peopleTable->setColumnCount(5);
    m_peopleTable->setHorizontalHeaderLabels({
        "Full name",
        "Department",
        "Role",
        "Access",
        "Card ID"
    });
    m_peopleTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_peopleTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_peopleTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_peopleTable->verticalHeader()->setVisible(false);
    m_peopleTable->horizontalHeader()->setStretchLastSection(true);
    m_peopleTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);

    auto* sidePanel = new QVBoxLayout{};
    sidePanel->setSpacing(10);

    m_previewLabel = new QLabel{"No preview", this};
    m_previewLabel->setMinimumSize(260, 320);
    m_previewLabel->setMaximumSize(260, 320);
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setObjectName("feedLabel");

    auto* photosLabel = new QLabel{"Reference photos", this};
    photosLabel->setObjectName("sectionLabel");

    m_photosList = new QListWidget{this};
    m_photosList->setViewMode(QListView::IconMode);
    m_photosList->setMovement(QListView::Static);
    m_photosList->setResizeMode(QListView::Adjust);
    m_photosList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_photosList->setIconSize(QSize{88, 88});
    m_photosList->setSpacing(8);
    m_photosList->setFixedHeight(150);

    m_detailsLabel = new QLabel{"Select a person to inspect metadata.", this};
    m_detailsLabel->setWordWrap(true);

    sidePanel->addWidget(m_previewLabel, 0, Qt::AlignTop);
    sidePanel->addWidget(photosLabel);
    sidePanel->addWidget(m_photosList);
    sidePanel->addWidget(m_detailsLabel, 1);

    contentLayout->addWidget(m_peopleTable, 1);
    contentLayout->addLayout(sidePanel);

    auto* buttonBox = new QDialogButtonBox{QDialogButtonBox::Close, this};
    auto* deleteButton =
        buttonBox->addButton("Delete person", QDialogButtonBox::DestructiveRole);

    rootLayout->addWidget(hintLabel);
    rootLayout->addLayout(contentLayout, 1);
    rootLayout->addWidget(buttonBox);

    connect(
        buttonBox,
        &QDialogButtonBox::rejected,
        this,
        &QDialog::reject);
    connect(
        buttonBox,
        &QDialogButtonBox::accepted,
        this,
        &QDialog::accept);
    connect(
        deleteButton,
        &QPushButton::clicked,
        this,
        &PeopleDirectoryDialog::requestDeleteSelectedProfile);
    connect(
        m_peopleTable,
        &QTableWidget::itemSelectionChanged,
        this,
        &PeopleDirectoryDialog::updateSelection);
    connect(
        m_photosList,
        &QListWidget::itemSelectionChanged,
        this,
        &PeopleDirectoryDialog::updatePreviewFromSelectedPhoto);
}

void PeopleDirectoryDialog::setProfiles(const std::vector<core::FaceProfile>& profiles) {
    m_peopleTable->clearContents();
    m_peopleTable->setRowCount(static_cast<int>(profiles.size()));

    for (int row = 0; row < static_cast<int>(profiles.size()); ++row) {
        const auto& profile = profiles.at(static_cast<std::size_t>(row));
        auto* nameItem = makeCell(QString::fromStdString(profile.fullName));
        nameItem->setData(Qt::UserRole, QString::fromStdString(profile.previewImagePath.string()));
        nameItem->setData(
            Qt::UserRole + 1,
            QString("Department: %1\nRole: %2\nAccess: %3\nCard ID: %4")
                .arg(QString::fromStdString(profile.department))
                .arg(QString::fromStdString(profile.role))
                .arg(QString::fromStdString(profile.accessLevel))
                .arg(QString::fromStdString(profile.cardId)));
        nameItem->setData(
            Qt::UserRole + 2,
            QString::fromStdString(profile.profileDirectory.string()));
        nameItem->setData(
            Qt::UserRole + 3,
            toQStringList(profile.referenceImagePaths));

        m_peopleTable->setItem(row, 0, nameItem);
        m_peopleTable->setItem(row, 1, makeCell(QString::fromStdString(profile.department)));
        m_peopleTable->setItem(row, 2, makeCell(QString::fromStdString(profile.role)));
        m_peopleTable->setItem(row, 3, makeCell(QString::fromStdString(profile.accessLevel)));
        m_peopleTable->setItem(row, 4, makeCell(QString::fromStdString(profile.cardId)));
    }

    if (!profiles.empty()) {
        m_peopleTable->selectRow(0);
        updateSelection();
    } else {
        m_previewLabel->setText("No profiles");
        m_previewLabel->setPixmap({});
        m_detailsLabel->setText("The watchlist directory does not contain registered people yet.");
    }
}

void PeopleDirectoryDialog::updateSelection() {
    const auto* nameItem = selectedNameItem();
    if (nameItem == nullptr) {
        m_previewLabel->setText("No preview");
        m_previewLabel->setPixmap({});
        m_photosList->clear();
        m_detailsLabel->setText("Select a person to inspect metadata.");
        return;
    }

    const auto previewPath = nameItem->data(Qt::UserRole).toString();
    const auto details = nameItem->data(Qt::UserRole + 1).toString();
    const auto photoPaths = nameItem->data(Qt::UserRole + 3).toStringList();

    {
        const QSignalBlocker blocker{m_photosList};
        m_photosList->clear();
        for (int index = 0; index < photoPaths.size(); ++index) {
            const auto& photoPath = photoPaths.at(index);
            auto* item = new QListWidgetItem{
                QIcon{QPixmap::fromImage(loadImageWithOpenCvFallback(photoPath)).scaled(
                    QSize{88, 88},
                    Qt::KeepAspectRatio,
                    Qt::SmoothTransformation)},
                QString("Photo %1").arg(index + 1)};
            item->setData(Qt::UserRole, photoPath);
            m_photosList->addItem(item);
        }

        if (m_photosList->count() > 0) {
            m_photosList->setCurrentRow(0);
        }
    }

    const auto selectedPreviewPath =
        m_photosList->currentItem() != nullptr
            ? m_photosList->currentItem()->data(Qt::UserRole).toString()
            : previewPath;
    setPreviewImage(m_previewLabel, selectedPreviewPath);

    m_detailsLabel->setText(
        QString("Name: %1\n%2\nReference photos: %3")
            .arg(nameItem->text())
            .arg(details)
            .arg(photoPaths.size()));
}

void PeopleDirectoryDialog::updatePreviewFromSelectedPhoto() {
    const auto* item = m_photosList != nullptr ? m_photosList->currentItem() : nullptr;
    if (item == nullptr) {
        return;
    }

    setPreviewImage(m_previewLabel, item->data(Qt::UserRole).toString());
}

void PeopleDirectoryDialog::requestDeleteSelectedProfile() {
    const auto* nameItem = selectedNameItem();
    if (nameItem == nullptr) {
        return;
    }

    emit deleteRequested(
        nameItem->text(),
        nameItem->data(Qt::UserRole + 2).toString());
    accept();
}

QTableWidgetItem* PeopleDirectoryDialog::selectedNameItem() const {
    if (m_peopleTable == nullptr) {
        return nullptr;
    }

    const int row = m_peopleTable->currentRow();
    if (row < 0) {
        return nullptr;
    }

    return m_peopleTable->item(row, 0);
}

} // namespace diploma::ui
