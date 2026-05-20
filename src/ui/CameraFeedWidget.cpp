#include "CameraFeedWidget.h"

#include <QHBoxLayout>
#include <QPixmap>
#include <QSizePolicy>
#include <QStyle>
#include <QVBoxLayout>

namespace diploma::ui {

CameraFeedWidget::CameraFeedWidget(const QString& title, QWidget* parent)
    : QWidget(parent) {
    setObjectName("feedCard");

    m_rootLayout = new QVBoxLayout{this};
    m_rootLayout->setContentsMargins(10, 10, 10, 10);
    m_rootLayout->setSpacing(8);

    auto* headerLayout = new QHBoxLayout{};
    headerLayout->setContentsMargins(0, 0, 0, 0);

    m_titleLabel = new QLabel{title, this};
    m_titleLabel->setObjectName("feedTitle");

    m_statusLabel = new QLabel{"OFFLINE", this};
    m_statusLabel->setObjectName("statusOffline");

    m_promoteButton = new QPushButton{"Make Main", this};
    m_promoteButton->setObjectName("cameraActionButton");
    m_promoteButton->setVisible(false);

    headerLayout->addWidget(m_titleLabel);
    headerLayout->addStretch();
    headerLayout->addWidget(m_promoteButton);
    headerLayout->addWidget(m_statusLabel);

    m_imageLabel = new QLabel{"No signal", this};
    m_imageLabel->setObjectName("feedLabel");
    m_imageLabel->setMinimumHeight(200);
    m_imageLabel->setAlignment(Qt::AlignCenter);
    m_imageLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);

    m_rootLayout->addLayout(headerLayout);
    m_rootLayout->addWidget(m_imageLabel, 1);

    connect(m_promoteButton, &QPushButton::clicked, this, [this]() {
        if (m_cameraId > 0) {
            emit primaryRequested(m_cameraId);
        }
    });
}

void CameraFeedWidget::setCameraId(int cameraId) {
    m_cameraId = cameraId;
}

void CameraFeedWidget::setFrame(const QImage& frame) {
    if (frame.isNull()) {
        clearFrame();
        return;
    }

    m_lastFrame = frame;
    const int minRenderIntervalMs = m_compactMode ? 80 : 33;
    if (!m_lastRenderClock.isValid() || m_lastRenderClock.elapsed() >= minRenderIntervalMs) {
        refreshPixmap();
        m_lastRenderClock.restart();
    }
}

void CameraFeedWidget::clearFrame(const QString& placeholderText) {
    m_lastFrame = {};
    m_lastRenderClock.invalidate();
    m_imageLabel->setPixmap({});
    m_imageLabel->setText(placeholderText);
}

void CameraFeedWidget::setOnline(bool online, const QString& message) {
    m_statusLabel->setText(message);
    m_statusLabel->setObjectName(online ? "statusOnline" : "statusOffline");
    m_statusLabel->style()->unpolish(m_statusLabel);
    m_statusLabel->style()->polish(m_statusLabel);
}

void CameraFeedWidget::setTitle(const QString& title) {
    m_titleLabel->setText(title);
}

void CameraFeedWidget::setPromotable(bool promotable) {
    if (m_promoteButton != nullptr) {
        m_promoteButton->setVisible(promotable);
        m_promoteButton->setEnabled(promotable);
    }
}

void CameraFeedWidget::setCompactMode(bool compact) {
    m_compactMode = compact;
    if (m_rootLayout != nullptr) {
        m_rootLayout->setContentsMargins(compact ? 6 : 10, compact ? 6 : 10, compact ? 6 : 10, compact ? 6 : 10);
        m_rootLayout->setSpacing(compact ? 4 : 8);
    }

    if (m_imageLabel != nullptr) {
        m_imageLabel->setMinimumHeight(compact ? 64 : 200);
    }

    if (m_promoteButton != nullptr) {
        m_promoteButton->setText(compact ? "Main" : "Make Main");
        m_promoteButton->setMaximumWidth(compact ? 68 : 120);
    }

    if (m_statusLabel != nullptr) {
        m_statusLabel->setMaximumWidth(compact ? 170 : 260);
    }
}

QImage CameraFeedWidget::currentFrame() const {
    return m_lastFrame;
}

void CameraFeedWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    refreshPixmap();
}

void CameraFeedWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    QWidget::mouseDoubleClickEvent(event);
    if (event->button() == Qt::LeftButton && m_cameraId > 0 && m_promoteButton->isVisible()) {
        emit primaryRequested(m_cameraId);
    }
}

void CameraFeedWidget::refreshPixmap() {
    if (m_lastFrame.isNull()) {
        m_imageLabel->setPixmap({});
        return;
    }

    const auto pixmap = QPixmap::fromImage(m_lastFrame).scaled(
        m_imageLabel->size(),
        Qt::KeepAspectRatio,
        m_compactMode ? Qt::FastTransformation : Qt::SmoothTransformation);
    m_imageLabel->setText({});
    m_imageLabel->setPixmap(pixmap);
}

} // namespace diploma::ui
