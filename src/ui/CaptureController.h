#pragma once

#include "core/annotation/AnnotationDocument.h"
#include "core/annotation/AnnotationEditing.h"
#include "core/annotation/AnnotationTypes.h"
#include "core/annotation/AnnotationWheelSizing.h"
#include "core/annotation/ColorUtils.h"
#include "core/annotation/CommandStack.h"
#include "core/capture/CaptureHistory.h"
#include "core/capture/CaptureSession.h"
#include "core/hotkeys/HotkeyBinding.h"
#include "core/ocr/OcrOverlayLayout.h"
#include "core/translation/TranslationTypes.h"
#include "platform/IOcrService.h"
#include "platform/IScreenCapturer.h"
#include "platform/ITranslationService.h"
#include "ui/CaptureHistoryStorage.h"
#include "ui/OverlayTranslationRenderer.h"

#include <QColor>
#include <QImage>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QTimer>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

class QScreen;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::platform {
class IClipboardService;
class IPinWindowHelper;
class ISecretProtector;
class ISubElementDetector;
class IWindowDetector;
}

namespace aidiediepaste::ui {

class ActionTooltip;
class AnnotationStyleBar;
class CaptureActionBar;
class CaptureOcrPanel;
class CaptureOverlayWidget;
class LocalizationManager;

// Orchestrates capture sessions: screen grab -> per-monitor overlays -> V1 annotations
// (Box / Arrow / Text / Mosaic + Undo/Redo) -> Copy/Save/Cancel -> immediate memory cleanup.
class CaptureController final : public QObject {
    Q_OBJECT

public:
    using Clock = std::chrono::steady_clock;

    CaptureController(core::AppSettings& settings,
                      LocalizationManager& localization,
                      platform::IScreenCapturer& capturer,
                      platform::IWindowDetector& windowDetector,
                      platform::ISubElementDetector& subElementDetector,
                      platform::IClipboardService& clipboard,
                      platform::IPinWindowHelper& pinHelper,
                      platform::IOcrService& ocrService,
                      platform::ISecretProtector& secretProtector,
                      platform::ITranslationService& translationService,
                      QObject* parent = nullptr);
    ~CaptureController() override;

    // Immediate capture triggered directly from WM_HOTKEY (0 ms delay).
    void startCaptureFromHotkey(Clock::time_point hotkeyTriggerTime);

    // Triggered from tray context menu (waits ~180 ms so the popup menu dismisses before BitBlt).
    void startCaptureFromTrayMenu();

    // Triggered from Tray -> Color Picker (waits ~180 ms, un-dimmed overlays, zero window/UIA overhead).
    void startColorPickerFromTray();

    // Immediately ends any active capture session and frees all screen/annotation buffers.
    void endSession();

    [[nodiscard]] bool isSessionActive() const noexcept {
        return session_.isActive() || trayDelayPending_;
    }

    // Waits for any in-flight async PNG/JPEG disk save jobs during application shutdown.
    void waitForPendingSaves();

    // Delayed startup cleanup of orphaned history folders from crashed prior runs.
    void scheduleOrphanHistoryCleanup();

    // Removes this run's ephemeral %TEMP% history folder (call after QThreadPool::waitForDone()).
    void cleanupHistoryStorage();

    // Applies updated in-capture history shortcuts live (without restarting or Win32 registration).
    void setCaptureShortcuts(const core::CaptureShortcutSet& shortcuts);

signals:
    void statusNotification(const QString& title, const QString& message, bool isError);
    void pinImageReady(const QImage& image,
                       const QRect& selectionLogicalDesktop,
                       QScreen* targetScreen);
    void scrollCaptureRequested(core::PhysicalRect targetRect,
                                core::MonitorDescriptor activeMonitor);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    enum class TriggerSource {
        Hotkey,
        TrayMenu,
        ColorPickerTray,
    };

    enum class SelectionComposeMode {
        CleanBase,
        OcrRedacted,
        FullExport,
    };

    struct SessionSlotDraft {
        core::PhysicalRect selection;
        std::vector<core::AnnotationItem> annotations;
    };

    void beginCaptureNow(Clock::time_point triggerTime, TriggerSource source);
    void loadAnnotationPreferences();
    void loadCaptureShortcuts();
    void syncSelectionAndHoverToOverlays();
    void syncOverlays();
    void syncCommittedAnnotationsToOverlays(
        std::optional<core::PhysicalRect> dirtyGlobalPhys = std::nullopt);
    void syncPreviewAnnotationToOverlays();
    void syncSelectionChromeToOverlays();
    void syncStyleBarToState();
    [[nodiscard]] bool isCursorOverFloatingUi() const noexcept;
    void updateEraserVisuals(core::PhysicalPoint globalPos);
    void clearEraserVisualsOnOverlays();
    void applyEraserCapsuleStep(core::PhysicalPoint fromPt, core::PhysicalPoint toPt);
    void cancelActiveErase();
    [[nodiscard]] core::AnnotationTool effectiveStyleTool() const noexcept;
    void updateActionBarPosition();
    void updateUndoRedoUi();
    void updateHistoryBadgeToOverlays();
    void navigateHistoryOlder();
    void navigateHistoryNewer();
    [[nodiscard]] bool switchToHistorySlot(std::uint64_t targetEntryId);
    void recordOrUpdateHistoryBeforeEndSession();
    void cancelPendingSubElementScan();
    void refreshLiveHover();
    void requestSubElementsForHoveredWindowIfNeeded(core::PhysicalPoint cursorPos);
    void refreshHoverCursors(core::PhysicalPoint globalPos);
    [[nodiscard]] int annotationHitMarginPhysical(core::PhysicalPoint pt) const noexcept;
    [[nodiscard]] int annotationHandleRadiusPhysical(core::PhysicalPoint pt) const noexcept;
    [[nodiscard]] CaptureOverlayWidget* badgeOwnerForRect(
        core::PhysicalRect activeRect) const noexcept;
    [[nodiscard]] QImage composeCroppedSelection(
        SelectionComposeMode mode = SelectionComposeMode::FullExport) const;

    [[nodiscard]] core::PhysicalPoint clampToSelection(core::PhysicalPoint pt) const noexcept;
    [[nodiscard]] double activeDprAt(core::PhysicalPoint pt) const noexcept;
    [[nodiscard]] core::RgbaColor activeRgbaColor() const noexcept;
    [[nodiscard]] CaptureOverlayWidget* overlayContaining(core::PhysicalPoint pt) const noexcept;
    [[nodiscard]] QRect physicalRectToDesktopLogical(const core::MonitorDescriptor& targetMon,
                                                     core::PhysicalRect physRect,
                                                     QRect* outMonitorLogical = nullptr,
                                                     QScreen** outScreen = nullptr) const;
    [[nodiscard]] CaptureOverlayWidget* activeInlineTextOverlay() const noexcept;
    [[nodiscard]] bool hasActiveInlineText() const noexcept;
    [[nodiscard]] bool isEventFromOverlay(const QObject* watched) const noexcept;

    void setActiveTool(core::AnnotationTool tool);
    void beginReEditText(std::size_t index, CaptureOverlayWidget* fallbackOverlay);
    void commitActiveInlineText();
    void cancelActiveInlineText();
    void cancelActiveStroke();
    void cancelActiveAnnotationEdit();
    void clearSelectedAnnotation(bool updateUi = true);
    void deleteSelectedAnnotation();
    void applyStyleToSelectedAnnotation(
        const std::optional<QColor>& newColor,
        std::optional<int> newStrokeLogical,
        std::optional<int> newFontLogical,
        std::optional<core::ArrowLinePreset> newArrowPreset = std::nullopt,
        std::optional<core::TextFormatStyle> newTextFormat = std::nullopt,
        std::uint64_t coalesceKey = 0);
    void validateSelectionAfterHistoryChange();
    void performUndo();
    void performRedo();
    void onOverlayWheel(CaptureOverlayWidget* sourceOverlay,
                        core::PhysicalPoint fallbackPos,
                        QPointF localLogicalPos,
                        int angleDeltaY,
                        bool* handled);
    void clearAllWheelIndicators();
    void resetWheelEditState() noexcept;
    [[nodiscard]] std::uint64_t nextOrActiveWheelCoalesceKey(std::size_t targetIndex);
    void resetColorDragCoalesceState() noexcept;
    [[nodiscard]] std::uint64_t nextOrActiveColorDragCoalesceKey(std::size_t targetIndex);
    void applyColorPreview(const QColor& color);
    void applyColorCommit(const QColor& color);
    void restoreFocusAfterStyleInput();
    [[nodiscard]] bool isColorMagnifierActive() const noexcept;
    [[nodiscard]] QString currentMagnifierHintText() const;
    void updateMagnifierAtCursor(core::PhysicalPoint globalPos);
    void clearMagnifierOnOverlays();
    void toggleColorPickerFormat();
    void commitColorPickToClipboard(core::PhysicalPoint globalPos);
    void beginEyedropperMode();
    void exitEyedropperMode(bool applyPickedColor, std::optional<QColor> pickedColor);
    void scheduleWheelSettingsSave();
    void flushPendingWheelSettings();

    void onPointerPressed(core::PhysicalPoint fallbackPos,
                          int handleRadiusPx,
                          Qt::MouseButton button);
    void onPointerMoved(core::PhysicalPoint fallbackPos);
    void onPointerReleased(core::PhysicalPoint fallbackPos, Qt::MouseButton button);
    void onPointerDoubleClicked(core::PhysicalPoint fallbackPos, Qt::MouseButton button);
    void onOverlayPointerLeft(CaptureOverlayWidget* sourceOverlay);
    void onFirstOverlayPainted();

    void commitCopy();
    void commitCopyAsFile();
    void commitSave();
    void commitPin();
    void commitOcr();
    void commitScrollCapture();
    void repositionOcrPanel();
    void closeOcrPanel(bool restoreOverlayFocus);
    void restoreFocusToActiveOverlay();
    void handleOcrRecognitionFinished(std::uint64_t generation, platform::OcrResultData result);
    void startCaptureTranslation(const QString& sourceText,
                                 core::TranslationTargetLanguage targetLang);
    void handleCaptureTranslationFinished(std::uint64_t generation,
                                          platform::TranslationResult result);
    void handleCaptureOverlayToggled(bool enabled, core::TranslationTargetLanguage targetLang);
    void handleCaptureBatchTranslationFinished(std::uint64_t generation,
                                               platform::BatchTranslationResult result);
    void pushOverlayPatchesToOverlays();
    void clearOverlayTranslation(bool clearCache);
    void cancelCaptureTranslation();
    void recordPerfSample(double captureMs, double windowSnapshotMs, double firstPaintMs) const;

    core::AppSettings& settings_;
    LocalizationManager& localization_;
    platform::IScreenCapturer& capturer_;
    platform::IWindowDetector& windowDetector_;
    platform::ISubElementDetector& subElementDetector_;
    platform::IClipboardService& clipboard_;
    platform::IPinWindowHelper& pinHelper_;
    platform::IOcrService& ocrService_;
    platform::ISecretProtector& secretProtector_;
    platform::ITranslationService& translationService_;

    core::CaptureSession session_;
    core::AnnotationDocument annotationDoc_;
    core::CommandStack commandStack_;

    core::AnnotationTool activeTool_ = core::AnnotationTool::None;
    QColor annotationColor_{0xEF, 0x44, 0x44};
    std::vector<core::RgbaColor> recentCustomColors_;
    core::ColorCopyFormat colorPickerFormat_ = core::ColorCopyFormat::Hex;
    bool standaloneColorPickerActive_ = false;
    bool eyedropperActive_ = false;
    bool eyedropperHadInlineText_ = false;
    bool eyedropperHadOcrPanel_ = false;
    bool suppressNextLeftRelease_ = false;
    int strokeWidthLogical_ = 4;
    core::ArrowLinePreset arrowLinePreset_ = core::ArrowLinePreset::SolidArrow;
    core::TextFormatStyle textFormat_{};
    int fontSizeLogical_ = core::kDefaultAnnotationFontSizePx;
    int mosaicBlockSizePx_ = 12;
    int mosaicBrushWidthLogical_ = 28;
    core::MosaicShape mosaicShape_ = core::MosaicShape::Brush;
    int eraserWidthLogical_ = core::kDefaultEraserDiameterPx;

    bool isDrawingAnnotation_ = false;
    core::PhysicalPoint annotationDragStart_{};
    std::optional<core::AnnotationItem> activePreviewItem_;

    bool isErasing_ = false;
    bool eraserModifiedAny_ = false;
    core::PhysicalPoint lastEraserPos_{};
    std::vector<core::AnnotationItem> eraserBeforeItems_;
    core::PhysicalRect eraserGestureDirtyBounds_;

    std::optional<std::size_t> selectedAnnotationIndex_;
    std::optional<std::size_t> hiddenAnnotationIndex_;
    std::optional<std::size_t> reEditingTextIndex_;
    std::optional<core::TextAnnotation> reEditingTextOriginal_;

    bool isEditingAnnotation_ = false;
    core::AnnotationHandle editingAnnotationHandle_ = core::AnnotationHandle::None;
    core::PhysicalPoint editingDragStart_{};
    std::optional<core::AnnotationItem> editingOriginalItem_;

    std::vector<platform::CapturedMonitor> capturedMonitors_;
    std::vector<QImage> liveCapturedImages_;
    std::vector<QPointer<CaptureOverlayWidget>> overlays_;
    QPointer<ActionTooltip> tooltip_;
    QPointer<CaptureActionBar> actionBar_;
    QPointer<AnnotationStyleBar> styleBar_;
    QPointer<CaptureOcrPanel> ocrPanel_;
    std::uint64_t ocrRequestGeneration_ = 0;
    bool captureOcrInFlight_ = false;
    std::uint64_t translationRequestGeneration_ = 0;
    bool captureTranslationInFlight_ = false;
    std::uint64_t lastCompletedOcrGen_ = 0;
    core::PhysicalRect lastOcrSelectionPhys_;
    std::vector<core::OcrTextLineBox> lastOcrTextLines_;
    std::vector<core::OverlayParagraphBlock> overlayPendingBlocks_;
    core::TranslationTargetLanguage overlayPendingTargetLang_ =
        core::TranslationTargetLanguage::AutoZhEn;
    std::vector<OverlayTranslatedPatch> overlayTranslationPatches_;
    bool overlayTranslationEnabled_ = false;
    std::uint64_t overlayCacheOcrGen_ = 0;
    core::TranslationTargetLanguage overlayCacheTargetLang_ =
        core::TranslationTargetLanguage::AutoZhEn;
    core::TranslationTargetLanguage overlayCacheResolvedTarget_ =
        core::TranslationTargetLanguage::SimplifiedChinese;
    QString overlayCacheCombinedText_;

    // Run-scoped disk-backed capture history (metadata & editable vector annotations only in RAM)
    core::CaptureHistoryStore historyStore_;
    CaptureHistoryStorage historyStorage_;
    core::CaptureHistoryNavigator historyNav_;
    std::unordered_map<std::uint64_t, SessionSlotDraft> sessionDrafts_;

    // In-capture local history navigation shortcuts (never registered via Win32 RegisterHotKey)
    core::CaptureShortcutSet captureShortcuts_;
    core::ParsedHotkey historyPrevShortcut_;
    core::ParsedHotkey historyNextShortcut_;

    // Per-session Tier 2 async sub-element scan tracking
    std::uint64_t subElementSessionGen_ = 0;
    bool subElementScanInFlight_ = false;

    bool trayDelayPending_ = false;
    bool appFilterInstalled_ = false;
    bool forwardingToInlineText_ = false;
    bool firstPaintLogged_ = false;
    core::WheelNotchAccumulator wheelAccumulator_;
    std::uint64_t wheelCoalesceSeq_ = 0;
    std::uint64_t activeWheelCoalesceKey_ = 0;
    std::optional<std::size_t> activeWheelCoalesceIndex_;
    std::uint64_t activeColorCoalesceKey_ = 0;
    std::optional<std::size_t> activeColorCoalesceIndex_;
    Clock::time_point lastWheelEditTime_{};
    QTimer wheelSettingsSaveTimer_;
    bool wheelSettingsDirty_ = false;
    TriggerSource triggerSource_ = TriggerSource::Hotkey;
    Clock::time_point triggerTime_{};
    double lastCaptureDurationMs_ = 0.0;
    double lastWindowSnapshotDurationMs_ = 0.0;
    std::size_t lastWindowCandidateCount_ = 0;
};

} // namespace aidiediepaste::ui
