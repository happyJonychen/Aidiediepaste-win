#include "ui/ScrollCaptureController.h"

#include "core/i18n/TranslationCatalog.h"
#include "platform/IScreenCapturer.h"
#include "platform/IScrollHelper.h"
#include "ui/LocalizationManager.h"
#include "ui/ScrollCaptureHud.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QGuiApplication>
#include <QPainter>
#include <QRect>
#include <QScreen>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace aidiediepaste::ui {
namespace {

constexpr int kInitialSettleMs = 70;
constexpr int kAutoScrollSettleMs = 280; // Allows Chromium/Edge/VS Code smooth scrolling to finish
constexpr int kManualPollIntervalMs = 160;
constexpr int kInputMonitorIntervalMs = 50;
constexpr int kCursorLeaveGracePhysicalPx = 40;
constexpr int kLiveThumbMaxW = 152;
constexpr int kLiveThumbMaxH = 148;

QScreen* findScreenForMonitor(const core::MonitorDescriptor& desc) {
    const QString id = QString::fromStdString(desc.id);
    for (QScreen* screen : QGuiApplication::screens()) {
        if (screen != nullptr && screen->name().compare(id, Qt::CaseInsensitive) == 0) {
            return screen;
        }
    }
    return desc.isPrimary ? QGuiApplication::primaryScreen() : nullptr;
}

QImage bgraToQImage(const core::StitchedBgraImage& src) {
    if (src.isEmpty()) {
        return {};
    }
    QImage out(src.width, src.height, QImage::Format_RGB32);
    if (out.isNull()) {
        return {};
    }
    const std::size_t rowBytes = static_cast<std::size_t>(src.width) * 4U;
    if (static_cast<std::size_t>(out.bytesPerLine()) == rowBytes) {
        std::memcpy(out.bits(), src.bgra.data(), rowBytes * static_cast<std::size_t>(src.height));
    } else {
        for (int y = 0; y < src.height; ++y) {
            std::memcpy(out.scanLine(y),
                        src.bgra.data() + static_cast<std::size_t>(y) * rowBytes,
                        rowBytes);
        }
    }
    return out;
}

// Solid opaque accent border strip widget (NO WA_TranslucentBackground so SetLayeredWindowAttributes
// + WS_EX_TRANSPARENT renders crisply with 100% mouse/wheel click-through — Refinement 2).
class ScrollBorderStripWidget final : public QWidget {
public:
    explicit ScrollBorderStripWidget(QWidget* parent = nullptr)
        : QWidget(parent) {
        setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                       Qt::WindowDoesNotAcceptFocus);
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setAttribute(Qt::WA_DeleteOnClose, false);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(0x25, 0x63, 0xEB));
    }
};

} // namespace

ScrollCaptureController::ScrollCaptureController(LocalizationManager& localization,
                                                 platform::IScreenCapturer& capturer,
                                                 platform::IScrollHelper& scrollHelper,
                                                 QObject* parent)
    : QObject(parent),
      localization_(localization),
      capturer_(capturer),
      scrollHelper_(scrollHelper) {
    settleTimer_.setSingleShot(true);
    connect(&settleTimer_, &QTimer::timeout, this, [this]() {
        if (mode_ == Mode::WaitingInitialSettle) {
            captureInitialFrame();
        } else if (mode_ == Mode::AutoScrolling) {
            onAutoSettleCapture();
        }
    });

    manualPollTimer_.setInterval(kManualPollIntervalMs);
    connect(&manualPollTimer_, &QTimer::timeout, this, &ScrollCaptureController::onManualPollTick);

    inputMonitorTimer_.setInterval(kInputMonitorIntervalMs);
    connect(&inputMonitorTimer_,
            &QTimer::timeout,
            this,
            &ScrollCaptureController::onInputMonitorTick);
}

ScrollCaptureController::~ScrollCaptureController() {
    cancelCapture();
}

void ScrollCaptureController::startScrollCapture(core::PhysicalRect targetRect,
                                                 core::MonitorDescriptor activeMonitor) {
    if (isActive()) {
        cancelCapture();
    }
    if (targetRect.width < 64 || targetRect.height < 64) {
        emit statusNotification(
            localization_.tr(core::TextKey::ScrollHudTitle),
            localization_.tr(core::TextKey::ScrollErrRegionTooSmall),
            true);
        return;
    }

    // Refinement 4: close any previously open ScrollPreviewDialog to free memory immediately.
    emit scrollCaptureStarted();

    stitcher_.reset();
    targetRect_ = targetRect;
    activeMonitor_ = std::move(activeMonitor);
    targetScreen_ = findScreenForMonitor(activeMonitor_);
    consecutiveIdentical_ = 0;
    consecutiveNoOverlap_ = 0;
    hudExcludedFromCapture_ = false;
    mode_ = Mode::WaitingInitialSettle;

    // Clear any stale GetAsyncKeyState(VK_ESCAPE) latch before activating the 50 ms monitor.
    (void)scrollHelper_.consumeEscapeKeyPressed();

    createBordersAndHud();
    inputMonitorTimer_.start();
    settleTimer_.start(kInitialSettleMs);
}

void ScrollCaptureController::createBordersAndHud() {
    destroyBordersAndHud();

    const double dpr = std::max(1.0, activeMonitor_.devicePixelRatio);
    const int thickness = std::max(2, static_cast<int>(std::lround(3.0 * dpr)));
    const core::PhysicalRect monPhys = activeMonitor_.physicalBounds;

    // 4 border strips strictly OUTSIDE targetRect_ (zero overlap even at fractional DPI).
    const std::array<core::PhysicalRect, 4> rawStrips = {{
        // Top
        {targetRect_.left() - thickness,
         targetRect_.top() - thickness,
         targetRect_.width + thickness * 2,
         thickness},
        // Bottom
        {targetRect_.left() - thickness,
         targetRect_.bottom(),
         targetRect_.width + thickness * 2,
         thickness},
        // Left
        {targetRect_.left() - thickness, targetRect_.top(), thickness, targetRect_.height},
        // Right
        {targetRect_.right(), targetRect_.top(), thickness, targetRect_.height},
    }};

    for (std::size_t i = 0; i < rawStrips.size(); ++i) {
        const core::PhysicalRect clamped = rawStrips[i].intersected(monPhys);
        if (clamped.isEmpty()) {
            continue;
        }
        auto* strip = new ScrollBorderStripWidget();
        borderStrips_[i] = strip;
        strip->show();
        // Refinement 2: apply click-through styles, exact Win32 physical geometry, and
        // WDA_EXCLUDEFROMCAPTURE AFTER show() so Qt's initial layout never overwrites bounds.
        const auto nativeId = static_cast<std::uintptr_t>(strip->winId());
        scrollHelper_.applyClickThroughBorderStyles(nativeId);
        (void)scrollHelper_.setWindowPhysicalRect(nativeId, clamped);
        (void)scrollHelper_.setExcludedFromCapture(nativeId);
    }

    // Map targetRect_ to logical desktop coordinates for placing ScrollCaptureHud outside it.
    const int lx1 = activeMonitor_.logicalBounds.x +
                    static_cast<int>(std::floor(
                        activeMonitor_.globalPhysicalToLocalLogicalX(targetRect_.left())));
    const int ly1 = activeMonitor_.logicalBounds.y +
                    static_cast<int>(std::floor(
                        activeMonitor_.globalPhysicalToLocalLogicalY(targetRect_.top())));
    const int lx2 = activeMonitor_.logicalBounds.x +
                    static_cast<int>(std::ceil(
                        activeMonitor_.globalPhysicalToLocalLogicalX(targetRect_.right())));
    const int ly2 = activeMonitor_.logicalBounds.y +
                    static_cast<int>(std::ceil(
                        activeMonitor_.globalPhysicalToLocalLogicalY(targetRect_.bottom())));
    const QRect targetLogical(lx1, ly1, std::max(1, lx2 - lx1), std::max(1, ly2 - ly1));
    const QRect monitorLogical(activeMonitor_.logicalBounds.x,
                               activeMonitor_.logicalBounds.y,
                               activeMonitor_.logicalBounds.width,
                               activeMonitor_.logicalBounds.height);

    hud_ = new ScrollCaptureHud(localization_);
    connect(hud_,
            &ScrollCaptureHud::togglePauseResumeRequested,
            this,
            &ScrollCaptureController::onTogglePauseResume);
    connect(hud_, &ScrollCaptureHud::finishRequested, this, &ScrollCaptureController::finishCapture);
    connect(hud_, &ScrollCaptureHud::cancelRequested, this, &ScrollCaptureController::cancelCapture);

    hud_->setState(ScrollHudState::Starting);
    hud_->positionOutsideRegion(targetLogical, monitorLogical, targetScreen_.data());
    hud_->show();
    hud_->raise();

    // Refinement 2: exclude HUD from BitBlt(CAPTUREBLT) on Win10 2004+ / Win11 so even on
    // maximized windows (where HUD falls back inside targetRect_), it is never captured!
    hudExcludedFromCapture_ =
        scrollHelper_.setExcludedFromCapture(static_cast<std::uintptr_t>(hud_->winId()));
}

void ScrollCaptureController::destroyBordersAndHud() {
    for (auto& strip : borderStrips_) {
        if (strip) {
            strip->hide();
            strip->deleteLater();
            strip.clear();
        }
    }
    if (hud_) {
        hud_->hide();
        hud_->deleteLater();
        hud_.clear();
    }
    hudExcludedFromCapture_ = false;
}

QImage ScrollCaptureController::captureTargetFrameSafely() {
    bool temporarilyHidHud = false;
    if (!hudExcludedFromCapture_ && hud_ && hud_->isVisible()) {
        const auto hudPhys =
            scrollHelper_.windowPhysicalRect(static_cast<std::uintptr_t>(hud_->winId()));
        if (hudPhys.has_value() && !hudPhys->intersected(targetRect_).isEmpty()) {
            hud_->hide();
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
            temporarilyHidHud = true;
        }
    }

    QImage captured = capturer_.capturePhysicalRect(targetRect_);

    if (temporarilyHidHud && hud_) {
        hud_->show();
        hud_->raise();
    }
    return captured;
}

int ScrollCaptureController::computeAdaptiveWheelDelta() const noexcept {
    // Refinement 3: height-adaptive wheel delta prevents overshooting short regions.
    if (targetRect_.height < 450) {
        return -120;
    }
    if (targetRect_.height < 800) {
        return -240;
    }
    return -360;
}

void ScrollCaptureController::refreshHudThumbnail() {
    if (!hud_) {
        return;
    }
    const core::StitchedBgraImage thumb =
        stitcher_.buildDownsampledPreview(kLiveThumbMaxW, kLiveThumbMaxH);
    hud_->updateProgress(stitcher_.width(), stitcher_.totalHeight(), bgraToQImage(thumb));
}

void ScrollCaptureController::captureInitialFrame() {
    if (mode_ != Mode::WaitingInitialSettle) {
        return;
    }

    const QImage frame0 = captureTargetFrameSafely();
    if (frame0.isNull()) {
        emit statusNotification(
            localization_.tr(core::TextKey::ScrollHudTitle),
            localization_.tr(core::TextKey::ScrollErrCaptureFailed),
            true);
        cancelCapture();
        return;
    }

    const auto step = stitcher_.appendFrame(core::BgraFrameView{
        .data = frame0.constBits(),
        .width = frame0.width(),
        .height = frame0.height(),
        .strideBytes = static_cast<int>(frame0.bytesPerLine()),
    });
    if (step.outcome != core::StitchOutcome::FirstFrame) {
        emit statusNotification(
            localization_.tr(core::TextKey::ScrollHudTitle),
            localization_.tr(core::TextKey::ScrollErrCaptureFailed),
            true);
        cancelCapture();
        return;
    }

    refreshHudThumbnail();

    // Place cursor once at target region center so SendInput(MOUSEEVENTF_WHEEL) scrolls it.
    const core::PhysicalPoint center{
        targetRect_.x + targetRect_.width / 2,
        targetRect_.y + targetRect_.height / 2,
    };
    (void)scrollHelper_.moveCursorPhysical(center);

    mode_ = Mode::AutoScrolling;
    if (hud_) {
        hud_->setState(ScrollHudState::AutoScrolling);
    }
    triggerAutoScrollStep();
}

void ScrollCaptureController::triggerAutoScrollStep() {
    if (mode_ != Mode::AutoScrolling) {
        return;
    }

    (void)scrollHelper_.sendMouseWheel(computeAdaptiveWheelDelta());
    settleTimer_.start(kAutoScrollSettleMs);
}

void ScrollCaptureController::onAutoSettleCapture() {
    if (mode_ != Mode::AutoScrolling) {
        return;
    }

    const QImage frame = captureTargetFrameSafely();
    if (frame.isNull()) {
        mode_ = Mode::ManualScrolling;
        if (hud_) {
            hud_->setState(ScrollHudState::ManualScrolling);
        }
        manualPollTimer_.start();
        return;
    }

    const auto step = stitcher_.appendFrame(core::BgraFrameView{
        .data = frame.constBits(),
        .width = frame.width(),
        .height = frame.height(),
        .strideBytes = static_cast<int>(frame.bytesPerLine()),
    });

    switch (step.outcome) {
    case core::StitchOutcome::Stitched:
        consecutiveIdentical_ = 0;
        consecutiveNoOverlap_ = 0;
        refreshHudThumbnail();
        triggerAutoScrollStep();
        break;

    case core::StitchOutcome::Identical:
        ++consecutiveIdentical_;
        if (stitcher_.stitchedFrameCount() <= 1 && consecutiveIdentical_ >= 2) {
            // Automatic non-admin UIPI / focus fallback: switch smoothly to Manual Scroll Mode.
            mode_ = Mode::ManualScrolling;
            if (hud_) {
                hud_->setState(ScrollHudState::ManualScrolling);
            }
            manualPollTimer_.start();
        } else if (stitcher_.stitchedFrameCount() > 1 && consecutiveIdentical_ >= 3) {
            mode_ = Mode::ReachedBottom;
            if (hud_) {
                hud_->setState(ScrollHudState::ReachedBottom);
            }
            manualPollTimer_.start();
        } else {
            triggerAutoScrollStep();
        }
        break;

    case core::StitchOutcome::NoOverlap:
        ++consecutiveNoOverlap_;
        if (consecutiveNoOverlap_ >= 2) {
            mode_ = Mode::ManualScrolling;
            if (hud_) {
                hud_->setState(ScrollHudState::SlowDown);
            }
            manualPollTimer_.start();
        } else {
            triggerAutoScrollStep();
        }
        break;

    case core::StitchOutcome::HeightCapReached:
        refreshHudThumbnail();
        mode_ = Mode::HeightCapReached;
        if (hud_) {
            hud_->setState(ScrollHudState::HeightCapReached);
        }
        break;

    case core::StitchOutcome::FirstFrame:
    case core::StitchOutcome::InvalidInput:
        mode_ = Mode::ManualScrolling;
        if (hud_) {
            hud_->setState(ScrollHudState::ManualScrolling);
        }
        manualPollTimer_.start();
        break;
    }
}

void ScrollCaptureController::onManualPollTick() {
    if (mode_ != Mode::ManualScrolling && mode_ != Mode::Paused && mode_ != Mode::ReachedBottom) {
        return;
    }

    const QImage frame = captureTargetFrameSafely();
    if (frame.isNull()) {
        return;
    }

    const auto step = stitcher_.appendFrame(core::BgraFrameView{
        .data = frame.constBits(),
        .width = frame.width(),
        .height = frame.height(),
        .strideBytes = static_cast<int>(frame.bytesPerLine()),
    });

    switch (step.outcome) {
    case core::StitchOutcome::Stitched:
        consecutiveNoOverlap_ = 0;
        refreshHudThumbnail();
        if (hud_) {
            if (mode_ == Mode::Paused) {
                hud_->setState(ScrollHudState::Paused);
            } else {
                mode_ = Mode::ManualScrolling;
                hud_->setState(ScrollHudState::ManualScrolling);
            }
        }
        break;

    case core::StitchOutcome::NoOverlap:
        if (hud_) {
            hud_->setState(ScrollHudState::SlowDown);
        }
        break;

    case core::StitchOutcome::HeightCapReached:
        refreshHudThumbnail();
        manualPollTimer_.stop();
        mode_ = Mode::HeightCapReached;
        if (hud_) {
            hud_->setState(ScrollHudState::HeightCapReached);
        }
        break;

    case core::StitchOutcome::Identical:
    case core::StitchOutcome::FirstFrame:
    case core::StitchOutcome::InvalidInput:
        break;
    }
}

void ScrollCaptureController::onInputMonitorTick() {
    if (mode_ == Mode::Idle) {
        return;
    }

    // Refinement 3: 50 ms Esc polling works even when the target scrolled app holds focus.
    if (scrollHelper_.consumeEscapeKeyPressed()) {
        cancelCapture();
        return;
    }

    // While auto-scrolling, pause gracefully if user intentionally moves cursor far outside
    // targetRect_ (and not over ScrollCaptureHud) so we never fight the user for cursor control.
    if (mode_ == Mode::AutoScrolling) {
        if (const auto cursorPhys = scrollHelper_.cursorPhysicalPosition()) {
            const core::PhysicalRect paddedTarget{
                targetRect_.x - kCursorLeaveGracePhysicalPx,
                targetRect_.y - kCursorLeaveGracePhysicalPx,
                targetRect_.width + kCursorLeaveGracePhysicalPx * 2,
                targetRect_.height + kCursorLeaveGracePhysicalPx * 2,
            };
            bool overHud = false;
            if (hud_ && hud_->isVisible()) {
                if (const auto hudPhys =
                        scrollHelper_.windowPhysicalRect(static_cast<std::uintptr_t>(hud_->winId()))) {
                    overHud = hudPhys->contains(*cursorPhys);
                }
            }
            if (!paddedTarget.contains(*cursorPhys) && !overHud) {
                settleTimer_.stop();
                mode_ = Mode::Paused;
                if (hud_) {
                    hud_->setState(ScrollHudState::Paused);
                }
                manualPollTimer_.start();
            }
        }
    }
}

void ScrollCaptureController::onTogglePauseResume() {
    if (mode_ == Mode::AutoScrolling) {
        settleTimer_.stop();
        mode_ = Mode::Paused;
        if (hud_) {
            hud_->setState(ScrollHudState::Paused);
        }
        manualPollTimer_.start();
        return;
    }

    if (mode_ == Mode::Paused || mode_ == Mode::ManualScrolling || mode_ == Mode::ReachedBottom) {
        // Refinement 3: re-center cursor inside targetRect_ and reset counters on Resume Auto.
        manualPollTimer_.stop();
        consecutiveIdentical_ = 0;
        consecutiveNoOverlap_ = 0;

        const core::PhysicalPoint center{
            targetRect_.x + targetRect_.width / 2,
            targetRect_.y + targetRect_.height / 2,
        };
        (void)scrollHelper_.moveCursorPhysical(center);

        mode_ = Mode::AutoScrolling;
        if (hud_) {
            hud_->setState(ScrollHudState::AutoScrolling);
        }
        triggerAutoScrollStep();
    }
}

void ScrollCaptureController::finishCapture() {
    if (mode_ == Mode::Idle) {
        return;
    }

    settleTimer_.stop();
    manualPollTimer_.stop();
    inputMonitorTimer_.stop();
    mode_ = Mode::Idle;

    QImage finalImage;
    if (stitcher_.hasFrames()) {
        finalImage = bgraToQImage(stitcher_.finalize());
    }
    QScreen* screen = targetScreen_.data();

    // Immediately release all stitcher buffers, borders, and HUD before opening preview dialog.
    stitcher_.reset();
    destroyBordersAndHud();
    targetScreen_.clear();

    if (!finalImage.isNull()) {
        emit scrollCaptureCompleted(finalImage, screen);
    }
}

void ScrollCaptureController::cancelCapture() {
    if (mode_ == Mode::Idle && !hud_) {
        return;
    }

    settleTimer_.stop();
    manualPollTimer_.stop();
    inputMonitorTimer_.stop();
    mode_ = Mode::Idle;
    consecutiveIdentical_ = 0;
    consecutiveNoOverlap_ = 0;

    stitcher_.reset();
    destroyBordersAndHud();
    targetScreen_.clear();
}

} // namespace aidiediepaste::ui
