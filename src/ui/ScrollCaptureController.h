#pragma once

#include "core/capture/GeometryTypes.h"
#include "core/capture/ScrollStitcher.h"

#include <QImage>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <array>

class QScreen;
class QWidget;

namespace aidiediepaste::platform {
class IScreenCapturer;
class IScrollHelper;
}

namespace aidiediepaste::ui {

class LocalizationManager;
class ScrollCaptureHud;

// Orchestrates live Scrolling Capture:
// - Displays 4 click-through physical-pixel border strips strictly outside `targetRect`
// - Displays external fixed-light ScrollCaptureHud excluded from capture (WDA_EXCLUDEFROMCAPTURE)
// - Runs height-adaptive Auto-Scroll via non-blocking WM_MOUSEWHEEL posting (zero cursor hijack)
//   with 280 ms smooth-scroll settle, immediate non-admin UIPI fallback to Manual Scroll Mode,
//   responsive 50 ms Esc polling, and instant buffer cleanup.
class ScrollCaptureController final : public QObject {
    Q_OBJECT

public:
    ScrollCaptureController(LocalizationManager& localization,
                            platform::IScreenCapturer& capturer,
                            platform::IScrollHelper& scrollHelper,
                            QObject* parent = nullptr);
    ~ScrollCaptureController() override;

    void startScrollCapture(core::PhysicalRect targetRect, core::MonitorDescriptor activeMonitor);
    void cancelCapture();
    void finishCapture();

    [[nodiscard]] bool isActive() const noexcept { return mode_ != Mode::Idle; }

signals:
    void scrollCaptureStarted();
    void scrollCaptureCompleted(const QImage& stitchedImage, QScreen* targetScreen);
    void statusNotification(const QString& title, const QString& message, bool isError);

private:
    enum class Mode {
        Idle,
        WaitingInitialSettle,
        AutoScrolling,
        Paused,
        ManualScrolling,
        ReachedBottom,
        HeightCapReached,
    };

    void createBordersAndHud();
    void destroyBordersAndHud();
    void captureInitialFrame();
    void triggerAutoScrollStep();
    void onAutoSettleCapture();
    void onManualPollTick();
    void onInputMonitorTick();
    void onTogglePauseResume();

    [[nodiscard]] QImage captureTargetFrameSafely();
    [[nodiscard]] core::PhysicalPoint scrollTargetPhysicalPoint() const noexcept;
    [[nodiscard]] int computeAdaptiveWheelDelta() const noexcept;
    void refreshHudThumbnail();

    LocalizationManager& localization_;
    platform::IScreenCapturer& capturer_;
    platform::IScrollHelper& scrollHelper_;

    core::ScrollStitcher stitcher_;
    core::PhysicalRect targetRect_{};
    core::MonitorDescriptor activeMonitor_{};
    QPointer<QScreen> targetScreen_;

    std::array<QPointer<QWidget>, 4> borderStrips_;
    QPointer<ScrollCaptureHud> hud_;
    bool hudExcludedFromCapture_ = false;

    Mode mode_ = Mode::Idle;
    int consecutiveIdentical_ = 0;
    int consecutiveNoOverlap_ = 0;
    bool preferParentWheelTarget_ = false;

    QTimer settleTimer_;
    QTimer manualPollTimer_;
    QTimer inputMonitorTimer_;
};

} // namespace aidiediepaste::ui
