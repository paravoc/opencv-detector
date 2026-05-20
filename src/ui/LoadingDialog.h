#pragma once

#include <QDialog>

class QLabel;
class QProgressBar;

namespace diploma::ui {

class LoadingDialog final : public QDialog {
    Q_OBJECT

public:
    explicit LoadingDialog(
        const QString& title,
        const QString& subtitle,
        QWidget* parent = nullptr);

    void setProgress(int percent, const QString& message);

private:
    QLabel* m_statusLabel{nullptr};
    QLabel* m_percentLabel{nullptr};
    QProgressBar* m_progressBar{nullptr};
};

} // namespace diploma::ui
