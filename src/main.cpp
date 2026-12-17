#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"
#include "core/version/AppInfo.h"
#include "platform/windows/GdiScreenCapturer.h"
#include "platform/windows/SingleInstanceGuard.h"
#include "platform/windows/WinClipboardService.h"
#include "platform/windows/WinHotkeyManager.h"
#include "platform/windows/WinPinWindowHelper.h"
#include "platform/windows/WinWindowDetector.h"
#include "ui/CaptureController.h"
#include "ui/HotkeyCoordinator.h"
#include "ui/PinManager.h"
#include "ui/TrayController.h"

#include <QApplication>
#include <QMessageBox>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QtLogging>

#include <filesystem>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QString::fromUtf8(
        aidiediepaste::core::kAppName.data(),
        static_cast<qsizetype>(aidiediepaste::core::kAppName.size())));
    app.setApplicationVersion(QString::fromUtf8(
        aidiediepaste::core::kAppVersion.data(),
        static_cast<qsizetype>(aidiediepaste::core::kAppVersion.size())));
    app.setQuitOnLastWindowClosed(false);

    aidiediepaste::platform::SingleInstanceGuard instanceGuard(
        L"Local\\Aidiediepaste_SingleInstance_V1");
    if (!instanceGuard.isPrimaryInstance()) {
        return 0;
    }

    const std::filesystem::path exeDir(
        QCoreApplication::applicationDirPath().toStdWString());
    const std::filesystem::path fallbackAppDir(
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
            .toStdWString());

    auto configLocation =
        aidiediepaste::core::resolveConfigLocation(exeDir, fallbackAppDir);
    if (configLocation.usingFallback) {
        qWarning().noquote()
            << "Portable config folder is not writable; falling back to"
            << QString::fromStdWString(configLocation.settingsFile.wstring())
            << "(" << QString::fromStdString(configLocation.fallbackReason) << ")";
    }

    aidiediepaste::core::AppSettings settings(std::move(configLocation));
    aidiediepaste::platform::WinHotkeyManager hotkeyManager;
    aidiediepaste::platform::GdiScreenCapturer screenCapturer;
    aidiediepaste::platform::WinWindowDetector windowDetector;
    aidiediepaste::platform::WinClipboardService clipboardService;
    aidiediepaste::platform::WinPinWindowHelper pinWindowHelper;

    aidiediepaste::ui::CaptureController captureController(
        settings, screenCapturer, windowDetector, clipboardService);
    aidiediepaste::ui::PinManager pinManager(settings, clipboardService, pinWindowHelper);

    aidiediepaste::ui::HotkeyCoordinator hotkeyCoordinator(
        settings,
        hotkeyManager,
        [&captureController](aidiediepaste::platform::IHotkeyManager::TriggerTimePoint t0) {
            captureController.startCaptureFromHotkey(t0);
        },
        [&pinManager](aidiediepaste::platform::IHotkeyManager::TriggerTimePoint /*t0*/) {
            pinManager.pinFromClipboard();
        },
        [&pinManager](aidiediepaste::platform::IHotkeyManager::TriggerTimePoint /*t0*/) {
            pinManager.toggleAllPinsVisibility();
        });

    aidiediepaste::ui::TrayController trayController(
        settings,
        hotkeyCoordinator,
        [&captureController]() { return captureController.isSessionActive(); });

    const QString startupHotkeyWarnings = hotkeyCoordinator.registerStartupHotkeys();

    QObject::connect(&hotkeyCoordinator,
                     &aidiediepaste::ui::HotkeyCoordinator::activeHotkeysChanged,
                     &trayController,
                     &aidiediepaste::ui::TrayController::setActiveHotkeys);

    QObject::connect(&trayController,
                     &aidiediepaste::ui::TrayController::captureRequested,
                     &captureController,
                     &aidiediepaste::ui::CaptureController::startCaptureFromTrayMenu);
    QObject::connect(&trayController,
                     &aidiediepaste::ui::TrayController::pinClipboardRequested,
                     &pinManager,
                     &aidiediepaste::ui::PinManager::pinFromClipboard);
    QObject::connect(&trayController,
                     &aidiediepaste::ui::TrayController::togglePinsRequested,
                     &pinManager,
                     &aidiediepaste::ui::PinManager::toggleAllPinsVisibility);
    QObject::connect(&trayController,
                     &aidiediepaste::ui::TrayController::closeAllPinsRequested,
                     &pinManager,
                     &aidiediepaste::ui::PinManager::closeAllPins);

    QObject::connect(&captureController,
                     &aidiediepaste::ui::CaptureController::pinImageReady,
                     &pinManager,
                     &aidiediepaste::ui::PinManager::pinFromCapture);
    QObject::connect(&captureController,
                     &aidiediepaste::ui::CaptureController::statusNotification,
                     &trayController,
                     &aidiediepaste::ui::TrayController::showNotification);
    QObject::connect(&pinManager,
                     &aidiediepaste::ui::PinManager::statusNotification,
                     &trayController,
                     &aidiediepaste::ui::TrayController::showNotification);
    QObject::connect(&pinManager,
                     &aidiediepaste::ui::PinManager::pinStateChanged,
                     &trayController,
                     &aidiediepaste::ui::TrayController::setPinState);

    QObject::connect(&app, &QCoreApplication::aboutToQuit, [&]() {
        hotkeyManager.unregisterAll();
        captureController.endSession();
        pinManager.closeAllPins();
        // Wait for any in-flight async PNG/JPEG saves from CaptureController or PinWindow.
        QThreadPool::globalInstance()->waitForDone();
    });

    if (!trayController.initialize(hotkeyCoordinator.activeBindings())) {
        hotkeyManager.unregisterAll();
        QMessageBox::critical(
            nullptr,
            QStringLiteral("Aidiediepaste"),
            QStringLiteral("System tray is not available on this desktop session."));
        return 1;
    }

    if (!startupHotkeyWarnings.isEmpty()) {
        QTimer::singleShot(500, &trayController, [&trayController, startupHotkeyWarnings]() {
            trayController.showNotification(
                QStringLiteral("Aidiediepaste — Hotkey Notice"),
                startupHotkeyWarnings,
                true);
        });
    }

    return app.exec();
}
