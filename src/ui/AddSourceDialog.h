#pragma once

#include <QDialog>

class QComboBox;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;

namespace diploma::ui {

class AddSourceDialog final : public QDialog {
    Q_OBJECT

public:
    explicit AddSourceDialog(int suggestedCameraIndex, QWidget* parent = nullptr);

    QString sourceName() const;
    QString sourceKind() const;
    QString sourceValue() const;

protected:
    void accept() override;

private:
    void updateMode();
    void browseVideoFile();

    QLineEdit* m_nameEdit{nullptr};
    QComboBox* m_typeCombo{nullptr};
    QStackedWidget* m_valueStack{nullptr};
    QSpinBox* m_cameraIndexSpin{nullptr};
    QLineEdit* m_httpEdit{nullptr};
    QLineEdit* m_videoFileEdit{nullptr};
    QPushButton* m_browseButton{nullptr};
};

} // namespace diploma::ui
