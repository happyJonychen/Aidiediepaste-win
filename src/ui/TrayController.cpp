#include "ui/TrayController.h"

#include "core/config/AppSettings.h"
#include "core/version/AppInfo.h"
#include "platform/IStartupManager.h"
#include "ui/AboutDialog.h"
#include "ui/HotkeyCoordinator.h"
#include "ui/SettingsDialog.h"

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QTimer>

#include <algorithm>
#include <array>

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
                               HotkeyCoordinator& hotkeyCoordinator,
                               platform::IStartupManager& startupManager,
                               std::function<bool()> isCaptureActiveFn,
                               QObject* parent)
    : QObject(parent),
      settings_(settings),
      hotkeyCoordinator_(hotkeyCoordinator),
      startupManager_(startupManager),
      isCaptureActiveFn_(std::move(isCaptureActiveFn)),
      trayIcon_(this) {}

TrayController::~TrayController() {
    trayIcon_.hide();
}

bool TrayController::initialize(const core::HotkeyBindingSet& activeHotkeys) {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        return false;
    }

    activeHotkeys_ = activeHotkeys;

    trayIcon_.setIcon(createTrayIcon());
    trayIcon_.setToolTip(QStringLiteral("Aidiediepaste %1")
                             .arg(QString::fromUtf8(
                                 core::kAppVersion.data(),
                                 static_cast<qsizetype>(core::kAppVersion.size()))));

    captureAction_ = trayMenu_.addAction(QString());
    connect(captureAction_, &QAction::triggered, this, &TrayController::captureRequested);

    pinClipboardAction_ = trayMenu_.addAction(QString());
    connect(pinClipboardAction_, &QAction::triggered, this, &TrayController::pinClipboardRequested);

    togglePinsAction_ = trayMenu_.addAction(QString());
    connect(togglePinsAction_, &QAction::triggered, this, &TrayController::togglePinsRequested);

    closeAllPinsAction_ = trayMenu_.addAction(QStringLiteral("Close All Pins"));
    connect(closeAllPinsAction_, &QAction::triggered, this, &TrayController::closeAllPinsRequested);

    trayMenu_.addSeparator();

    auto* settingsAction = trayMenu_.addAction(QStringLiteral("Settings..."));
    connect(settingsAction, &QAction::triggered, this, &TrayController::onSettingsTriggered);

    auto* aboutAction = trayMenu_.addAction(QStringLiteral("About Aidiediepaste"));
    connect(aboutAction, &QAction::triggered, this, &TrayController::onAboutTriggered);

    trayMenu_.addSeparator();

    auto* exitAction = trayMenu_.addAction(QStringLiteral("Exit"));
    connect(exitAction, &QAction::triggered, this, &TrayController::onExitTriggered);

    updateActionLabels();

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

void TrayController::showNotification(const QString& title,
                                      const QString& message,
                                      bool isWarningOrError) {
    trayIcon_.showMessage(
        title,
        message,
        isWarningOrError ? QSystemTrayIcon::Warning : QSystemTrayIcon::Information,
        5000);
}

void TrayController::updateActionLabels() {
    if (captureAction_ != nullptr) {
        captureAction_->setText(
            formatMenuLabel(QStringLiteral("Capture Screen"), activeHotkeys_.capture));
    }
    if (pinClipboardAction_ != nullptr) {
        pinClipboardAction_->setText(
            formatMenuLabel(QStringLiteral("Pin from Clipboard"), activeHotkeys_.pinClipboard));
    }
    if (togglePinsAction_ != nullptr) {
        const QString base = pinsHidden_ ? QStringLiteral("Show All Pins")
                                         : QStringLiteral("Hide All Pins");
        togglePinsAction_->setText(formatMenuLabel(base, activeHotkeys_.togglePins));
        togglePinsAction_->setEnabled(livePinCount_ > 0);
    }
    if (closeAllPinsAction_ != nullptr) {
        closeAllPinsAction_->setText(
            livePinCount_ > 0 ? QStringLiteral("Close All Pins (%1)").arg(livePinCount_)
                              : QStringLiteral("Close All Pins"));
        closeAllPinsAction_->setEnabled(livePinCount_ > 0);
    }
}

QIcon TrayController::createTrayIcon() {
    QIcon icon;
    constexpr std::array<int, 5> kSizes = {16, 24, 32, 48, 64};

    for (const int size : kSizes) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);

        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const qreal s = static_cast<qreal>(size);
        const qreal margin = s * 0.08;
        const QRectF bgRect(margin, margin, s - 2.0 * margin, s - 2.0 * margin);
        const qreal radius = s * 0.22;

        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0x25, 0x63, 0xEB));
        painter.drawRoundedRect(bgRect, radius, radius);

        const qreal inset = s * 0.27;
        const qreal cornerLen = s * 0.17;
        const qreal stroke = std::max(1.25, s * 0.085);

        QPen framePen(Qt::white, stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(framePen);

        painter.drawLine(QPointF(inset, inset + cornerLen), QPointF(inset, inset));
        painter.drawLine(QPointF(inset, inset), QPointF(inset + cornerLen, inset));
        painter.drawLine(QPointF(s - inset - cornerLen, inset), QPointF(s - inset, inset));
        painter.drawLine(QPointF(s - inset, inset), QPointF(s - inset, inset + cornerLen));
        painter.drawLine(QPointF(inset, s - inset - cornerLen), QPointF(inset, s - inset));
        painter.drawLine(QPointF(inset, s - inset), QPointF(inset + cornerLen, s - inset));
        painter.drawLine(QPointF(s - inset - cornerLen, s - inset),
                         QPointF(s - inset, s - inset));
        painter.drawLine(QPointF(s - inset, s - inset - cornerLen),
                         QPointF(s - inset, s - inset));

        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0xF5, 0x9E, 0x0B));
        const qreal dotRadius = s * 0.12;
        painter.drawEllipse(QPointF(s * 0.5, s * 0.5), dotRadius, dotRadius);

        icon.addPixmap(pixmap);
    }

    return icon;
}

void TrayController::onSettingsTriggered() {
    // Do not open Settings behind an active fullscreen capture overlay.
    if (isCaptureActiveFn_ && isCaptureActiveFn_()) {
        return;
    }

    if (!settingsDialog_) {
        settingsDialog_ = new SettingsDialog(settings_, hotkeyCoordinator_, startupManager_);
        settingsDialog_->setAttribute(Qt::WA_DeleteOnClose, true);
    }
    settingsDialog_->show();
    settingsDialog_->raise();
    settingsDialog_->activateWindow();
}

void TrayController::onAboutTriggered() {
    if (!aboutDialog_) {
        aboutDialog_ = new AboutDialog(settings_);
        aboutDialog_->setAttribute(Qt::WA_DeleteOnClose, true);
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
        QStringLiteral("Aidiediepaste — Config Fallback Active"),
        QStringLiteral("The application folder is read-only. Settings are being stored at:\n%1")
            .arg(fallbackPath),
        QSystemTrayIcon::Warning,
        6000);
}

} // namespace aidiediepaste::ui
