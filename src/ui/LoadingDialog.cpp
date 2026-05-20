#include "LoadingDialog.h"

#include <QApplication>
#include <QEventLoop>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

namespace diploma::ui {

LoadingDialog::LoadingDialog(
    const QString& title,
    const QString& subtitle,
    QWidget* parent)
    : QDialog(parent) {
    setObjectName("loadingDialog");
    setWindowTitle(title);
    setModal(parent != nullptr);
    setWindowFlag(Qt::FramelessWindowHint, true);
    setAttribute(Qt::WA_DeleteOnClose, false);
    resize(parent == nullptr ? QSize{1280, 720} : QSize{760, 460});

    auto* rootLayout = new QVBoxLayout{this};
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    auto* background = new QFrame{this};
    background->setObjectName("loadingBackground");
    auto* backgroundLayout = new QVBoxLayout{background};
    backgroundLayout->setContentsMargins(42, 40, 42, 34);
    backgroundLayout->setSpacing(20);

    backgroundLayout->addStretch(2);

    auto* logo = new QLabel{"SV", background};
    logo->setObjectName("loadingLogo");
    logo->setAlignment(Qt::AlignCenter);

    auto* titleLabel = new QLabel{title, background};
    titleLabel->setObjectName("loadingTitle");
    titleLabel->setAlignment(Qt::AlignCenter);

    auto* subtitleLabel = new QLabel{subtitle, background};
    subtitleLabel->setObjectName("loadingSubtitle");
    subtitleLabel->setAlignment(Qt::AlignCenter);

    m_statusLabel = new QLabel{"Подготовка запуска...", background};
    m_statusLabel->setObjectName("loadingStatus");
    m_statusLabel->setAlignment(Qt::AlignCenter);

    auto* progressLayout = new QHBoxLayout{};
    progressLayout->setContentsMargins(0, 0, 0, 0);
    progressLayout->setSpacing(14);

    m_progressBar = new QProgressBar{background};
    m_progressBar->setObjectName("loadingProgress");
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setTextVisible(false);
    m_progressBar->setFixedWidth(parent == nullptr ? 520 : 420);

    m_percentLabel = new QLabel{"0%", background};
    m_percentLabel->setObjectName("loadingPercent");
    m_percentLabel->setMinimumWidth(52);

    progressLayout->addStretch();
    progressLayout->addWidget(m_progressBar);
    progressLayout->addWidget(m_percentLabel);
    progressLayout->addStretch();

    auto* dots = new QLabel{"●   ●   ●", background};
    dots->setObjectName("loadingDots");
    dots->setAlignment(Qt::AlignCenter);

    backgroundLayout->addWidget(logo);
    backgroundLayout->addWidget(titleLabel);
    backgroundLayout->addWidget(subtitleLabel);
    backgroundLayout->addSpacing(18);
    backgroundLayout->addWidget(m_statusLabel);
    backgroundLayout->addLayout(progressLayout);
    backgroundLayout->addWidget(dots);
    backgroundLayout->addStretch(1);

    auto* featureLayout = new QHBoxLayout{};
    featureLayout->setContentsMargins(120, 0, 120, 0);
    featureLayout->setSpacing(24);

    const std::vector<std::pair<QString, QString>> features{
        {"Безопасность", "Контроль доступа и лиц"},
        {"Мониторинг", "Потоки камер в реальном времени"},
        {"Надёжность", "Безопасный запуск при ошибках"},
        {"Аналитика", "Журнал событий и распознаваний"},
    };

    for (const auto& [name, description] : features) {
        auto* feature = new QFrame{background};
        feature->setObjectName("loadingFeature");
        auto* featureTextLayout = new QVBoxLayout{feature};
        featureTextLayout->setContentsMargins(14, 12, 14, 12);
        featureTextLayout->setSpacing(5);

        auto* nameLabel = new QLabel{name, feature};
        nameLabel->setObjectName("loadingFeatureTitle");
        nameLabel->setAlignment(Qt::AlignCenter);

        auto* descriptionLabel = new QLabel{description, feature};
        descriptionLabel->setObjectName("loadingFeatureText");
        descriptionLabel->setAlignment(Qt::AlignCenter);
        descriptionLabel->setWordWrap(true);

        featureTextLayout->addWidget(nameLabel);
        featureTextLayout->addWidget(descriptionLabel);
        featureLayout->addWidget(feature, 1);
    }

    backgroundLayout->addLayout(featureLayout);

    auto* versionLabel = new QLabel{"Версия 2.1.0", background};
    versionLabel->setObjectName("loadingVersion");
    backgroundLayout->addWidget(versionLabel, 0, Qt::AlignLeft);

    rootLayout->addWidget(background);
}

void LoadingDialog::setProgress(int percent, const QString& message) {
    const int normalizedPercent = std::clamp(percent, 0, 100);
    if (m_statusLabel != nullptr) {
        m_statusLabel->setText(message);
    }
    if (m_progressBar != nullptr) {
        m_progressBar->setValue(normalizedPercent);
    }
    if (m_percentLabel != nullptr) {
        m_percentLabel->setText(QString("%1%").arg(normalizedPercent));
    }

    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
}

} // namespace diploma::ui
