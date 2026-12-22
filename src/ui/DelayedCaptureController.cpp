#include "ui/DelayedCaptureController.h"

#include "core/config/AppSettings.h"
#include "platform/IScrollHelper.h"
#include "ui/DelayCountdownHud.h"
#include "ui/LocalizationManager.h"

#include <QCursor>
#include <QGuiApplication>
#include <QScreen>

namespace aidiediepaste::ui {
namespace {

constexpr int kCountdownTickMs = 1000;
constexpr int kEscapePollIntervalMs = 50;
constexpr int kHideSettleMs = 50;

} // namespace

DelayedCaptureController::DelayedCaptureController(LocalizationManager& localization,
                                                   platform::IScrollHelper& scrollHelper,
                                                   std::function<bool()> isBusyCapturingFn,
                                                   QObject* parent)
    : QObject(parent),
      localization_(localization),
      scrollHelper_(scrollHelper),
      isBusyCapturingFn_(std::move(isBusyCapturingFn)) {
    countdownTimer_.setInterval(kCountdownTickMs);
    connect(&countdownTimer_, &QTimer::timeout, this, &DelayedCaptureController::onCountdownTick);

    escapePollTimer_.setInterval(kEscapePollIntervalMs);
    connect(&escapePollTimer_, &QTimer::timeout, this, &DelayedCaptureController::onEscapePollTick);

    hideSettleTimer_.setSingleShot(true);
    connect(&hideSettleTimer_,
            &QTimer::timeout,
            this,
            &DelayedCaptureController::onHideSettleTimeout);
}

DelayedCaptureController::~DelayedCaptureController() {
    cancelCountdown();
}

void DelayedCaptureController::startDelayedCapture(int delaySeconds) {
    if (isBusyCapturingFn_ && isBusyCapturingFn_()) {
        return;
    }

    // Cleanly stop any prior countdown OR pending 50 ms hide-settle shot so stale timers
    // can never double-fire captureReady().
    countdownTimer_.stop();
    escapePollTimer_.stop();
    hideSettleTimer_.stop();

    remainingSeconds_ = core::clampCaptureDelaySeconds(delaySeconds);
    state_ = State::CountingDown;

    // Clear any stale GetAsyncKeyState(VK_ESCAPE) latch before starting the 50 ms Esc poll.
    (void)scrollHelper_.consumeEscapeKeyPressed();

    QScreen* targetScreen = QGuiApplication::screenAt(QCursor::pos());
    if (targetScreen == nullptr) {
        targetScreen = QGuiApplication::primaryScreen();
    }

    if (!hud_) {
        hud_ = new DelayCountdownHud(localization_);
        connect(hud_,
                &DelayCountdownHud::cancelRequested,
                this,
                &DelayedCaptureController::cancelCountdown);
    }

    hud_->setRemainingSeconds(remainingSeconds_);
    hud_->positionTopCenterOnScreen(targetScreen);

    // Apply WS_EX_NOACTIVATE + WDA_EXCLUDEFROMCAPTURE before show() and reinforce after show()
    // so open menus/dropdowns/tooltips never lose focus and the HUD never appears in BitBlt.
    const auto nativeId = static_cast<std::uintptr_t>(hud_->winId());
    scrollHelper_.applyNonActivatingHudStyles(nativeId);
    (void)scrollHelper_.setExcludedFromCapture(nativeId);

    if (!hud_->isVisible()) {
        hud_->show();
    }

    scrollHelper_.applyNonActivatingHudStyles(nativeId);
    (void)scrollHelper_.setExcludedFromCapture(nativeId);

    countdownTimer_.start();
    escapePollTimer_.start();
    emit countdownStateChanged(true, remainingSeconds_);
}

void DelayedCaptureController::cancelCountdown() {
    const bool wasActive = (state_ != State::Idle) || (hud_ != nullptr);

    countdownTimer_.stop();
    escapePollTimer_.stop();
    hideSettleTimer_.stop();
    state_ = State::Idle;
    remainingSeconds_ = 0;
    destroyHud();

    if (wasActive) {
        emit countdownStateChanged(false, 0);
    }
}

void DelayedCaptureController::onCountdownTick() {
    if (state_ != State::CountingDown) {
        return;
    }
    if (isBusyCapturingFn_ && isBusyCapturingFn_()) {
        cancelCountdown();
        return;
    }

    --remainingSeconds_;
    if (remainingSeconds_ > 0) {
        if (hud_) {
            hud_->setRemainingSeconds(remainingSeconds_);
        }
        emit countdownStateChanged(true, remainingSeconds_);
        return;
    }

    // Countdown complete: hide & destroy HUD immediately, then wait ~50 ms for DWM settle
    // (defense-in-depth alongside WDA_EXCLUDEFROMCAPTURE for Windows 10 1903/1909).
    countdownTimer_.stop();
    escapePollTimer_.stop();
    destroyHud();
    state_ = State::WaitingHideSettle;
    hideSettleTimer_.start(kHideSettleMs);
}

void DelayedCaptureController::onEscapePollTick() {
    if (state_ != State::CountingDown) {
        return;
    }
    if (scrollHelper_.consumeEscapeKeyPressed()) {
        cancelCountdown();
    }
}

void DelayedCaptureController::onHideSettleTimeout() {
    if (state_ != State::WaitingHideSettle) {
        return;
    }

    state_ = State::Idle;
    remainingSeconds_ = 0;
    emit countdownStateChanged(false, 0);

    if (!isBusyCapturingFn_ || !isBusyCapturingFn_()) {
        emit captureReady(Clock::now());
    }
}

void DelayedCaptureController::destroyHud() {
    if (hud_) {
        hud_->hide();
        hud_->deleteLater();
        hud_.clear();
    }
}

} // namespace aidiediepaste::ui
