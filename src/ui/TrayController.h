#pragma once

#include "core/hotkeys/HotkeyBinding.h"
#include "core/update/UpdateTypes.h"
#include "platform/IUpdateService.h"

#include <QIcon>
#include <QMenu>
#include <QObject>
#include <QPointer>
#include <QSystemTrayIcon>

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>

class QAction;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::platform {
class IScrollHelper;
class ISecretProtector;
class IStartupManager;
class ITranslationService;
}

namespace aidiediepaste::ui {

class AboutDialog;
class HotkeyCoordinator;
class LocalizationManager;
class SettingsDialog;
class UpdateDialog;
class UserGuideDialog;

class TrayController final : public QObject {
    Q_OBJECT

public:
    TrayController(core::AppSettings& settings,
                   LocalizationManager& localization,
                   HotkeyCoordinator& hotkeyCoordinator,
                   platform::IStartupManager& startupManager,
                   platform::IUpdateService& updateService,
                   platform::IScrollHelper& scrollHelper,
                   platform::ISecretProtector& secretProtector,
                   platform::ITranslationService& translationService,
                   std::filesystem::path installDir,
                   std::function<bool()> isCaptureActiveFn,
                   QObject* parent = nullptr);
    ~TrayController() override;

    [[nodiscard]] bool initialize(const core::HotkeyBindingSet& activeHotkeys);
    void setActiveHotkeys(const core::HotkeyBindingSet& activeHotkeys);
    void setPinState(int livePinCount, bool allHidden);
    void setDelayedCaptureState(bool active, int remainingSeconds);
    void refreshDelayedCaptureMenu();
    void openUserGuide();
    void openTranslationSettings();
    void openCheckForUpdates();
    void openUpdateDialogWithRelease(const core::UpdateReleaseInfo& release);
    void startSilentStartupUpdateCheck();
    void showUpdateLaunchError(const QString& detail);
    void prepareForUpdateRestart();
    void cancelBackgroundUpdateTasks();
    void closeOpenDialogs();
    void showNotification(const QString& title,
                          const QString& message,
                          bool isWarningOrError = false);

signals:
    void captureRequested();
    void delayedCaptureRequested(int delaySeconds);
    void cancelDelayedCaptureRequested();
    void colorPickerRequested();
    void tryCaptureFromGuideRequested();
    void pinClipboardRequested();
    void togglePinsRequested();
    void closeAllPinsRequested();
    void captureShortcutsChanged(const core::CaptureShortcutSet& shortcuts);
    void translationSettingsChanged();
    void updateRestartRequested(const aidiediepaste::platform::UpdateStageResult& staged);

private:
    void updateActionLabels();
    void updateTrayTooltip();
    void updateDelayedCancelActions();
    void retranslateUi();

    void onSettingsTriggered();
    void openSettingsAtTab(int tabIndex);
    void onAboutTriggered();
    void onExitTriggered();
    void onTrayIconActivated(QSystemTrayIcon::ActivationReason reason);
    void onTrayMessageClicked();
    void notifyFallbackIfNeeded();
    UpdateDialog* ensureUpdateDialog();

    core::AppSettings& settings_;
    LocalizationManager& localization_;
    HotkeyCoordinator& hotkeyCoordinator_;
    platform::IStartupManager& startupManager_;
    platform::IUpdateService& updateService_;
    platform::IScrollHelper& scrollHelper_;
    platform::ISecretProtector& secretProtector_;
    platform::ITranslationService& translationService_;
    std::filesystem::path installDir_;
    std::function<bool()> isCaptureActiveFn_;

    QSystemTrayIcon trayIcon_;
    QMenu trayMenu_;
    QAction* captureAction_ = nullptr;
    QMenu* delayedCaptureMenu_ = nullptr;
    QAction* delayedDefaultAction_ = nullptr;
    QAction* delayedDefaultSeparator_ = nullptr;
    QAction* delayed3sAction_ = nullptr;
    QAction* delayed5sAction_ = nullptr;
    QAction* delayed10sAction_ = nullptr;
    QAction* delayedSubmenuCancelSeparator_ = nullptr;
    QAction* delayedSubmenuCancelAction_ = nullptr;
    QAction* cancelDelayedCaptureAction_ = nullptr;
    QAction* colorPickerAction_ = nullptr;
    QAction* pinClipboardAction_ = nullptr;
    QAction* togglePinsAction_ = nullptr;
    QAction* closeAllPinsAction_ = nullptr;
    QAction* settingsAction_ = nullptr;
    QAction* userGuideAction_ = nullptr;
    QAction* checkForUpdatesAction_ = nullptr;
    QAction* aboutAction_ = nullptr;
    QAction* exitAction_ = nullptr;

    core::HotkeyBindingSet activeHotkeys_;
    int livePinCount_ = 0;
    bool pinsHidden_ = false;
    bool delayedCaptureActive_ = false;
    int delayedRemainingSeconds_ = 0;

    QPointer<SettingsDialog> settingsDialog_;
    QPointer<AboutDialog> aboutDialog_;
    QPointer<UserGuideDialog> userGuideDialog_;
    QPointer<UpdateDialog> updateDialog_;

    std::shared_ptr<std::atomic_bool> startupCheckCancelFlag_;
    std::optional<core::UpdateReleaseInfo> pendingStartupRelease_;
    bool lastTrayMessageWasUpdate_ = false;
};

} // namespace aidiediepaste::ui
