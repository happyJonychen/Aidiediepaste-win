#pragma once

#include "core/annotation/AnnotationDocument.h"
#include "core/annotation/AnnotationTypes.h"
#include "core/annotation/CommandStack.h"
#include "core/capture/CaptureSession.h"
#include "platform/IScreenCapturer.h"

#include <QColor>
#include <QImage>
#include <QObject>
#include <QPointer>

#include <chrono>
#include <optional>
#include <vector>

class QScreen;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::platform {
class IClipboardService;
}

namespace aidiediepaste::ui {

class AnnotationStyleBar;
class CaptureActionBar;
class CaptureOverlayWidget;

// Orchestrates capture sessions: screen grab -> per-monitor overlays -> V1 annotations
// (Box / Arrow / Text / Mosaic + Undo/Redo) -> Copy/Save/Cancel -> immediate memory cleanup.
class CaptureController final : public QObject {
    Q_OBJECT

public:
    using Clock = std::chrono::steady_clock;

    CaptureController(core::AppSettings& settings,
                      platform::IScreenCapturer& capturer,
                      platform::IClipboardService& clipboard,
                      QObject* parent = nullptr);
    ~CaptureController() override;

    // Immediate capture triggered directly from WM_HOTKEY (0 ms delay).
    void startCaptureFromHotkey(Clock::time_point hotkeyTriggerTime);

    // Triggered from tray context menu (waits ~180 ms so the popup menu dismisses before BitBlt).
    void startCaptureFromTrayMenu();

    // Immediately ends any active capture session and frees all screen/annotation buffers.
    void endSession();

    [[nodiscard]] bool isSessionActive() const noexcept {
        return session_.isActive() || trayDelayPending_;
    }

    // Waits for any in-flight async PNG/JPEG disk save jobs during application shutdown.
    void waitForPendingSaves();

signals:
    void statusNotification(const QString& title, const QString& message, bool isError);
    void pinImageReady(const QImage& image,
                       const QRect& selectionLogicalDesktop,
                       QScreen* targetScreen);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    enum class TriggerSource {
        Hotkey,
        TrayMenu,
    };

    void beginCaptureNow(Clock::time_point triggerTime, TriggerSource source);
    void loadAnnotationPreferences();
    void syncOverlays();
    void syncCommittedAnnotationsToOverlays();
    void syncPreviewAnnotationToOverlays();
    void updateActionBarPosition();
    void updateUndoRedoUi();
    [[nodiscard]] QImage composeCroppedSelection() const;

    [[nodiscard]] core::PhysicalPoint clampToSelection(core::PhysicalPoint pt) const noexcept;
    [[nodiscard]] double activeDprAt(core::PhysicalPoint pt) const noexcept;
    [[nodiscard]] core::RgbaColor activeRgbaColor() const noexcept;
    [[nodiscard]] CaptureOverlayWidget* overlayContaining(core::PhysicalPoint pt) const noexcept;
    [[nodiscard]] bool hasActiveInlineText() const noexcept;
    [[nodiscard]] bool isEventFromInlineText(const QObject* watched) const noexcept;

    void setActiveTool(core::AnnotationTool tool);
    void commitActiveInlineText();
    void cancelActiveInlineText();
    void cancelActiveStroke();
    void performUndo();
    void performRedo();

    void onPointerPressed(core::PhysicalPoint fallbackPos,
                          int handleRadiusPx,
                          Qt::MouseButton button);
    void onPointerMoved(core::PhysicalPoint fallbackPos);
    void onPointerReleased(core::PhysicalPoint fallbackPos, Qt::MouseButton button);
    void onPointerDoubleClicked(core::PhysicalPoint fallbackPos, Qt::MouseButton button);
    void onFirstOverlayPainted();

    void commitCopy();
    void commitSave();
    void commitPin();
    void recordPerfSample(double captureMs, double firstPaintMs) const;

    core::AppSettings& settings_;
    platform::IScreenCapturer& capturer_;
    platform::IClipboardService& clipboard_;

    core::CaptureSession session_;
    core::AnnotationDocument annotationDoc_;
    core::CommandStack commandStack_;

    core::AnnotationTool activeTool_ = core::AnnotationTool::None;
    QColor annotationColor_{0xEF, 0x44, 0x44};
    int strokeWidthLogical_ = 4;
    int fontSizeLogical_ = 18;
    int mosaicBlockSizePx_ = 12;
    int mosaicBrushWidthLogical_ = 28;
    core::MosaicShape mosaicShape_ = core::MosaicShape::Brush;

    bool isDrawingAnnotation_ = false;
    core::PhysicalPoint annotationDragStart_{};
    std::optional<core::AnnotationItem> activePreviewItem_;

    std::vector<platform::CapturedMonitor> capturedMonitors_;
    std::vector<QPointer<CaptureOverlayWidget>> overlays_;
    QPointer<CaptureActionBar> actionBar_;
    QPointer<AnnotationStyleBar> styleBar_;

    bool trayDelayPending_ = false;
    bool appFilterInstalled_ = false;
    bool firstPaintLogged_ = false;
    TriggerSource triggerSource_ = TriggerSource::Hotkey;
    Clock::time_point triggerTime_{};
    double lastCaptureDurationMs_ = 0.0;
};

} // namespace aidiediepaste::ui
