#pragma once

#include "../core/FaceProfile.h"

#include <QDialog>

#include <vector>

class QLabel;
class QListWidget;
class QTableWidget;
class QTableWidgetItem;

namespace diploma::ui {

class PeopleDirectoryDialog final : public QDialog {
    Q_OBJECT

public:
    explicit PeopleDirectoryDialog(QWidget* parent = nullptr);

    void setProfiles(const std::vector<core::FaceProfile>& profiles);

signals:
    void deleteRequested(const QString& fullName, const QString& profileDirectory);

private:
    void updateSelection();
    void updatePreviewFromSelectedPhoto();
    void requestDeleteSelectedProfile();
    QTableWidgetItem* selectedNameItem() const;

    QTableWidget* m_peopleTable{nullptr};
    QLabel* m_previewLabel{nullptr};
    QListWidget* m_photosList{nullptr};
    QLabel* m_detailsLabel{nullptr};
};

} // namespace diploma::ui
