#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QResizeEvent>
#include <QWidget>

class QVBoxLayout;

namespace diploma::ui {

class CameraFeedWidget final : public QWidget {
    Q_OBJECT

public:
    explicit CameraFeedWidget(const QString& title, QWidget* parent = nullptr);

    void setCameraId(int cameraId);
    void setFrame(const QImage& frame);
    void clearFrame(const QString& placeholderText = "No signal");
    void setOnline(bool online, const QString& message);
    void setTitle(const QString& title);
    void setPromotable(bool promotable);
    void setCompactMode(bool compact);
    [[nodiscard]] QImage currentFrame() const;

signals:
    void primaryRequested(int cameraId);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    void refreshPixmap();

    int m_cameraId{0};
    QLabel* m_titleLabel{nullptr};
    QLabel* m_statusLabel{nullptr};
    QLabel* m_imageLabel{nullptr};
    QPushButton* m_promoteButton{nullptr};
    QVBoxLayout* m_rootLayout{nullptr};
    QImage m_lastFrame;
    QElapsedTimer m_lastRenderClock;
    bool m_compactMode{false};
};

} // namespace diploma::ui
