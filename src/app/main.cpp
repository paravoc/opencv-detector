#include "Application.h"
#include "Paths.h"
#include "../core/RecognitionEvent.h"
#include "../ui/LoadingDialog.h"

#include <QApplication>
#include <QFile>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include <string>

namespace {

int runEmergencyWindow(QApplication& qtApplication, const QString& message) {
    auto* window = new QWidget{};
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setWindowTitle("SecureVision - Emergency Startup");
    window->resize(760, 420);

    auto* rootLayout = new QVBoxLayout{window};
    rootLayout->setContentsMargins(28, 28, 28, 28);
    rootLayout->setSpacing(18);

    auto* card = new QFrame{window};
    card->setObjectName("card");
    auto* cardLayout = new QVBoxLayout{card};
    cardLayout->setContentsMargins(22, 22, 22, 22);
    cardLayout->setSpacing(10);

    auto* title = new QLabel{"Emergency safe mode", card};
    title->setObjectName("windowTitle");

    auto* subtitle = new QLabel{
        "The main dashboard could not be created, but the GUI is still alive so the error is visible.",
        card};
    subtitle->setObjectName("windowSubtitle");
    subtitle->setWordWrap(true);

    auto* body = new QLabel{message, card};
    body->setWordWrap(true);
    body->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto* closeButton = new QPushButton{"Close", card};
    QObject::connect(closeButton, &QPushButton::clicked, window, &QWidget::close);

    cardLayout->addWidget(title);
    cardLayout->addWidget(subtitle);
    cardLayout->addWidget(body, 1);
    cardLayout->addWidget(closeButton, 0, Qt::AlignRight);

    rootLayout->addWidget(card);
    window->show();
    return qtApplication.exec();
}

} // namespace

int main(int argc, char* argv[]) {
    QApplication qtApplication(argc, argv);
    QApplication::setStyle("Fusion");
    qRegisterMetaType<diploma::core::RecognitionEvent>("diploma::core::RecognitionEvent");

    QFile styleFile(QString::fromStdString(diploma::app::Paths::stylePath().string()));
    if (styleFile.open(QIODevice::ReadOnly)) {
        qtApplication.setStyleSheet(QString::fromUtf8(styleFile.readAll()));
    }

    diploma::ui::LoadingDialog loadingScreen{
        "VISO",
        "Система видеонаблюдения"};
    loadingScreen.setWindowModality(Qt::ApplicationModal);
    loadingScreen.show();
    loadingScreen.setProgress(1, "Инициализация приложения...");

    diploma::app::Application application;
    application.setStartupProgressCallback(
        [&loadingScreen](int percent, const std::string& message) {
            loadingScreen.setProgress(percent, QString::fromStdString(message));
        });

    try {
        const auto initializeResult = application.initialize();
        if (!initializeResult.has_value()) {
            loadingScreen.close();
            return runEmergencyWindow(
                qtApplication,
                QString::fromStdString(initializeResult.error()));
        }

        application.start();
        loadingScreen.setProgress(100, "Открытие панели мониторинга...");
        loadingScreen.close();
        const int exitCode = qtApplication.exec();
        application.shutdown();
        return exitCode;
    } catch (const std::exception& exception) {
        application.shutdown();
        loadingScreen.close();
        return runEmergencyWindow(
            qtApplication,
            QString::fromStdString("Unhandled startup exception: " + std::string{exception.what()}));
    } catch (...) {
        application.shutdown();
        loadingScreen.close();
        return runEmergencyWindow(
            qtApplication,
            "Unhandled startup exception: unknown error");
    }
}
