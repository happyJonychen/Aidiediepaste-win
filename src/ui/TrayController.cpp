#include "ui/TrayController.h"

#include "core/config/AppSettings.h"
#include "core/version/AppInfo.h"
#include "platform/IStartupManager.h"
#include "ui/AboutDialog.h"
#include "ui/AppIcon.h"
#include "ui/HotkeyCoordinator.h"
#include "ui/LocalizationManager.h"
#include "ui/SettingsDialog.h"
#include "ui/UpdateDialog.h"
#include "ui/UserGuideDialog.h"

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QGuiApplication>
#include <QMetaObject>
#include <QThreadPool>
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
                               platform::IUpdateService& updateService,
                               platform::IScrollHelper& scrollHelper,
                               platform::ISecretProtector& secretProtector,
                               platform::ITranslationService& translationService,
                               std::filesystem::path installDir,
                               std::function<bool()> isCaptureActiveFn,
                               QObject* parent)
    : QObject(parent),
      settings_(settings),
      localization_(localization),
      hotkeyCoordinator_(hotkeyCoordinator),
      startupManager_(startupManager),
      updateService_(updateService),
      scrollHelper_(scrollHelper),
      secretProtector_(secretProtector),
      translationService_(translationService),
      installDir_(std::move(installDir)),
      isCaptureActiveFn_(std::move(isCaptureActiveFn)),
      trayIcon_(this) {
    connect(&localization_,
            &LocalizationManager::languageChanged,
            this,
            &TrayController::retranslateUi);
    connect(&trayIcon_,
            &QSystemTrayIcon::activated,
            this,
            &TrayController::onTrayIconActivated);
    connect(&trayIcon_,
            &QSystemTrayIcon::messageClicked,
            this,
            &TrayController::onTrayMessageClicked);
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
    updateTrayTooltip();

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

    colorPickerAction_ = trayMenu_.addAction(QString());
    connect(colorPickerAction_, &QAction::triggered, this, &TrayController::colorPickerRequested);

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

    checkForUpdatesAction_ = trayMenu_.addAction(QString());
    connect(checkForUpdatesAction_,
            &QAction::triggered,
            this,
            &TrayController::openCheckForUpdates);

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
    updateTrayTooltip();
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
    lastTrayMessageWasUpdate_ = false;
    trayIcon_.showMessage(
        title,
        message,
        isWarningOrError ? QSystemTrayIcon::Warning : QSystemTrayIcon::Information,
        5000);
}

void TrayController::retranslateUi() {
    updateActionLabels();
    updateTrayTooltip();
    refreshDelayedCaptureMenu();
    if (colorPickerAction_ != nullptr) {
        colorPickerAction_->setText(localization_.tr(core::TextKey::TrayColorPicker));
    }
    if (settingsAction_ != nullptr) {
        settingsAction_->setText(localization_.tr(core::TextKey::TraySettings));
    }
    if (userGuideAction_ != nullptr) {
        userGuideAction_->setText(localization_.tr(core::TextKey::TrayUserGuide));
    }
    if (checkForUpdatesAction_ != nullptr) {
        checkForUpdatesAction_->setText(localization_.tr(core::TextKey::TrayCheckForUpdates));
    }
    if (aboutAction_ != nullptr) {
        aboutAction_->setText(localization_.tr(core::TextKey::TrayAbout));
    }
    if (exitAction_ != nullptr) {
        exitAction_->setText(localization_.tr(core::TextKey::TrayExit));
    }
}

void TrayController::updateTrayTooltip() {
    const std::string tip = core::formatTrayTooltip(
        activeHotkeys_.capture,
        activeHotkeys_.pinClipboard,
        localization_.resolvedLanguage());
    trayIcon_.setToolTip(QString::fromUtf8(tip.data(), static_cast<qsizetype>(tip.size())));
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
    openSettingsAtTab(static_cast<int>(SettingsDialog::SettingsTab::GeneralAndHotkeys));
}

void TrayController::openTranslationSettings() {
    openSettingsAtTab(static_cast<int>(SettingsDialog::SettingsTab::Translation));
}

void TrayController::openSettingsAtTab(int tabIndex) {
    // Do not open Settings behind an active fullscreen capture overlay.
    if (isCaptureActiveFn_ && isCaptureActiveFn_()) {
        return;
    }
    if (delayedCaptureActive_) {
        emit cancelDelayedCaptureRequested();
    }

    if (!settingsDialog_) {
        settingsDialog_ = new SettingsDialog(settings_,
                                             localization_,
                                             hotkeyCoordinator_,
                                             startupManager_,
                                             secretProtector_,
                                             translationService_);
        settingsDialog_->setAttribute(Qt::WA_DeleteOnClose, true);
        connect(settingsDialog_,
                &SettingsDialog::captureShortcutsChanged,
                this,
                &TrayController::captureShortcutsChanged);
        connect(settingsDialog_,
                &SettingsDialog::captureDelayChanged,
                this,
                [this](int) { refreshDelayedCaptureMenu(); });
        connect(settingsDialog_,
                &SettingsDialog::checkForUpdatesRequested,
                this,
                &TrayController::openCheckForUpdates);
        connect(settingsDialog_,
                &SettingsDialog::translationSettingsChanged,
                this,
                &TrayController::translationSettingsChanged);
    }
    settingsDialog_->selectTab(static_cast<SettingsDialog::SettingsTab>(tabIndex));
    settingsDialog_->show();
    settingsDialog_->raise();
    settingsDialog_->activateWindow();
}

void TrayController::openUserGuide() {
    if (isCaptureActiveFn_ && isCaptureActiveFn_()) {
        return;
    }

    if (!userGuideDialog_) {
        userGuideDialog_ = new UserGuideDialog(
            settings_, localization_, hotkeyCoordinator_, &scrollHelper_);
        connect(userGuideDialog_,
                &UserGuideDialog::tryCaptureNowRequested,
                this,
                &TrayController::tryCaptureFromGuideRequested);
    }
    userGuideDialog_->show();
    userGuideDialog_->raise();
    userGuideDialog_->activateWindow();
}

UpdateDialog* TrayController::ensureUpdateDialog() {
    if (!updateDialog_) {
        updateDialog_ = new UpdateDialog(settings_, localization_, updateService_, installDir_);
        connect(updateDialog_,
                &UpdateDialog::updateReadyToRestart,
                this,
                &TrayController::updateRestartRequested);
    }
    return updateDialog_.data();
}

void TrayController::openCheckForUpdates() {
    if (isCaptureActiveFn_ && isCaptureActiveFn_()) {
        return;
    }

    const bool wasOpen = !updateDialog_.isNull();
    UpdateDialog* dlg = ensureUpdateDialog();
    if (!wasOpen) {
        dlg->startManualCheck();
    }
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void TrayController::openUpdateDialogWithRelease(const core::UpdateReleaseInfo& release) {
    if (isCaptureActiveFn_ && isCaptureActiveFn_()) {
        return;
    }

    UpdateDialog* dlg = ensureUpdateDialog();
    dlg->showPreFetchedRelease(release);
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void TrayController::startSilentStartupUpdateCheck() {
    if (!settings_.autoCheckUpdatesOnStartup() || !updateDialog_.isNull()) {
        return;
    }

    cancelBackgroundUpdateTasks();
    startupCheckCancelFlag_ = std::make_shared<std::atomic_bool>(false);
    const auto cancelToken = startupCheckCancelFlag_;
    const std::string currentVer(core::kAppVersion);
    const QString skippedVer = settings_.skippedUpdateVersion();
    QPointer<TrayController> self(this);
    platform::IUpdateService* updateService = &updateService_;

    QThreadPool::globalInstance()->start([updateService, self, cancelToken, currentVer, skippedVer]() {
        const platform::UpdateCheckResult res =
            updateService->checkLatestRelease(currentVer, *cancelToken);

        // Silent on offline/network errors, rate limits, up-to-date, or skipped version.
        if (!res.ok || !res.updateAvailable) {
            return;
        }
        const QString latestVer = QString::fromUtf8(
            res.release.version.data(), static_cast<qsizetype>(res.release.version.size()));
        if (!skippedVer.isEmpty() &&
            latestVer.compare(skippedVer, Qt::CaseInsensitive) == 0) {
            return;
        }

        QMetaObject::invokeMethod(
            self,
            [self, cancelToken, release = res.release, latestVer]() {
                if (!self || cancelToken->load(std::memory_order_relaxed) ||
                    self->startupCheckCancelFlag_ != cancelToken ||
                    !self->updateDialog_.isNull()) {
                    return;
                }
                self->pendingStartupRelease_ = release;
                self->lastTrayMessageWasUpdate_ = true;
                self->trayIcon_.showMessage(
                    self->localization_.tr(core::TextKey::UpdateTrayAvailableTitle).arg(latestVer),
                    self->localization_.tr(core::TextKey::UpdateTrayAvailableMessage),
                    QSystemTrayIcon::Information,
                    8000);
            },
            Qt::QueuedConnection);
    });
}

void TrayController::showUpdateLaunchError(const QString& detail) {
    if (updateDialog_) {
        updateDialog_->showLaunchError(detail);
        updateDialog_->raise();
        updateDialog_->activateWindow();
    } else {
        showNotification(
            localization_.tr(core::TextKey::UpdateTrayFailedTitle),
            localization_.tr(core::TextKey::UpdateErrLaunchHelper),
            true);
    }
}

void TrayController::prepareForUpdateRestart() {
    closeOpenDialogs();
    trayIcon_.hide();
}

void TrayController::cancelBackgroundUpdateTasks() {
    if (startupCheckCancelFlag_) {
        startupCheckCancelFlag_->store(true, std::memory_order_relaxed);
        updateService_.cancelActiveRequests(startupCheckCancelFlag_.get());
    }
}

void TrayController::onTrayIconActivated(QSystemTrayIcon::ActivationReason reason) {
    if (reason != QSystemTrayIcon::Trigger) {
        return;
    }
    if (isCaptureActiveFn_ && isCaptureActiveFn_()) {
        return;
    }
    emit captureRequested();
}

void TrayController::onTrayMessageClicked() {
    if (lastTrayMessageWasUpdate_ && pendingStartupRelease_.has_value()) {
        lastTrayMessageWasUpdate_ = false;
        const core::UpdateReleaseInfo release = *pendingStartupRelease_;
        openUpdateDialogWithRelease(release);
    }
}

void TrayController::closeOpenDialogs() {
    cancelBackgroundUpdateTasks();
    if (updateDialog_) {
        updateDialog_->allowCloseForRestart();
        updateDialog_->close();
        updateDialog_.clear();
    }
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
        connect(aboutDialog_,
                &AboutDialog::checkForUpdatesRequested,
                this,
                &TrayController::openCheckForUpdates);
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
    lastTrayMessageWasUpdate_ = false;
    trayIcon_.showMessage(
        localization_.tr(core::TextKey::TrayConfigFallbackTitle),
        localization_.tr(core::TextKey::TrayConfigFallbackMessage).arg(fallbackPath),
        QSystemTrayIcon::Warning,
        6000);
}

} // namespace aidiediepaste::ui
