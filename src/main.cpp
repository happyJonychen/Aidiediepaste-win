#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"
#include "core/version/AppInfo.h"
#include "platform/windows/GdiScreenCapturer.h"
#include "platform/windows/PortableUpdateApplier.h"
#include "platform/windows/SingleInstanceGuard.h"
#include "platform/windows/WinClipboardService.h"
#include "platform/windows/WinHotkeyManager.h"
#include "platform/windows/HybridOcrService.h"
#include "platform/windows/WinPinWindowHelper.h"
#include "platform/windows/WinScrollHelper.h"
#include "platform/windows/WinSecretProtector.h"
#include "platform/windows/WinStartupManager.h"
#include "platform/windows/WinSubElementDetector.h"
#include "platform/windows/WinTranslationService.h"
#include "platform/windows/WinUpdateService.h"
#include "platform/windows/WinWindowDetector.h"
#include "ui/AppIcon.h"
#include "ui/CaptureController.h"
#include "ui/ClipboardFileHelper.h"
#include "ui/DelayedCaptureController.h"
#include "ui/HotkeyCoordinator.h"
#include "ui/LocalizationManager.h"
#include "ui/OcrResultDialog.h"
#include "ui/PinManager.h"
#include "ui/ScrollCaptureController.h"
#include "ui/ScrollPreviewDialog.h"
#include "ui/TrayController.h"

#include <QApplication>
#include <QMessageBox>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QtLogging>

#include <filesystem>

int main(int argc, char* argv[]) {
    // Pure Win32/C++20 self-update applier mode runs BEFORE QApplication and SingleInstanceGuard
    // (lossless UTF-16 GetCommandLineW parsing, zero GUI/tray/config interference).
    if (const auto cliExitCode = aidiediepaste::platform::tryRunApplyUpdateCliMode();
        cliExitCode.has_value()) {
        return *cliExitCode;
    }

    const aidiediepaste::platform::PostUpdateLaunchInfo postUpdateInfo =
        aidiediepaste::platform::parsePostUpdateCliFlags();

    QApplication app(argc, argv);
    app.setApplicationName(QString::fromUtf8(
        aidiediepaste::core::kAppName.data(),
        static_cast<qsizetype>(aidiediepaste::core::kAppName.size())));
    app.setApplicationVersion(QString::fromUtf8(
        aidiediepaste::core::kAppVersion.data(),
        static_cast<qsizetype>(aidiediepaste::core::kAppVersion.size())));
    app.setQuitOnLastWindowClosed(false);
    app.setWindowIcon(aidiediepaste::ui::createAppIcon());

    aidiediepaste::platform::SingleInstanceGuard instanceGuard(
        L"Local\\Aidiediepaste_SingleInstance_V1");
    if (!instanceGuard.isPrimaryInstance()) {
        return 0;
    }

    const std::filesystem::path exeDir =
        std::filesystem::path(QCoreApplication::applicationDirPath().toStdWString())
            .make_preferred();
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
    aidiediepaste::ui::LocalizationManager localization(settings);
    aidiediepaste::platform::WinHotkeyManager hotkeyManager;
    aidiediepaste::platform::GdiScreenCapturer screenCapturer;
    aidiediepaste::platform::WinWindowDetector windowDetector;
    aidiediepaste::platform::WinSubElementDetector subElementDetector;
    aidiediepaste::platform::WinClipboardService clipboardService;
    aidiediepaste::platform::WinPinWindowHelper pinWindowHelper;
    aidiediepaste::platform::WinScrollHelper scrollHelper;
    aidiediepaste::platform::WinStartupManager startupManager;
    aidiediepaste::platform::HybridOcrService ocrService;
    aidiediepaste::platform::WinSecretProtector secretProtector;
    aidiediepaste::platform::WinTranslationService translationService;
    aidiediepaste::platform::WinUpdateService updateService;

    aidiediepaste::ui::CaptureController captureController(
        settings,
        localization,
        screenCapturer,
        windowDetector,
        subElementDetector,
        clipboardService,
        pinWindowHelper,
        ocrService,
        secretProtector,
        translationService);
    aidiediepaste::ui::ScrollCaptureController scrollController(
        localization, screenCapturer, scrollHelper);
    aidiediepaste::ui::DelayedCaptureController delayedCaptureController(
        localization, scrollHelper, [&captureController, &scrollController]() {
            return captureController.isSessionActive() || scrollController.isActive();
        });
    aidiediepaste::ui::ScrollPreviewDialog scrollPreviewDialog(
        settings, localization, clipboardService);
    aidiediepaste::ui::PinManager pinManager(
        settings, localization, clipboardService, pinWindowHelper);
    aidiediepaste::ui::OcrResultDialog ocrDialog(
        settings, localization, ocrService, secretProtector, translationService, clipboardService);

    aidiediepaste::ui::HotkeyCoordinator hotkeyCoordinator(
        settings,
        localization,
        hotkeyManager,
        [&captureController, &scrollController, &delayedCaptureController](
            aidiediepaste::platform::IHotkeyManager::TriggerTimePoint t0) {
            if (!scrollController.isActive()) {
                delayedCaptureController.cancelCountdown();
                captureController.startCaptureFromHotkey(t0);
            }
        },
        [&delayedCaptureController, &settings, &captureController, &scrollController](
            aidiediepaste::platform::IHotkeyManager::TriggerTimePoint /*t0*/) {
            if (!captureController.isSessionActive() && !scrollController.isActive()) {
                delayedCaptureController.startDelayedCapture(settings.captureDelaySeconds());
            }
        },
        [&pinManager](aidiediepaste::platform::IHotkeyManager::TriggerTimePoint /*t0*/) {
            pinManager.pinFromClipboard();
        },
        [&pinManager](aidiediepaste::platform::IHotkeyManager::TriggerTimePoint /*t0*/) {
            pinManager.toggleAllPinsVisibility();
        });

    aidiediepaste::ui::TrayController trayController(
        settings,
        localization,
        hotkeyCoordinator,
        startupManager,
        updateService,
        scrollHelper,
        secretProtector,
        translationService,
        exeDir,
        [&captureController, &scrollController]() {
            return captureController.isSessionActive() || scrollController.isActive();
        });

    const QString startupHotkeyWarnings = hotkeyCoordinator.registerStartupHotkeys();

    QObject::connect(&hotkeyCoordinator,
                     &aidiediepaste::ui::HotkeyCoordinator::activeHotkeysChanged,
                     &trayController,
                     &aidiediepaste::ui::TrayController::setActiveHotkeys);

    QObject::connect(&trayController,
                     &aidiediepaste::ui::TrayController::captureRequested,
                     &captureController,
                     [&captureController, &scrollController, &delayedCaptureController]() {
                         if (!captureController.isSessionActive() && !scrollController.isActive()) {
                             delayedCaptureController.cancelCountdown();
                             captureController.startCaptureFromTrayMenu();
                         }
                     });
    QObject::connect(&trayController,
                     &aidiediepaste::ui::TrayController::delayedCaptureRequested,
                     &delayedCaptureController,
                     &aidiediepaste::ui::DelayedCaptureController::startDelayedCapture);
    QObject::connect(&trayController,
                     &aidiediepaste::ui::TrayController::cancelDelayedCaptureRequested,
                     &delayedCaptureController,
                     &aidiediepaste::ui::DelayedCaptureController::cancelCountdown);
    QObject::connect(&trayController,
                     &aidiediepaste::ui::TrayController::colorPickerRequested,
                     &captureController,
                     [&captureController, &scrollController, &delayedCaptureController]() {
                         if (!captureController.isSessionActive() && !scrollController.isActive()) {
                             delayedCaptureController.cancelCountdown();
                             captureController.startColorPickerFromTray();
                         }
                     });
    QObject::connect(&trayController,
                     &aidiediepaste::ui::TrayController::tryCaptureFromGuideRequested,
                     &captureController,
                     [&captureController, &scrollController, &delayedCaptureController]() {
                         // UserGuideDialog already disabled DWM transitions, applied
                         // WDA_EXCLUDEFROMCAPTURE, hid synchronously, and flushed DWM;
                         // wait a short 70 ms settle so underlying desktop repaints complete.
                         QTimer::singleShot(
                             70,
                             &captureController,
                             [&captureController, &scrollController, &delayedCaptureController]() {
                                 if (!captureController.isSessionActive() &&
                                     !scrollController.isActive() &&
                                     !delayedCaptureController.isActive()) {
                                     captureController.startCaptureFromHotkey(
                                         aidiediepaste::ui::CaptureController::Clock::now());
                                 }
                             });
                     });
    QObject::connect(&delayedCaptureController,
                     &aidiediepaste::ui::DelayedCaptureController::countdownStateChanged,
                     &trayController,
                     &aidiediepaste::ui::TrayController::setDelayedCaptureState);
    QObject::connect(&delayedCaptureController,
                     &aidiediepaste::ui::DelayedCaptureController::captureReady,
                     &captureController,
                     [&captureController, &scrollController](
                         aidiediepaste::ui::DelayedCaptureController::Clock::time_point t0) {
                         if (!scrollController.isActive()) {
                             captureController.startCaptureFromHotkey(t0);
                         }
                     });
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
    QObject::connect(&trayController,
                     &aidiediepaste::ui::TrayController::captureShortcutsChanged,
                     &captureController,
                     &aidiediepaste::ui::CaptureController::setCaptureShortcuts);
    QObject::connect(&trayController,
                     &aidiediepaste::ui::TrayController::updateRestartRequested,
                     &app,
                     [&updateService, &trayController, &exeDir](
                         const aidiediepaste::platform::UpdateStageResult& staged) {
                         const auto currentPid =
                             static_cast<std::uint32_t>(QCoreApplication::applicationPid());
                         const auto launchRes =
                             updateService.launchStagedUpdater(staged, exeDir, currentPid);
                         if (launchRes.ok) {
                             trayController.prepareForUpdateRestart();
                             QCoreApplication::quit();
                         } else {
                             trayController.showUpdateLaunchError(QString::fromUtf8(
                                 launchRes.errorDetail.data(),
                                 static_cast<qsizetype>(launchRes.errorDetail.size())));
                         }
                     });

    QObject::connect(&captureController,
                     &aidiediepaste::ui::CaptureController::pinImageReady,
                     &pinManager,
                     &aidiediepaste::ui::PinManager::pinFromCapture);
    QObject::connect(&captureController,
                     &aidiediepaste::ui::CaptureController::scrollCaptureRequested,
                     &scrollController,
                     &aidiediepaste::ui::ScrollCaptureController::startScrollCapture);
    QObject::connect(&scrollController,
                     &aidiediepaste::ui::ScrollCaptureController::scrollCaptureStarted,
                     &scrollPreviewDialog,
                     &QWidget::close);
    QObject::connect(&scrollController,
                     &aidiediepaste::ui::ScrollCaptureController::scrollCaptureCompleted,
                     &scrollPreviewDialog,
                     &aidiediepaste::ui::ScrollPreviewDialog::showPreview);
    QObject::connect(&scrollController,
                     &aidiediepaste::ui::ScrollCaptureController::statusNotification,
                     &trayController,
                     &aidiediepaste::ui::TrayController::showNotification);
    QObject::connect(&scrollPreviewDialog,
                     &aidiediepaste::ui::ScrollPreviewDialog::pinImageReady,
                     &pinManager,
                     &aidiediepaste::ui::PinManager::pinFromCapture);
    QObject::connect(&scrollPreviewDialog,
                     &aidiediepaste::ui::ScrollPreviewDialog::ocrImageReady,
                     &ocrDialog,
                     &aidiediepaste::ui::OcrResultDialog::startRecognition);
    QObject::connect(&scrollPreviewDialog,
                     &aidiediepaste::ui::ScrollPreviewDialog::statusNotification,
                     &trayController,
                     &aidiediepaste::ui::TrayController::showNotification);
    QObject::connect(&pinManager,
                     &aidiediepaste::ui::PinManager::ocrImageReady,
                     &ocrDialog,
                     &aidiediepaste::ui::OcrResultDialog::startRecognition);
    QObject::connect(&ocrDialog,
                     &aidiediepaste::ui::OcrResultDialog::openTranslationSettingsRequested,
                     &trayController,
                     &aidiediepaste::ui::TrayController::openTranslationSettings);
    QObject::connect(&ocrDialog,
                     &aidiediepaste::ui::OcrResultDialog::pinImageReady,
                     &pinManager,
                     &aidiediepaste::ui::PinManager::pinFromCapture);
    QObject::connect(&ocrDialog,
                     &aidiediepaste::ui::OcrResultDialog::statusNotification,
                     &trayController,
                     &aidiediepaste::ui::TrayController::showNotification);
    QObject::connect(&trayController,
                     &aidiediepaste::ui::TrayController::translationSettingsChanged,
                     &ocrDialog,
                     &aidiediepaste::ui::OcrResultDialog::onTranslationSettingsUpdated);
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
        trayController.closeOpenDialogs();
        updateService.cancelActiveRequests(nullptr);
        delayedCaptureController.cancelCountdown();
        scrollController.cancelCapture();
        scrollPreviewDialog.close();
        captureController.endSession();
        ocrDialog.close();
        translationService.shutdown();
        ocrService.shutdown();
        subElementDetector.shutdown();
        pinManager.closeAllPins();
        // Wait for any in-flight async PNG/JPEG saves & history writes BEFORE removing temp dir
        // (bounded so an unresponsive background task can never stall self-update restart).
        (void)QThreadPool::globalInstance()->waitForDone(5000);
        captureController.cleanupHistoryStorage();
    });

    if (!trayController.initialize(hotkeyCoordinator.activeBindings())) {
        hotkeyManager.unregisterAll();
        QMessageBox::critical(
            nullptr,
            QStringLiteral("Aidiediepaste"),
            localization.tr(aidiediepaste::core::TextKey::TrayUnavailableMessage));
        return 1;
    }

    // Best-effort delayed async pruning of stale %TEMP%\Aidiediepaste\clipboard\ PNGs,
    // orphaned crashed-run %TEMP%\Aidiediepaste\history\run_* folders, and post-update
    // backup / temp staging directories (0 ms cold startup impact).
    QTimer::singleShot(1500, &app, [&captureController]() {
        aidiediepaste::ui::ClipboardFileHelper::scheduleStartupCleanup();
        captureController.scheduleOrphanHistoryCleanup();
    });
    QTimer::singleShot(2000, &app, [&updateService, postUpdateInfo]() {
        QThreadPool::globalInstance()->start([&updateService, postUpdateInfo]() {
            updateService.cleanupStaleTempUpdates(
                postUpdateInfo.cleanupRoot, postUpdateInfo.backupDir);
        });
    });

    if (!postUpdateInfo.updatedVersion.empty()) {
        const QString verQ = QString::fromUtf8(
            postUpdateInfo.updatedVersion.data(),
            static_cast<qsizetype>(postUpdateInfo.updatedVersion.size()));
        QTimer::singleShot(600, &trayController, [&trayController, &localization, verQ]() {
            trayController.showNotification(
                localization.tr(aidiediepaste::core::TextKey::UpdateTrayCompletedTitle),
                localization.tr(aidiediepaste::core::TextKey::UpdateTrayCompletedMessage).arg(verQ),
                false);
        });
    } else if (!postUpdateInfo.updateFailedReason.empty()) {
        QTimer::singleShot(600, &trayController, [&trayController, &localization]() {
            trayController.showNotification(
                localization.tr(aidiediepaste::core::TextKey::UpdateTrayFailedTitle),
                localization.tr(aidiediepaste::core::TextKey::UpdateTrayFailedMessage),
                true);
        });
    }

    // Delayed non-blocking silent startup update check (zero cold-startup impact).
    if (settings.autoCheckUpdatesOnStartup()) {
        QTimer::singleShot(
            5000, &trayController, &aidiediepaste::ui::TrayController::startSilentStartupUpdateCheck);
    }

    // First-run User Guide: scheduled after tray icon is ready (zero cold-startup impact).
    if (!settings.onboardingCompleted()) {
        QTimer::singleShot(0, &trayController, &aidiediepaste::ui::TrayController::openUserGuide);
    }

    if (!startupHotkeyWarnings.isEmpty()) {
        QTimer::singleShot(
            500, &trayController, [&trayController, &localization, startupHotkeyWarnings]() {
                trayController.showNotification(
                    localization.tr(aidiediepaste::core::TextKey::TrayHotkeyNoticeTitle),
                    startupHotkeyWarnings,
                    true);
            });
    }

    return app.exec();
}
