#pragma once

#include "core/hotkeys/HotkeyBinding.h"

#include <QIcon>
#include <QMenu>
#include <QObject>
#include <QPointer>
#include <QSystemTrayIcon>

#include <functional>

class QAction;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::platform {
class IStartupManager;
}

namespace aidiediepaste::ui {

class AboutDialog;
class HotkeyCoordinator;
class LocalizationManager;
class SettingsDialog;
class UserGuideDialog;

class TrayController final : public QObject {
    Q_OBJECT

public:
    TrayController(core::AppSettings& settings,
                   LocalizationManager& localization,
                   HotkeyCoordinator& hotkeyCoordinator,
                   platform::IStartupManager& startupManager,
                   std::function<bool()> isCaptureActiveFn,
                   QObject* parent = nullptr);
    ~TrayController() override;

    [[nodiscard]] bool initialize(const core::HotkeyBindingSet& activeHotkeys);
    void setActiveHotkeys(const core::HotkeyBindingSet& activeHotkeys);
    void setPinState(int livePinCount, bool allHidden);
    void setDelayedCaptureState(bool active, int remainingSeconds);
    void refreshDelayedCaptureMenu();
    void openUserGuide();
    void closeOpenDialogs();
    void showNotification(const QString& title,
                          const QString& message,
                          bool isWarningOrError = false);

signals:
    void captureRequested();
    void delayedCaptureRequested(int delaySeconds);
    void cancelDelayedCaptureRequested();
    void tryCaptureFromGuideRequested();
    void pinClipboardRequested();
    void togglePinsRequested();
    void closeAllPinsRequested();
    void captureShortcutsChanged(const core::CaptureShortcutSet& shortcuts);

private:
    void updateActionLabels();
    void updateDelayedCancelActions();
    void retranslateUi();

    void onSettingsTriggered();
    void onAboutTriggered();
    void onExitTriggered();
    void notifyFallbackIfNeeded();

    core::AppSettings& settings_;
    LocalizationManager& localization_;
    HotkeyCoordinator& hotkeyCoordinator_;
    platform::IStartupManager& startupManager_;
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
    QAction* pinClipboardAction_ = nullptr;
    QAction* togglePinsAction_ = nullptr;
    QAction* closeAllPinsAction_ = nullptr;
    QAction* settingsAction_ = nullptr;
    QAction* userGuideAction_ = nullptr;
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
};

} // namespace aidiediepaste::ui
