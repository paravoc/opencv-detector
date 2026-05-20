#pragma once

#include "../core/AppConfig.h"

#include <QDialog>

class QLabel;
class QTableWidget;

namespace diploma::ui {

class CameraCatalogDialog final : public QDialog {
    Q_OBJECT

public:
    explicit CameraCatalogDialog(QWidget* parent = nullptr);

    void setConfig(const core::AppConfig& config, const QString& configPath);

private:
    QLabel* m_hintLabel{nullptr};
    QTableWidget* m_sourcesTable{nullptr};
};

} // namespace diploma::ui
