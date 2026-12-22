#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>

#include <chrono>
#include <functional>

namespace aidiediepaste::platform {
class IScrollHelper;
}

namespace aidiediepaste::ui {

class DelayCountdownHud;
class LocalizationManager;

// Orchestrates non-focus-stealing Delayed Capture countdowns:
// - Displays capture-excluded DelayCountdownHud at the top-center of the cursor's current monitor
// - Cancels cleanly via HUD '×', 50 ms Esc poll anywhere, Tray menu Cancel, normal capture, or quit
// - Hides HUD with a 50 ms DWM settle before emitting captureReady() and retains 0 KB when idle.
class DelayedCaptureController final : public QObject {
    Q_OBJECT

public:
    using Clock = std::chrono::steady_clock;

    DelayedCaptureController(LocalizationManager& localization,
                             platform::IScrollHelper& scrollHelper,
                             std::function<bool()> isBusyCapturingFn,
                             QObject* parent = nullptr);
    ~DelayedCaptureController() override;

    void startDelayedCapture(int delaySeconds);
    void cancelCountdown();

    [[nodiscard]] bool isActive() const noexcept { return state_ != State::Idle; }
    [[nodiscard]] int remainingSeconds() const noexcept { return remainingSeconds_; }

signals:
    void countdownStateChanged(bool active, int remainingSeconds);
    void captureReady(std::chrono::steady_clock::time_point triggerTime);

private:
    enum class State {
        Idle,
        CountingDown,
        WaitingHideSettle,
    };

    void onCountdownTick();
    void onEscapePollTick();
    void onHideSettleTimeout();
    void destroyHud();

    LocalizationManager& localization_;
    platform::IScrollHelper& scrollHelper_;
    std::function<bool()> isBusyCapturingFn_;

    QPointer<DelayCountdownHud> hud_;
    State state_ = State::Idle;
    int remainingSeconds_ = 0;

    QTimer countdownTimer_;
    QTimer escapePollTimer_;
    QTimer hideSettleTimer_;
};

} // namespace aidiediepaste::ui
