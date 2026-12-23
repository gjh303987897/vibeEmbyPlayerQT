#include "app/TrayController.h"
#include "app/ThemeSnapshotController.h"
#include "app/WindowAppearanceController.h"
#include "player/MpvVideoItem.h"
#include "utils/AppLogger.h"
#include "utils/ErrorPresentation.h"
#include "viewmodels/AppViewModel.h"
#ifdef Q_OS_MACOS
#include "app/MacMediaControls.h"
#endif

#include <QApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickWindow>
#include <QQuickStyle>
#include <QTimer>
#include <QUrl>
#include <QWindow>

namespace {
QIcon applicationIcon()
{
    return QIcon(QStringLiteral(":/app/icons/vesper/vesper.png"));
}

void applyApplicationIcon(TrayController& trayController)
{
    const auto icon = applicationIcon();
    if (icon.isNull()) {
        AppLogger::warning(QStringLiteral("app"), QStringLiteral("Application icon resource is missing"));
        return;
    }

    trayController.setIcon(icon);
#ifndef Q_OS_MACOS
    QApplication::setWindowIcon(icon);
    for (auto* window : QGuiApplication::topLevelWindows()) {
        if (window) {
            window->setIcon(icon);
        }
    }
#endif
}
}

int main(int argc, char* argv[])
{
    AppLogger::setSanitizer([](const QString& message) { return ErrorPresentation::sanitizeDetails(message); });
    QApplication app(argc, argv);
    // Preserve the existing settings, credentials and data paths across the rename.
    QApplication::setApplicationName(QStringLiteral("vibePlayerQT"));
    QApplication::setApplicationDisplayName(QStringLiteral("Vesper"));
    QApplication::setApplicationVersion(QStringLiteral(VIBEPLAYER_VERSION));
    QApplication::setOrganizationName(QStringLiteral("vibePlayerQT"));
    QApplication::setQuitOnLastWindowClosed(true);

    QQuickStyle::setStyle(QStringLiteral("Fusion"));

    AppViewModel appViewModel;
    TrayController trayController;
    WindowAppearanceController windowAppearanceController;
    ThemeSnapshotController themeSnapshot;
    applyApplicationIcon(trayController);
    trayController.setMinimizeToTray(appViewModel.minimizeToTray());
#ifdef Q_OS_WIN
    trayController.attachWindowsMenu(appViewModel);
#endif

    QObject::connect(&appViewModel, &AppViewModel::minimizeToTrayChanged, &trayController, [&]() {
        trayController.setMinimizeToTray(appViewModel.minimizeToTray());
    });
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("appViewModel"), &appViewModel);
    engine.rootContext()->setContextProperty(QStringLiteral("trayController"), &trayController);
    engine.rootContext()->setContextProperty(QStringLiteral("windowAppearanceController"), &windowAppearanceController);
    engine.rootContext()->setContextProperty(QStringLiteral("themeSnapshotController"), &themeSnapshot);

    QObject::connect(&engine, &QQmlApplicationEngine::warnings, &app, [](const QList<QQmlError>& warnings) {
        for (const auto& warning : warnings) {
            AppLogger::warning(QStringLiteral("qml"), warning.toString());
        }
    });
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, []() {
        AppLogger::warning(QStringLiteral("qml"), QStringLiteral("QML root object creation failed"));
        QCoreApplication::exit(-1);
    }, Qt::QueuedConnection);

    engine.loadFromModule(QStringLiteral("VibePlayer"), QStringLiteral("Main"));
    if (auto* root = engine.rootObjects().value(0)) {
        auto* player = root->findChild<MpvVideoItem*>();
#ifdef Q_OS_MACOS
        if (player) {
            attachMacMediaControls(*player, appViewModel);
        }
        trayController.attachMacMenu(appViewModel, player);
#else
        if (player) trayController.attachPlayback(appViewModel, *player);
#endif
    }
    applyApplicationIcon(trayController);
    QTimer::singleShot(0, &app, [&trayController]() {
        applyApplicationIcon(trayController);
    });
    const auto testVideo = qEnvironmentVariable("VIBEPLAYER_TEST_VIDEO");
    if (!testVideo.isEmpty()) {
        QTimer::singleShot(300, &appViewModel, [&appViewModel, testVideo]() {
            appViewModel.openLocalPlaybackForVerification(QUrl::fromLocalFile(testVideo));
        });
    }
    return app.exec();
}
