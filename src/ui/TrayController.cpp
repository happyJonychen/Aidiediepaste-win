#include "ui/TrayController.h"

#include "core/config/AppSettings.h"
#include "core/version/AppInfo.h"
#include "platform/IStartupManager.h"
#include "ui/AboutDialog.h"
#include "ui/AppIcon.h"
#include "ui/HotkeyCoordinator.h"
#include "ui/LocalizationManager.h"
#include "ui/SettingsDialog.h"
#include "ui/UserGuideDialog.h"

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QGuiApplication>
#include <QTimer>

namespace aidiediepaste::ui {
namespace {

QString formatMenuLabel(const QString& baseText, const std::string& hotkey) {
    if (hotkey.empty()) {
        return baseText;
    }
    return QStringLiteral("%1 (%2)").arg(baseText, QString::fromStdString(hotkey));
}

} // namespace

TrayController::TrayController(core::AppSettings& settings,
                               LocalizationManager& localization,
                               HotkeyCoordinator& hotkeyCoordinator,
                               platform::IStartupManager& startupManager,
                               std::function<bool()> isCaptureActiveFn,
                               QObject* parent)
    : QObject(parent),
      settings_(settings),
      localization_(localization),
      hotkeyCoordinator_(hotkeyCoordinator),
      startupManager_(startupManager),
      isCaptureActiveFn_(std::move(isCaptureActiveFn)),
      trayIcon_(this) {
    connect(&localization_,
            &LocalizationManager::languageChanged,
            this,
            &TrayController::retranslateUi);
}

TrayController::~TrayController() {
    closeOpenDialogs();
    trayIcon_.hide();
}

bool TrayController::initialize(const core::HotkeyBindingSet& activeHotkeys) {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        return false;
    }

    activeHotkeys_ = activeHotkeys;

    const QIcon icon = QGuiApplication::windowIcon().isNull()
                           ? createAppIcon()
                           : QGuiApplication::windowIcon();
    trayIcon_.setIcon(icon);
    trayIcon_.setToolTip(QStringLiteral("Aidiediepaste %1")
                             .arg(QString::fromUtf8(
                                 core::kAppVersion.data(),
                                 static_cast<qsizetype>(core::kAppVersion.size()))));

    captureAction_ = trayMenu_.addAction(QString());
    connect(captureAction_, &QAction::triggered, this, &TrayController::captureRequested);

    delayedCaptureMenu_ = trayMenu_.addMenu(QString());
    delayedDefaultAction_ = delayedCaptureMenu_->addAction(QString());
    connect(delayedDefaultAction_, &QAction::triggered, this, [this]() {
        emit delayedCaptureRequested(settings_.captureDelaySeconds());
    });
    delayedDefaultSeparator_ = delayedCaptureMenu_->addSeparator();

    delayed3sAction_ = delayedCaptureMenu_->addAction(QString());
    connect(delayed3sAction_, &QAction::triggered, this, [this]() {
        emit delayedCaptureRequested(3);
    });
    delayed5sAction_ = delayedCaptureMenu_->addAction(QString());
    connect(delayed5sAction_, &QAction::triggered, this, [this]() {
        emit delayedCaptureRequested(5);
    });
    delayed10sAction_ = delayedCaptureMenu_->addAction(QString());
    connect(delayed10sAction_, &QAction::triggered, this, [this]() {
        emit delayedCaptureRequested(10);
    });

    // Persistent cancel actions updated in-place via setVisible/setText (zero QMenu rebuild flicker).
    delayedSubmenuCancelSeparator_ = delayedCaptureMenu_->addSeparator();
    delayedSubmenuCancelAction_ = delayedCaptureMenu_->addAction(QString());
    connect(delayedSubmenuCancelAction_,
            &QAction::triggered,
            this,
            &TrayController::cancelDelayedCaptureRequested);

    cancelDelayedCaptureAction_ = trayMenu_.addAction(QString());
    connect(cancelDelayedCaptureAction_,
            &QAction::triggered,
            this,
            &TrayController::cancelDelayedCaptureRequested);

    pinClipboardAction_ = trayMenu_.addAction(QString());
    connect(pinClipboardAction_, &QAction::triggered, this, &TrayController::pinClipboardRequested);

    togglePinsAction_ = trayMenu_.addAction(QString());
    connect(togglePinsAction_, &QAction::triggered, this, &TrayController::togglePinsRequested);

    closeAllPinsAction_ = trayMenu_.addAction(QString());
    connect(closeAllPinsAction_, &QAction::triggered, this, &TrayController::closeAllPinsRequested);

    trayMenu_.addSeparator();

    settingsAction_ = trayMenu_.addAction(QString());
    connect(settingsAction_, &QAction::triggered, this, &TrayController::onSettingsTriggered);

    userGuideAction_ = trayMenu_.addAction(QString());
    connect(userGuideAction_, &QAction::triggered, this, &TrayController::openUserGuide);

    aboutAction_ = trayMenu_.addAction(QString());
    connect(aboutAction_, &QAction::triggered, this, &TrayController::onAboutTriggered);

    trayMenu_.addSeparator();

    exitAction_ = trayMenu_.addAction(QString());
    connect(exitAction_, &QAction::triggered, this, &TrayController::onExitTriggered);

    retranslateUi();

    trayIcon_.setContextMenu(&trayMenu_);
    trayIcon_.show();

    if (settings_.location().usingFallback) {
        QTimer::singleShot(300, this, &TrayController::notifyFallbackIfNeeded);
    }

    return true;
}

void TrayController::setActiveHotkeys(const core::HotkeyBindingSet& activeHotkeys) {
    activeHotkeys_ = activeHotkeys;
    updateActionLabels();
}

void TrayController::setPinState(int livePinCount, bool allHidden) {
    livePinCount_ = livePinCount;
    pinsHidden_ = allHidden;
    updateActionLabels();
}

void TrayController::setDelayedCaptureState(bool active, int remainingSeconds) {
    delayedCaptureActive_ = active;
    delayedRemainingSeconds_ = active ? remainingSeconds : 0;
    updateDelayedCancelActions();
}

void TrayController::refreshDelayedCaptureMenu() {
    const int defaultDelay = settings_.captureDelaySeconds();
    const bool showCustomDefault =
        (defaultDelay != 3 && defaultDelay != 5 && defaultDelay != 10);

    if (delayedDefaultAction_ != nullptr) {
        delayedDefaultAction_->setText(
            localization_.tr(core::TextKey::TrayDelayedDefaultSeconds).arg(defaultDelay));
        delayedDefaultAction_->setVisible(showCustomDefault);
    }
    if (delayedDefaultSeparator_ != nullptr) {
        delayedDefaultSeparator_->setVisible(showCustomDefault);
    }
    if (delayed3sAction_ != nullptr) {
        delayed3sAction_->setText(localization_.tr(core::TextKey::TrayDelayedSeconds).arg(3));
    }
    if (delayed5sAction_ != nullptr) {
        delayed5sAction_->setText(localization_.tr(core::TextKey::TrayDelayedSeconds).arg(5));
    }
    if (delayed10sAction_ != nullptr) {
        delayed10sAction_->setText(localization_.tr(core::TextKey::TrayDelayedSeconds).arg(10));
    }
    updateDelayedCancelActions();
}

void TrayController::updateDelayedCancelActions() {
    const QString cancelText = delayedCaptureActive_
        ? localization_.tr(core::TextKey::TrayCancelDelayedCapture)
              .arg(delayedRemainingSeconds_)
        : QString();

    if (cancelDelayedCaptureAction_ != nullptr) {
        cancelDelayedCaptureAction_->setText(cancelText);
        cancelDelayedCaptureAction_->setVisible(delayedCaptureActive_);
    }
    if (delayedSubmenuCancelSeparator_ != nullptr) {
        delayedSubmenuCancelSeparator_->setVisible(delayedCaptureActive_);
    }
    if (delayedSubmenuCancelAction_ != nullptr) {
        delayedSubmenuCancelAction_->setText(cancelText);
        delayedSubmenuCancelAction_->setVisible(delayedCaptureActive_);
    }
}

void TrayController::showNotification(const QString& title,
                                      const QString& message,
                                      bool isWarningOrError) {
    trayIcon_.showMessage(
        title,
        message,
        isWarningOrError ? QSystemTrayIcon::Warning : QSystemTrayIcon::Information,
        5000);
}

void TrayController::retranslateUi() {
    updateActionLabels();
    refreshDelayedCaptureMenu();
    if (settingsAction_ != nullptr) {
        settingsAction_->setText(localization_.tr(core::TextKey::TraySettings));
    }
    if (userGuideAction_ != nullptr) {
        userGuideAction_->setText(localization_.tr(core::TextKey::TrayUserGuide));
    }
    if (aboutAction_ != nullptr) {
        aboutAction_->setText(localization_.tr(core::TextKey::TrayAbout));
    }
    if (exitAction_ != nullptr) {
        exitAction_->setText(localization_.tr(core::TextKey::TrayExit));
    }
}

void TrayController::updateActionLabels() {
    if (captureAction_ != nullptr) {
        captureAction_->setText(formatMenuLabel(
            localization_.tr(core::TextKey::ActionCaptureScreen), activeHotkeys_.capture));
    }
    if (delayedCaptureMenu_ != nullptr) {
        delayedCaptureMenu_->setTitle(formatMenuLabel(
            localization_.tr(core::TextKey::TrayDelayedCapture), activeHotkeys_.delayedCapture));
    }
    if (pinClipboardAction_ != nullptr) {
        pinClipboardAction_->setText(formatMenuLabel(
            localization_.tr(core::TextKey::ActionPinClipboard), activeHotkeys_.pinClipboard));
    }
    if (togglePinsAction_ != nullptr) {
        const QString base = pinsHidden_ ? localization_.tr(core::TextKey::TrayShowAllPins)
                                         : localization_.tr(core::TextKey::TrayHideAllPins);
        togglePinsAction_->setText(formatMenuLabel(base, activeHotkeys_.togglePins));
        togglePinsAction_->setEnabled(livePinCount_ > 0);
    }
    if (closeAllPinsAction_ != nullptr) {
        closeAllPinsAction_->setText(
            livePinCount_ > 0
                ? localization_.tr(core::TextKey::TrayCloseAllPinsCount).arg(livePinCount_)
                : localization_.tr(core::TextKey::TrayCloseAllPins));
        closeAllPinsAction_->setEnabled(livePinCount_ > 0);
    }
}

void TrayController::onSettingsTriggered() {
    // Do not open Settings behind an active fullscreen capture overlay.
    if (isCaptureActiveFn_ && isCaptureActiveFn_()) {
        return;
    }
    if (delayedCaptureActive_) {
        emit cancelDelayedCaptureRequested();
    }

    if (!settingsDialog_) {
        settingsDialog_ =
            new SettingsDialog(settings_, localization_, hotkeyCoordinator_, startupManager_);
        settingsDialog_->setAttribute(Qt::WA_DeleteOnClose, true);
        connect(settingsDialog_,
                &SettingsDialog::captureShortcutsChanged,
                this,
                &TrayController::captureShortcutsChanged);
        connect(settingsDialog_,
                &SettingsDialog::captureDelayChanged,
                this,
                [this](int) { refreshDelayedCaptureMenu(); });
    }
    settingsDialog_->show();
    settingsDialog_->raise();
    settingsDialog_->activateWindow();
}

void TrayController::openUserGuide() {
    if (isCaptureActiveFn_ && isCaptureActiveFn_()) {
        return;
    }

    if (!userGuideDialog_) {
        userGuideDialog_ = new UserGuideDialog(settings_, localization_, hotkeyCoordinator_);
        connect(userGuideDialog_,
                &UserGuideDialog::tryCaptureNowRequested,
                this,
                &TrayController::tryCaptureFromGuideRequested);
    }
    userGuideDialog_->show();
    userGuideDialog_->raise();
    userGuideDialog_->activateWindow();
}

void TrayController::closeOpenDialogs() {
    if (userGuideDialog_) {
        userGuideDialog_->close();
        userGuideDialog_.clear();
    }
    if (settingsDialog_) {
        settingsDialog_->close();
        settingsDialog_.clear();
    }
    if (aboutDialog_) {
        aboutDialog_->close();
        aboutDialog_.clear();
    }
}

void TrayController::onAboutTriggered() {
    if (!aboutDialog_) {
        aboutDialog_ = new AboutDialog(settings_, localization_);
        aboutDialog_->setAttribute(Qt::WA_DeleteOnClose, true);
        connect(aboutDialog_,
                &AboutDialog::userGuideRequested,
                this,
                &TrayController::openUserGuide);
    }
    aboutDialog_->show();
    aboutDialog_->raise();
    aboutDialog_->activateWindow();
}

void TrayController::onExitTriggered() {
    trayIcon_.hide();
    QCoreApplication::quit();
}

void TrayController::notifyFallbackIfNeeded() {
    const auto& loc = settings_.location();
    if (!loc.usingFallback) {
        return;
    }

    const QString fallbackPath =
        QDir::toNativeSeparators(QString::fromStdWString(loc.configDir.wstring()));
    trayIcon_.showMessage(
        localization_.tr(core::TextKey::TrayConfigFallbackTitle),
        localization_.tr(core::TextKey::TrayConfigFallbackMessage).arg(fallbackPath),
        QSystemTrayIcon::Warning,
        6000);
}

} // namespace aidiediepaste::ui
