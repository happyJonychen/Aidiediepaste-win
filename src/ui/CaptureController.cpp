#include "ui/CaptureController.h"

#include "core/annotation/AnnotationEraser.h"
#include "core/annotation/ColorUtils.h"
#include "core/capture/CaptureKeyRouting.h"
#include "core/config/AppSettings.h"
#include "platform/IClipboardService.h"
#include "platform/IPinWindowHelper.h"
#include "platform/ISecretProtector.h"
#include "platform/ISubElementDetector.h"
#include "platform/IWindowDetector.h"
#include "ui/ActionTooltip.h"
#include "ui/AnnotationRenderer.h"
#include "ui/AnnotationStyleBar.h"
#include "ui/CaptureActionBar.h"
#include "ui/CaptureOcrPanel.h"
#include "ui/CaptureOverlayWidget.h"
#include "ui/CaptureShortcutQt.h"
#include "ui/CaptureToolbarTheme.h"
#include "ui/ClipboardFileHelper.h"
#include "ui/ImageSaveHelper.h"
#include "ui/InlineTextEditor.h"
#include "ui/LocalizationManager.h"
#include "ui/MosaicCache.h"
#include "ui/QtScreenUtils.h"
#include "ui/TranslationUiHelper.h"

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QCursor>
#include <QDateTime>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMetaObject>
#include <QPainter>
#include <QScreen>
#include <QSignalBlocker>
#include <QThreadPool>
#include <QTimer>
#include <QWindow>
#include <QtLogging>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <memory>

namespace aidiediepaste::ui {
namespace {

constexpr int kTrayMenuDismissDelayMs = 180;
constexpr int kMosaicPointThinningSq = 4; // >= 2 physical px between consecutive brush points
constexpr int kWheelCoalesceWindowMs = 1200;
constexpr int kWheelSettingsSaveDebounceMs = 250;

} // namespace

CaptureController::CaptureController(core::AppSettings& settings,
                                     LocalizationManager& localization,
                                     platform::IScreenCapturer& capturer,
                                     platform::IWindowDetector& windowDetector,
                                     platform::ISubElementDetector& subElementDetector,
                                     platform::IClipboardService& clipboard,
                                     platform::IPinWindowHelper& pinHelper,
                                     platform::IOcrService& ocrService,
                                     platform::ISecretProtector& secretProtector,
                                     platform::ITranslationService& translationService,
                                     QObject* parent)
    : QObject(parent),
      settings_(settings),
      localization_(localization),
      capturer_(capturer),
      windowDetector_(windowDetector),
      subElementDetector_(subElementDetector),
      clipboard_(clipboard),
      pinHelper_(pinHelper),
      ocrService_(ocrService),
      secretProtector_(secretProtector),
      translationService_(translationService) {
    loadAnnotationPreferences();
    loadCaptureShortcuts();
    wheelSettingsSaveTimer_.setSingleShot(true);
    connect(&wheelSettingsSaveTimer_,
            &QTimer::timeout,
            this,
            &CaptureController::flushPendingWheelSettings);
    connect(&localization_, &LocalizationManager::languageChanged, this, [this]() {
        if (session_.isActive() && historyNav_.isViewingHistory()) {
            updateHistoryBadgeToOverlays();
        }
        if (session_.isActive() && isColorMagnifierActive()) {
            updateMagnifierAtCursor(capturer_.currentCursorPhysicalPos());
        }
    });
}

CaptureController::~CaptureController() {
    endSession();
}

void CaptureController::loadAnnotationPreferences() {
    const QColor savedColor(settings_.annotationColor());
    if (savedColor.isValid()) {
        annotationColor_ = savedColor;
    }
    recentCustomColors_ = settings_.recentCustomAnnotationColors();
    colorPickerFormat_ = settings_.colorPickerFormat();
    strokeWidthLogical_ = settings_.annotationStrokeWidth();
    arrowLinePreset_ = settings_.annotationArrowLinePreset();
    textFormat_ = settings_.annotationTextFormat();
    fontSizeLogical_ = settings_.annotationFontSize();
    mosaicBlockSizePx_ = settings_.annotationMosaicBlockSize();
    mosaicBrushWidthLogical_ = settings_.annotationMosaicBrushWidth();
    mosaicShape_ = (settings_.annotationMosaicShape() == QStringLiteral("rect"))
                       ? core::MosaicShape::Rect
                       : core::MosaicShape::Brush;
    eraserWidthLogical_ = settings_.annotationEraserWidth();
}

void CaptureController::loadCaptureShortcuts() {
    setCaptureShortcuts(settings_.captureShortcuts());
}

void CaptureController::setCaptureShortcuts(const core::CaptureShortcutSet& shortcuts) {
    core::CaptureShortcutSet effective{};
    const auto fullCheck = core::validateCaptureShortcutSet(shortcuts);
    if (fullCheck.ok) {
        effective = fullCheck.normalized;
    } else {
        // Resilient fallback if settings.ini was hand-edited with an invalid or reserved value:
        // preserve any independently valid non-reserved slot and disable the invalid one.
        const auto prevOnly =
            core::validateCaptureShortcutSet(core::CaptureShortcutSet{shortcuts.historyPrev, ""});
        effective.historyPrev = prevOnly.ok ? prevOnly.normalized.historyPrev : std::string{};

        const auto nextOnly =
            core::validateCaptureShortcutSet(core::CaptureShortcutSet{"", shortcuts.historyNext});
        if (nextOnly.ok && (nextOnly.normalized.historyNext.empty() ||
                            nextOnly.normalized.historyNext != effective.historyPrev)) {
            effective.historyNext = nextOnly.normalized.historyNext;
        } else {
            effective.historyNext.clear();
        }
    }

    captureShortcuts_ = std::move(effective);
    historyPrevShortcut_ = core::parseAndNormalizeCaptureShortcut(captureShortcuts_.historyPrev);
    historyNextShortcut_ = core::parseAndNormalizeCaptureShortcut(captureShortcuts_.historyNext);

    if (session_.isActive() && historyNav_.isViewingHistory()) {
        updateHistoryBadgeToOverlays();
    }
}

void CaptureController::startCaptureFromHotkey(Clock::time_point hotkeyTriggerTime) {
    if (session_.isActive() || trayDelayPending_) {
        return;
    }
    beginCaptureNow(hotkeyTriggerTime, TriggerSource::Hotkey);
}

void CaptureController::startCaptureFromTrayMenu() {
    if (session_.isActive() || trayDelayPending_) {
        return;
    }
    trayDelayPending_ = true;
    QTimer::singleShot(kTrayMenuDismissDelayMs, this, [this]() {
        trayDelayPending_ = false;
        if (!session_.isActive()) {
            beginCaptureNow(Clock::now(), TriggerSource::TrayMenu);
        }
    });
}

void CaptureController::startColorPickerFromTray() {
    if (session_.isActive() || trayDelayPending_) {
        return;
    }
    trayDelayPending_ = true;
    QTimer::singleShot(kTrayMenuDismissDelayMs, this, [this]() {
        trayDelayPending_ = false;
        if (!session_.isActive()) {
            beginCaptureNow(Clock::now(), TriggerSource::ColorPickerTray);
        }
    });
}

void CaptureController::beginCaptureNow(Clock::time_point triggerTime, TriggerSource source) {
    if (!session_.beginCapture()) {
        return;
    }

    cancelPendingSubElementScan();
    loadAnnotationPreferences();
    loadCaptureShortcuts();
    standaloneColorPickerActive_ = (source == TriggerSource::ColorPickerTray);
    eyedropperActive_ = false;
    eyedropperHadInlineText_ = false;
    eyedropperHadOcrPanel_ = false;
    suppressNextLeftRelease_ = false;
    forwardingToInlineText_ = false;
    annotationDoc_.clear();
    commandStack_.clear();
    activeTool_ = core::AnnotationTool::None;
    isDrawingAnnotation_ = false;
    activePreviewItem_.reset();
    isErasing_ = false;
    eraserModifiedAny_ = false;
    eraserBeforeItems_.clear();
    eraserGestureDirtyBounds_ = {};
    selectedAnnotationIndex_.reset();
    hiddenAnnotationIndex_.reset();
    reEditingTextIndex_.reset();
    reEditingTextOriginal_.reset();
    isEditingAnnotation_ = false;
    editingAnnotationHandle_ = core::AnnotationHandle::None;
    editingOriginalItem_.reset();
    resetWheelEditState();
    resetColorDragCoalesceState();
    historyNav_.resetToLive();
    sessionDrafts_.clear();
    liveCapturedImages_.clear();

    triggerSource_ = source;
    triggerTime_ = triggerTime;
    firstPaintLogged_ = false;

    auto result = capturer_.captureAllMonitors();
    const auto captureDone = Clock::now();
    lastCaptureDurationMs_ =
        std::chrono::duration<double, std::milli>(captureDone - triggerTime_).count();

    if (!result.ok || result.monitors.empty()) {
        session_.finishSession();
        emit statusNotification(
            localization_.tr(core::TextKey::NotifyCaptureFailedTitle),
            result.errorMessage.empty()
                ? localization_.tr(core::TextKey::NotifyCaptureFailedFallback)
                : QString::fromUtf8(result.errorMessage.data(),
                                    static_cast<qsizetype>(result.errorMessage.size())),
            true);
        return;
    }

    capturedMonitors_ = std::move(result.monitors);
    liveCapturedImages_.reserve(capturedMonitors_.size());
    for (const auto& mon : capturedMonitors_) {
        liveCapturedImages_.push_back(mon.image);
    }

    std::vector<core::MonitorDescriptor> descriptors;
    descriptors.reserve(capturedMonitors_.size());
    for (const auto& mon : capturedMonitors_) {
        descriptors.push_back(mon.descriptor);
    }

    // Single top-level window snapshot at capture entry BEFORE overlays are created/shown.
    // Skipped completely in standalone Color Picker mode for instant zero-overhead startup.
    std::vector<core::WindowCandidate> windowCandidates;
    if (!standaloneColorPickerActive_) {
        const auto snapStart = Clock::now();
        windowCandidates = windowDetector_.snapshotVisibleWindows(descriptors);
        const auto snapDone = Clock::now();
        lastWindowSnapshotDurationMs_ =
            std::chrono::duration<double, std::milli>(snapDone - snapStart).count();
        lastWindowCandidateCount_ = windowCandidates.size();
    } else {
        lastWindowSnapshotDurationMs_ = 0.0;
        lastWindowCandidateCount_ = 0;
    }

    if (!session_.onMonitorsCaptured(std::move(descriptors))) {
        endSession();
        return;
    }

    session_.setWindowHoverEnabled(!standaloneColorPickerActive_);
    if (!standaloneColorPickerActive_) {
        session_.setWindowCandidates(std::move(windowCandidates));
    }

    if (qApp != nullptr && !appFilterInstalled_) {
        qApp->installEventFilter(this);
        appFilterInstalled_ = true;
    }

    const core::PhysicalPoint cursorPos = capturer_.currentCursorPhysicalPos();
    if (!standaloneColorPickerActive_) {
        // Zero-wiggle initial hover: highlight window under cursor before first overlay paint.
        session_.updateHoverWindow(cursorPos);
    }
    const core::MonitorDescriptor* cursorMonitor = session_.monitorAt(cursorPos);

    CaptureOverlayWidget* focusTarget = nullptr;
    overlays_.reserve(capturedMonitors_.size());

    for (const auto& captured : capturedMonitors_) {
        QScreen* targetScreen = findBestQtScreenForDescriptor(captured.descriptor);
        auto* overlay = new CaptureOverlayWidget(
            captured.descriptor, captured.image, targetScreen, &pinHelper_);
        connect(overlay,
                &CaptureOverlayWidget::pointerPressed,
                this,
                &CaptureController::onPointerPressed);
        connect(overlay,
                &CaptureOverlayWidget::pointerMoved,
                this,
                &CaptureController::onPointerMoved);
        connect(overlay,
                &CaptureOverlayWidget::pointerReleased,
                this,
                &CaptureController::onPointerReleased);
        connect(overlay,
                &CaptureOverlayWidget::pointerDoubleClicked,
                this,
                &CaptureController::onPointerDoubleClicked);
        connect(overlay,
                &CaptureOverlayWidget::pointerLeft,
                this,
                &CaptureController::onOverlayPointerLeft);
        connect(overlay,
                &CaptureOverlayWidget::wheelScrolled,
                this,
                &CaptureController::onOverlayWheel);
        connect(overlay,
                &CaptureOverlayWidget::inlineTextCommitRequested,
                this,
                &CaptureController::commitActiveInlineText);
        connect(overlay,
                &CaptureOverlayWidget::inlineTextCancelRequested,
                this,
                &CaptureController::cancelActiveInlineText);
        connect(overlay,
                &CaptureOverlayWidget::firstPaintCompleted,
                this,
                &CaptureController::onFirstOverlayPainted);

        if (standaloneColorPickerActive_) {
            overlay->setStandaloneColorPickerMode(true);
            overlay->setCursor(Qt::CrossCursor);
        }

        overlays_.push_back(overlay);
        if (cursorMonitor != nullptr &&
            captured.descriptor.id == cursorMonitor->id &&
            captured.descriptor.physicalBounds == cursorMonitor->physicalBounds) {
            focusTarget = overlay;
        } else if (focusTarget == nullptr && captured.descriptor.isPrimary) {
            focusTarget = overlay;
        }
    }

    if (focusTarget == nullptr && !overlays_.empty()) {
        focusTarget = overlays_.front();
    }

    if (!standaloneColorPickerActive_) {
        tooltip_ = new ActionTooltip();
        tooltip_->hide();

        actionBar_ = new CaptureActionBar(localization_, tooltip_.data());
        connect(actionBar_,
                &CaptureActionBar::activeToolChanged,
                this,
                &CaptureController::setActiveTool);
        connect(actionBar_, &CaptureActionBar::undoRequested, this, &CaptureController::performUndo);
        connect(actionBar_, &CaptureActionBar::redoRequested, this, &CaptureController::performRedo);
        connect(actionBar_, &CaptureActionBar::pinRequested, this, &CaptureController::commitPin);
        connect(actionBar_, &CaptureActionBar::ocrRequested, this, &CaptureController::commitOcr);
        connect(actionBar_,
                &CaptureActionBar::scrollCaptureRequested,
                this,
                &CaptureController::commitScrollCapture);
        connect(actionBar_, &CaptureActionBar::copyRequested, this, &CaptureController::commitCopy);
        connect(actionBar_,
                &CaptureActionBar::copyAsFileRequested,
                this,
                &CaptureController::commitCopyAsFile);
        connect(actionBar_, &CaptureActionBar::saveRequested, this, &CaptureController::commitSave);
        connect(actionBar_, &CaptureActionBar::cancelRequested, this, &CaptureController::endSession);
        actionBar_->hide();

        styleBar_ = new AnnotationStyleBar(localization_, tooltip_.data());
        styleBar_->setSelectedColor(annotationColor_);
        styleBar_->setRecentCustomColors(recentCustomColors_);
        styleBar_->setSelectedStrokeWidth(strokeWidthLogical_);
        styleBar_->setSelectedArrowLinePreset(arrowLinePreset_);
        styleBar_->setSelectedTextFormat(textFormat_);
        styleBar_->setSelectedFontSize(fontSizeLogical_);
        styleBar_->setSelectedMosaicShape(mosaicShape_);
        styleBar_->setSelectedMosaicBlockSize(mosaicBlockSizePx_);
        styleBar_->setSelectedMosaicBrushWidth(mosaicBrushWidthLogical_);
        styleBar_->setSelectedEraserWidth(eraserWidthLogical_);

        connect(styleBar_,
                &AnnotationStyleBar::colorPreviewChanged,
                this,
                &CaptureController::applyColorPreview);
        connect(styleBar_,
                &AnnotationStyleBar::colorSelected,
                this,
                &CaptureController::applyColorCommit);
        connect(styleBar_,
                &AnnotationStyleBar::hexInputFinished,
                this,
                &CaptureController::restoreFocusAfterStyleInput);
        connect(styleBar_,
                &AnnotationStyleBar::eyedropperRequested,
                this,
                &CaptureController::beginEyedropperMode);
        connect(styleBar_, &AnnotationStyleBar::strokeWidthSelected, this, [this](int widthPx) {
            strokeWidthLogical_ = widthPx;
            settings_.setAnnotationStrokeWidth(widthPx);
            if (hasActiveInlineText()) {
                return;
            }
            if (selectedAnnotationIndex_.has_value()) {
                applyStyleToSelectedAnnotation(std::nullopt, widthPx, std::nullopt);
            }
        });
        connect(styleBar_,
                &AnnotationStyleBar::arrowLinePresetSelected,
                this,
                [this](core::ArrowLinePreset preset) {
                    arrowLinePreset_ = preset;
                    settings_.setAnnotationArrowLinePreset(preset);
                    if (hasActiveInlineText()) {
                        return;
                    }
                    if (selectedAnnotationIndex_.has_value()) {
                        applyStyleToSelectedAnnotation(
                            std::nullopt, std::nullopt, std::nullopt, preset);
                    }
                });
        connect(styleBar_,
                &AnnotationStyleBar::textFormatChanged,
                this,
                [this](core::TextFormatStyle format) {
                    textFormat_ = format;
                    settings_.setAnnotationTextFormat(format);
                    if (hasActiveInlineText()) {
                        for (auto& overlay : overlays_) {
                            if (overlay && overlay->hasInlineTextEditor()) {
                                overlay->updateInlineTextStyle(
                                    annotationColor_, fontSizeLogical_, textFormat_);
                                overlay->focusInlineTextEditor();
                            }
                        }
                        return;
                    }
                    if (selectedAnnotationIndex_.has_value()) {
                        applyStyleToSelectedAnnotation(
                            std::nullopt, std::nullopt, std::nullopt, std::nullopt, format);
                    }
                });
        connect(styleBar_, &AnnotationStyleBar::fontSizeSelected, this, [this](int sizePx) {
            fontSizeLogical_ = core::clampAnnotationFontSize(sizePx);
            settings_.setAnnotationFontSize(fontSizeLogical_);
            // Safeguard 1: prioritize active InlineTextEditor before mutating committed item.
            if (hasActiveInlineText()) {
                for (auto& overlay : overlays_) {
                    if (overlay && overlay->hasInlineTextEditor()) {
                        overlay->updateInlineTextStyle(annotationColor_, fontSizeLogical_, textFormat_);
                        overlay->focusInlineTextEditor();
                    }
                }
                return;
            }
            if (selectedAnnotationIndex_.has_value()) {
                applyStyleToSelectedAnnotation(std::nullopt, std::nullopt, fontSizeLogical_);
            }
        });
        connect(styleBar_,
                &AnnotationStyleBar::numericInputFinished,
                this,
                &CaptureController::restoreFocusAfterStyleInput);
        connect(styleBar_,
                &AnnotationStyleBar::mosaicShapeSelected,
                this,
                [this](core::MosaicShape shape) {
                    mosaicShape_ = shape;
                    settings_.setAnnotationMosaicShape(shape == core::MosaicShape::Rect
                                                           ? QStringLiteral("rect")
                                                           : QStringLiteral("brush"));
                    updateActionBarPosition();
                });
        connect(styleBar_, &AnnotationStyleBar::mosaicBlockSizeSelected, this, [this](int blockPx) {
            mosaicBlockSizePx_ = blockPx;
            settings_.setAnnotationMosaicBlockSize(blockPx);
        });
        connect(styleBar_, &AnnotationStyleBar::mosaicBrushWidthSelected, this, [this](int brushPx) {
            mosaicBrushWidthLogical_ = brushPx;
            settings_.setAnnotationMosaicBrushWidth(brushPx);
        });
        connect(styleBar_, &AnnotationStyleBar::eraserWidthSelected, this, [this](int eraserPx) {
            eraserWidthLogical_ = core::clampEraserDiameter(eraserPx);
            settings_.setAnnotationEraserWidth(eraserWidthLogical_);
            if (session_.isActive() && activeTool_ == core::AnnotationTool::Eraser) {
                updateEraserVisuals(capturer_.currentCursorPhysicalPos());
            }
        });
        styleBar_->hide();

        // Apply initial hovered-window visual before showing so frame 1 highlights immediately.
        syncSelectionAndHoverToOverlays();
    }

    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->show();
        }
    }

    // Re-enforce exact physical monitor bounds on every overlay after show() so mixed-DPI
    // transitions cannot displace a secondary/3rd monitor, then activate the cursor monitor.
    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->enforceExactPhysicalBounds();
        }
    }

    // Show the 11x11 pixel magnifier immediately on frame 1 (zero mouse wiggle required).
    updateMagnifierAtCursor(cursorPos);

    if (focusTarget != nullptr) {
        focusTarget->raise();
        focusTarget->activateWindow();
        focusTarget->setFocus(Qt::ActiveWindowFocusReason);
    }
}

void CaptureController::endSession() {
    cancelPendingSubElementScan();
    flushPendingWheelSettings();
    resetWheelEditState();
    resetColorDragCoalesceState();

    if (appFilterInstalled_ && qApp != nullptr) {
        qApp->removeEventFilter(this);
        appFilterInstalled_ = false;
    }
    standaloneColorPickerActive_ = false;
    eyedropperActive_ = false;
    eyedropperHadInlineText_ = false;
    eyedropperHadOcrPanel_ = false;
    suppressNextLeftRelease_ = false;
    forwardingToInlineText_ = false;

    isDrawingAnnotation_ = false;
    activePreviewItem_.reset();
    isErasing_ = false;
    eraserModifiedAny_ = false;
    eraserBeforeItems_.clear();
    eraserGestureDirtyBounds_ = {};
    selectedAnnotationIndex_.reset();
    hiddenAnnotationIndex_.reset();
    reEditingTextIndex_.reset();
    reEditingTextOriginal_.reset();
    isEditingAnnotation_ = false;
    editingAnnotationHandle_ = core::AnnotationHandle::None;
    editingOriginalItem_.reset();
    resetWheelEditState();
    activeTool_ = core::AnnotationTool::None;

    if (tooltip_) {
        tooltip_->dismissImmediately();
        tooltip_->deleteLater();
        tooltip_.clear();
    }

    cancelCaptureTranslation();
    clearOverlayTranslation(true);
    lastCompletedOcrGen_ = 0;
    lastOcrSelectionPhys_ = {};
    lastOcrTextLines_.clear();
    if (ocrPanel_) {
        ocrRequestGeneration_ = ocrService_.nextRequestGeneration();
        if (captureOcrInFlight_) {
            captureOcrInFlight_ = false;
            ocrService_.cancelPending(ocrRequestGeneration_);
        }
        ocrPanel_->hide();
        ocrPanel_->deleteLater();
        ocrPanel_.clear();
        ocrService_.releaseIdleResources();
    } else {
        captureOcrInFlight_ = false;
    }

    if (styleBar_) {
        styleBar_->closePresetPopup();
        styleBar_->hide();
        styleBar_->deleteLater();
        styleBar_.clear();
    }

    if (actionBar_) {
        actionBar_->hide();
        actionBar_->deleteLater();
        actionBar_.clear();
    }

    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->hide();
            overlay->releaseBuffers();
            overlay->deleteLater();
        }
    }
    overlays_.clear();
    overlays_.shrink_to_fit();

    // Immediately release full-screen capture buffers, mosaic caches, and annotation history.
    historyNav_.resetToLive();
    sessionDrafts_.clear();
    liveCapturedImages_.clear();
    liveCapturedImages_.shrink_to_fit();
    capturedMonitors_.clear();
    capturedMonitors_.shrink_to_fit();
    annotationDoc_.clear();
    commandStack_.clear();

    session_.finishSession();
}

void CaptureController::waitForPendingSaves() {
    QThreadPool::globalInstance()->waitForDone();
}

void CaptureController::scheduleOrphanHistoryCleanup() {
    historyStorage_.scheduleOrphanCleanup();
}

void CaptureController::cleanupHistoryStorage() {
    historyStorage_.cleanupRunDirectory();
}

CaptureOverlayWidget* CaptureController::activeInlineTextOverlay() const noexcept {
    for (const auto& overlay : overlays_) {
        if (overlay && overlay->hasInlineTextEditor()) {
            return overlay.data();
        }
    }
    return nullptr;
}

bool CaptureController::hasActiveInlineText() const noexcept {
    return activeInlineTextOverlay() != nullptr;
}

bool CaptureController::isEventFromOverlay(const QObject* watched) const noexcept {
    if (watched == nullptr) {
        return false;
    }
    for (const auto& overlay : overlays_) {
        if (!overlay) {
            continue;
        }
        // Match Pass-1 QWidgetWindow* as well as Pass-2 overlay QWidget* / descendants.
        if (overlay->windowHandle() != nullptr && watched == overlay->windowHandle()) {
            return true;
        }
        for (const QObject* cur = watched; cur != nullptr; cur = cur->parent()) {
            if (cur == overlay.data()) {
                return true;
            }
        }
    }
    return false;
}

bool CaptureController::eventFilter(QObject* watched, QEvent* event) {
    if (!session_.isActive() || event == nullptr) {
        return false;
    }

    if (event->type() == QEvent::ApplicationDeactivate) {
        if (styleBar_) {
            if (styleBar_->isNumericInputOpen()) {
                styleBar_->commitNumericInput();
            }
            if (styleBar_->isHexInputOpen()) {
                styleBar_->commitHexInput(false);
            }
            if (styleBar_->hasOpenPopup()) {
                styleBar_->closeActivePopup();
            }
        }
        return false;
    }

    if (event->type() == QEvent::MouseButtonPress) {
        if (styleBar_ && styleBar_->isNumericInputOpen()) {
            if (styleBar_->isNumericInputWidget(watched)) {
                return false;
            }
            const bool clickedOverlay = isEventFromOverlay(watched);
            CaptureOverlayWidget* textHost = activeInlineTextOverlay();
            const bool clickedInlineText =
                (textHost != nullptr && textHost->isInlineTextWidget(watched));
            styleBar_->commitNumericInput();
            // Absorb bare canvas click so committing the custom font size never starts a stray stroke.
            if (clickedOverlay && !clickedInlineText) {
                return true;
            }
            return false;
        }
        if (styleBar_ && styleBar_->isHexInputOpen()) {
            if (styleBar_->isHexInputWidget(watched)) {
                return false;
            }
            // Commit & close Hex editor without mid-click focus steal, then fall through to
            // hasOpenPopup() so clicks inside ColorPalettePopup work in one click while canvas
            // clicks dismiss the palette and absorb the press.
            styleBar_->commitHexInput(false);
        }
        if (styleBar_ && styleBar_->hasOpenPopup()) {
            core::CapturePopupMouseTarget popupTarget =
                core::CapturePopupMouseTarget::OtherToolbarOrApp;
            if (styleBar_->isActivePopupSurface(watched)) {
                popupTarget = core::CapturePopupMouseTarget::PopupSurface;
            } else if (styleBar_->isActivePopupTrigger(watched, event)) {
                popupTarget = core::CapturePopupMouseTarget::ActiveTrigger;
            } else if (isEventFromOverlay(watched)) {
                popupTarget = core::CapturePopupMouseTarget::OverlayCanvas;
            }

            switch (core::routeCapturePopupMousePress(true, popupTarget)) {
            case core::CapturePopupMouseDecision::NoPopupOpen:
            case core::CapturePopupMouseDecision::KeepPopupAndPass:
                return false;
            case core::CapturePopupMouseDecision::DismissAndAbsorb:
                styleBar_->closeActivePopup();
                return true;
            case core::CapturePopupMouseDecision::DismissAndPassThrough:
                styleBar_->closeActivePopup();
                return false;
            }
        }
        return false;
    }

    if (event->type() != QEvent::KeyPress) {
        return false;
    }

    // Safeguard 5: dismiss hover tooltip on key input without ever swallowing key or IME events.
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    clearAllWheelIndicators();

    const auto* keyEvent = static_cast<const QKeyEvent*>(event);
    const Qt::KeyboardModifiers mods = keyEvent->modifiers();
    const Qt::KeyboardModifiers cleanMods =
        mods & (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier);
    const int key = keyEvent->key();
    const bool isReturnOrEnter = (key == Qt::Key_Return || key == Qt::Key_Enter);

    // Pure key-routing gate: protect active custom font-size numeric input, custom Hex color
    // input, InlineTextEditor, and CaptureOcrPanel across Qt 6 Pass-1 QWidgetWindow* and Pass-2
    // QWidget* delivery so capture shortcuts (Enter, Esc, Delete, Backspace, Ctrl+C/S/T/Z/Y,
    // history) never intercept editing/selection keys.
    const bool hasNumericInput = (styleBar_ && styleBar_->isNumericInputOpen());
    const bool hasHexInput = (styleBar_ && styleBar_->isHexInputOpen());
    CaptureOverlayWidget* hostOverlay = activeInlineTextOverlay();
    const bool hasInlineText = (hostOverlay != nullptr);
    const bool hasOcrPanel = (ocrPanel_ && ocrPanel_->isVisible());

    core::CaptureKeyEventTarget target = core::CaptureKeyEventTarget::OtherCaptureObject;
    if (hasHexInput && styleBar_->isHexInputWidget(watched)) {
        target = core::CaptureKeyEventTarget::StyleBarHexInput;
    } else if (hasNumericInput && styleBar_->isNumericInputWidget(watched)) {
        target = core::CaptureKeyEventTarget::StyleBarNumericInput;
    } else if (hasInlineText) {
        if (hostOverlay->isInlineTextWidget(watched)) {
            target = core::CaptureKeyEventTarget::InlineTextWidget;
        } else if (watched != nullptr && watched == hostOverlay->windowHandle()) {
            target = core::CaptureKeyEventTarget::InlineTextHostWindow;
        } else if (watched == hostOverlay) {
            target = core::CaptureKeyEventTarget::InlineTextHostOverlay;
        }
    } else if (hasOcrPanel && ocrPanel_->isPanelObject(watched)) {
        target = core::CaptureKeyEventTarget::OcrPanelWidget;
    }

    const core::CaptureKeyRouteDecision decision = core::routeCaptureKeyPress(
        core::InlineTextKeyRoutingInput{
            .hasActiveInlineText = hasInlineText,
            .inlineTextHasFocus = hasInlineText && hostOverlay->inlineTextHasFocus(),
            .target = target,
            .isEscape = (key == Qt::Key_Escape),
            .isReturnOrEnter = isReturnOrEnter,
            .isCtrlOnly = (cleanMods == Qt::ControlModifier),
            .hasActiveStyleBarNumericInput = hasNumericInput,
            .hasActiveStyleBarHexInput = hasHexInput,
            .hasActiveOcrPanel = hasOcrPanel,
            .hasActiveOcrPanelPopup = hasOcrPanel && ocrPanel_->hasOpenComboPopup(),
            .hasActiveEyedropper = eyedropperActive_,
        });

    switch (decision) {
    case core::CaptureKeyRouteDecision::PassToWidget:
        return false;
    case core::CaptureKeyRouteDecision::RestoreFocusAndPassToWindow:
        hostOverlay->focusInlineTextEditor();
        return false;
    case core::CaptureKeyRouteDecision::ConsumeWithoutAction:
        return true;
    case core::CaptureKeyRouteDecision::CancelInlineText:
        cancelActiveInlineText();
        return true;
    case core::CaptureKeyRouteDecision::CommitInlineText:
        commitActiveInlineText();
        return true;
    case core::CaptureKeyRouteDecision::CommitStyleBarNumericInput:
        if (styleBar_) {
            styleBar_->commitNumericInput();
        }
        return true;
    case core::CaptureKeyRouteDecision::CancelStyleBarNumericInput:
        if (styleBar_) {
            styleBar_->cancelNumericInput();
        }
        return true;
    case core::CaptureKeyRouteDecision::CommitStyleBarHexInput:
        if (styleBar_) {
            styleBar_->commitHexInput(true);
        }
        return true;
    case core::CaptureKeyRouteDecision::CancelStyleBarHexInput:
        if (styleBar_) {
            styleBar_->cancelHexInput(true);
        }
        return true;
    case core::CaptureKeyRouteDecision::CancelEyedropper:
        exitEyedropperMode(false, std::nullopt);
        return true;
    case core::CaptureKeyRouteDecision::CloseOcrPanel:
        closeOcrPanel(true);
        return true;
    case core::CaptureKeyRouteDecision::RestoreFocusAndForwardToEditor:
        hostOverlay->focusInlineTextEditor();
        // Single-delivery guard: forward only once on Pass 1 (QWidgetWindow*) and consume so
        // Pass 2 (if any) never duplicates characters.
        if (!forwardingToInlineText_ && watched != nullptr && watched->isWindowType()) {
            if (InlineTextEditor* editor = hostOverlay->inlineTextEditor()) {
                if (QWidget* input = editor->inputWidget()) {
                    forwardingToInlineText_ = true;
                    QKeyEvent forwarded(QEvent::KeyPress,
                                        keyEvent->key(),
                                        keyEvent->modifiers(),
                                        keyEvent->nativeScanCode(),
                                        keyEvent->nativeVirtualKey(),
                                        keyEvent->nativeModifiers(),
                                        keyEvent->text(),
                                        keyEvent->isAutoRepeat(),
                                        static_cast<quint16>(std::max(1, keyEvent->count())));
                    QCoreApplication::sendEvent(input, &forwarded);
                    forwardingToInlineText_ = false;
                }
            }
        }
        return true;
    case core::CaptureKeyRouteDecision::HandleCaptureShortcuts:
        break;
    }

    const bool isBareShift =
        (key == Qt::Key_Shift && !keyEvent->isAutoRepeat() &&
         (cleanMods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) == 0);

    // Workflow B: Standalone System Tray -> Color Picker mode
    if (standaloneColorPickerActive_) {
        if (key == Qt::Key_Escape) {
            endSession();
            return true;
        }
        if (isBareShift) {
            toggleColorPickerFormat();
            return true;
        }
        if (key == Qt::Key_C && cleanMods == Qt::NoModifier) {
            commitColorPickToClipboard(capturer_.currentCursorPhysicalPos());
            return true;
        }
        return true;
    }

    // Workflow C: Screen Eyedropper mode (Shift toggles format; Esc already handled above)
    if (eyedropperActive_) {
        if (key == Qt::Key_Escape) {
            exitEyedropperMode(false, std::nullopt);
            return true;
        }
        if (isBareShift) {
            toggleColorPickerFormat();
            return true;
        }
        return true;
    }

    // Workflow A: Built-in F1 Capture pixel magnifier shortcuts during Live Selecting
    if (isColorMagnifierActive()) {
        if (isBareShift) {
            toggleColorPickerFormat();
            return true;
        }
        if (key == Qt::Key_C && cleanMods == Qt::NoModifier) {
            commitColorPickToClipboard(capturer_.currentCursorPhysicalPos());
            return true;
        }
    }

    if (key == Qt::Key_Escape) {
        if (styleBar_ && styleBar_->isPresetPopupOpen()) {
            styleBar_->closePresetPopup();
            return true;
        }
        if (isEditingAnnotation_) {
            cancelActiveAnnotationEdit();
            return true;
        }
        if (isErasing_) {
            cancelActiveErase();
            return true;
        }
        if (isDrawingAnnotation_) {
            cancelActiveStroke();
            return true;
        }
        if (selectedAnnotationIndex_.has_value()) {
            clearSelectedAnnotation(true);
            return true;
        }
        endSession();
        return true;
    }

    // Tier 2 sub-element ancestor cycling (Tab) in Live Selecting mode.
    // Safeguard 4: always consume unmodified Tab in Live Selecting even on single-rect stacks
    // so Qt focus traversal never shifts focus away from CaptureOverlayWidget.
    if (key == Qt::Key_Tab &&
        cleanMods == Qt::NoModifier &&
        session_.state() == core::CaptureState::Selecting &&
        !session_.isDragging() &&
        !historyNav_.isViewingHistory()) {
        if (session_.cycleHoverHierarchy()) {
            syncSelectionAndHoverToOverlays();
        }
        return true;
    }

    // Customizable in-capture History navigation (defaults ',' older / '.' newer),
    // strictly ignored while InlineTextEditor is open, dragging, drawing/editing, or preset popup open.
    const bool presetPopupOpen = (styleBar_ && styleBar_->isPresetPopupOpen());
    if (!presetPopupOpen &&
        !session_.isDragging() &&
        !isDrawingAnnotation_ &&
        !isEditingAnnotation_ &&
        !isErasing_) {
        if (matchesCaptureShortcut(historyPrevShortcut_, key, cleanMods)) {
            navigateHistoryOlder();
            return true;
        }
        if (matchesCaptureShortcut(historyNextShortcut_, key, cleanMods)) {
            navigateHistoryNewer();
            return true;
        }
    }

    if (session_.state() == core::CaptureState::Adjusting && session_.hasSelection()) {
        // Safeguard 4: Delete/Backspace removes selected annotation only when InlineTextEditor is closed.
        if ((key == Qt::Key_Delete || key == Qt::Key_Backspace) &&
            selectedAnnotationIndex_.has_value()) {
            deleteSelectedAnnotation();
            return true;
        }

        const bool ctrl = (cleanMods & Qt::ControlModifier) != 0;
        const bool shift = (cleanMods & Qt::ShiftModifier) != 0;

        if (ctrl && key == Qt::Key_Z) {
            if (shift) {
                performRedo();
            } else {
                performUndo();
            }
            return true;
        }
        if (ctrl && key == Qt::Key_Y) {
            performRedo();
            return true;
        }
        if (core::shouldCommitCopyOnEnter(
                hasInlineText, true, isReturnOrEnter, cleanMods != Qt::NoModifier)) {
            commitCopy();
            return true;
        }
        if (key == Qt::Key_C && cleanMods == (Qt::ControlModifier | Qt::ShiftModifier)) {
            commitCopyAsFile();
            return true;
        }
        if (key == Qt::Key_C && cleanMods == Qt::ControlModifier) {
            commitCopy();
            return true;
        }
        if (ctrl && key == Qt::Key_S) {
            commitSave();
            return true;
        }
        if (ctrl && key == Qt::Key_T) {
            commitPin();
            return true;
        }
        if (key == Qt::Key_O && cleanMods == Qt::ControlModifier) {
            commitOcr();
            return true;
        }
        if (key == Qt::Key_L && cleanMods == Qt::ControlModifier) {
            commitScrollCapture();
            return true;
        }
    }

    return false;
}

core::PhysicalPoint CaptureController::clampToSelection(core::PhysicalPoint pt) const noexcept {
    const core::PhysicalRect sel = session_.selection();
    if (sel.isEmpty()) {
        return pt;
    }
    return {
        std::clamp(pt.x, sel.left(), sel.right()),
        std::clamp(pt.y, sel.top(), sel.bottom()),
    };
}

double CaptureController::activeDprAt(core::PhysicalPoint pt) const noexcept {
    if (const auto* mon = session_.monitorAt(pt)) {
        return std::max(1.0, mon->devicePixelRatio);
    }
    if (const auto* mon = session_.monitorForRect(session_.selection())) {
        return std::max(1.0, mon->devicePixelRatio);
    }
    return 1.0;
}

core::RgbaColor CaptureController::activeRgbaColor() const noexcept {
    return {
        static_cast<std::uint8_t>(annotationColor_.red()),
        static_cast<std::uint8_t>(annotationColor_.green()),
        static_cast<std::uint8_t>(annotationColor_.blue()),
        static_cast<std::uint8_t>(annotationColor_.alpha()),
    };
}

CaptureOverlayWidget* CaptureController::overlayContaining(
    core::PhysicalPoint pt) const noexcept {
    for (const auto& overlay : overlays_) {
        if (overlay && overlay->monitor().physicalBounds.contains(pt)) {
            return overlay.data();
        }
    }
    return nullptr;
}

int CaptureController::annotationHitMarginPhysical(core::PhysicalPoint pt) const noexcept {
    const double dpr = activeDprAt(pt);
    return std::max(5, static_cast<int>(std::lround(6.0 * dpr)));
}

int CaptureController::annotationHandleRadiusPhysical(core::PhysicalPoint pt) const noexcept {
    if (const CaptureOverlayWidget* overlay = overlayContaining(pt)) {
        return overlay->handleHitRadiusPhysical();
    }
    const double dpr = activeDprAt(pt);
    return std::max(6, static_cast<int>(std::lround(7.0 * dpr)));
}

void CaptureController::setActiveTool(core::AnnotationTool tool) {
    commitActiveInlineText();
    if (isEditingAnnotation_) {
        cancelActiveAnnotationEdit();
    }
    if (isErasing_) {
        cancelActiveErase();
    }
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    selectedAnnotationIndex_.reset();
    resetWheelEditState();
    resetColorDragCoalesceState();
    clearAllWheelIndicators();
    clearEraserVisualsOnOverlays();

    activeTool_ = tool;
    if (actionBar_) {
        actionBar_->setActiveTool(activeTool_);
    }

    syncOverlays();
    updateActionBarPosition();
    refreshHoverCursors(capturer_.currentCursorPhysicalPos());
    // Safeguard 2: CaptureActionBar uses WS_EX_NOACTIVATE; restore keyboard focus cleanly
    // to the active overlay when picking a tool while CaptureOcrPanel remains visible.
    if (ocrPanel_ && ocrPanel_->isVisible()) {
        restoreFocusToActiveOverlay();
    }
}

void CaptureController::beginReEditText(std::size_t index, CaptureOverlayWidget* fallbackOverlay) {
    const core::AnnotationItem* item = annotationDoc_.at(index);
    if (item == nullptr) {
        return;
    }
    const auto* textItem = std::get_if<core::TextAnnotation>(item);
    if (textItem == nullptr) {
        return;
    }

    // Safeguard 4: resolve host overlay from text.anchor, falling back to double-clicked overlay.
    CaptureOverlayWidget* targetOverlay = overlayContaining(textItem->anchor);
    if (targetOverlay == nullptr) {
        targetOverlay = fallbackOverlay;
    }
    if (targetOverlay == nullptr) {
        for (const auto& ov : overlays_) {
            if (ov && !session_.selection().intersected(ov->monitor().physicalBounds).isEmpty()) {
                targetOverlay = ov.data();
                break;
            }
        }
    }
    if (targetOverlay == nullptr) {
        return;
    }

    selectedAnnotationIndex_ = index;
    reEditingTextIndex_ = index;
    reEditingTextOriginal_ = *textItem;
    hiddenAnnotationIndex_ = index;

    annotationColor_ =
        QColor(textItem->color.r, textItem->color.g, textItem->color.b, textItem->color.a);
    fontSizeLogical_ = targetOverlay->physicalFontSizeToLogical(textItem->fontPixelSize);
    textFormat_ = textItem->formatStyle();
    const int initialWrapLogical = targetOverlay->physicalWidthToLogical(textItem->wrapWidthPx);

    syncCommittedAnnotationsToOverlays();
    syncSelectionChromeToOverlays();
    updateActionBarPosition();

    if (styleBar_ && styleBar_->isPresetPopupOpen()) {
        styleBar_->closePresetPopup();
    }

    const QString initialText = QString::fromUtf8(
        textItem->utf8Text.data(), static_cast<qsizetype>(textItem->utf8Text.size()));
    targetOverlay->beginInlineText(
        textItem->anchor, annotationColor_, fontSizeLogical_, textFormat_, initialText, initialWrapLogical);
}

void CaptureController::commitActiveInlineText() {
    bool foundEditor = false;
    std::optional<core::TextAnnotation> takenText;
    for (auto& overlay : overlays_) {
        if (overlay && overlay->hasInlineTextEditor()) {
            foundEditor = true;
            takenText = overlay->takeCommittedInlineText();
        }
    }

    if (!foundEditor) {
        return;
    }

    if (reEditingTextIndex_.has_value() && reEditingTextOriginal_.has_value()) {
        const std::size_t idx = *reEditingTextIndex_;
        const core::TextAnnotation original = *reEditingTextOriginal_;
        reEditingTextIndex_.reset();
        reEditingTextOriginal_.reset();
        hiddenAnnotationIndex_.reset();

        if (!takenText.has_value()) {
            commandStack_.execute(std::make_unique<core::DeleteAnnotationCommand>(
                annotationDoc_, idx, core::AnnotationItem{original}));
            selectedAnnotationIndex_.reset();
        } else {
            takenText->measuredSize = AnnotationRenderer::measureTextPhysicalSize(*takenText);
            const core::AnnotationItem beforeItem{original};
            const core::AnnotationItem afterItem{*takenText};
            if (core::isAnnotationValid(afterItem) && beforeItem != afterItem) {
                commandStack_.execute(std::make_unique<core::UpdateAnnotationCommand>(
                    annotationDoc_, idx, beforeItem, afterItem));
            }
            selectedAnnotationIndex_ = idx;
        }

        syncCommittedAnnotationsToOverlays();
        syncSelectionChromeToOverlays();
        updateUndoRedoUi();
        updateActionBarPosition();
        refreshHoverCursors(capturer_.currentCursorPhysicalPos());
        return;
    }

    if (takenText.has_value()) {
        takenText->measuredSize = AnnotationRenderer::measureTextPhysicalSize(*takenText);
        core::AnnotationItem item = std::move(*takenText);
        if (core::isAnnotationValid(item)) {
            commandStack_.execute(
                std::make_unique<core::AddAnnotationCommand>(annotationDoc_, std::move(item)));
            syncCommittedAnnotationsToOverlays();
            updateUndoRedoUi();
        }
    }
}

void CaptureController::cancelActiveInlineText() {
    for (auto& overlay : overlays_) {
        if (overlay && overlay->hasInlineTextEditor()) {
            overlay->cancelInlineText();
        }
    }

    if (reEditingTextIndex_.has_value()) {
        reEditingTextIndex_.reset();
        reEditingTextOriginal_.reset();
        hiddenAnnotationIndex_.reset();
        syncCommittedAnnotationsToOverlays();
        syncSelectionChromeToOverlays();
        updateActionBarPosition();
        refreshHoverCursors(capturer_.currentCursorPhysicalPos());
    }
}

void CaptureController::cancelActiveStroke() {
    isDrawingAnnotation_ = false;
    activePreviewItem_.reset();
    syncPreviewAnnotationToOverlays();
}

void CaptureController::cancelActiveErase() {
    if (!isErasing_) {
        return;
    }
    isErasing_ = false;
    const bool hadChanges = eraserModifiedAny_;
    auto beforeItems = std::move(eraserBeforeItems_);
    eraserBeforeItems_.clear();
    eraserModifiedAny_ = false;
    eraserGestureDirtyBounds_ = {};

    if (hadChanges) {
        annotationDoc_.replaceAll(std::move(beforeItems));
        syncCommittedAnnotationsToOverlays();
    }
    updateEraserVisuals(capturer_.currentCursorPhysicalPos());
}

void CaptureController::applyEraserCapsuleStep(core::PhysicalPoint fromPt,
                                               core::PhysicalPoint toPt) {
    const double dpr = activeDprAt(toPt);
    const double radiusPhys =
        std::max(1.0, (static_cast<double>(eraserWidthLogical_) * dpr) * 0.5);
    core::EraseSweepResult res =
        core::eraseWithCapsule(annotationDoc_.items(), {fromPt, toPt, radiusPhys});
    if (!res.modified) {
        return;
    }
    eraserModifiedAny_ = true;
    eraserGestureDirtyBounds_ = eraserGestureDirtyBounds_.united(res.dirtyBounds);
    annotationDoc_.replaceAll(std::move(res.updatedItems));
    syncCommittedAnnotationsToOverlays(
        res.dirtyBounds.isEmpty() ? std::nullopt : std::optional<core::PhysicalRect>{res.dirtyBounds});
}

bool CaptureController::isCursorOverFloatingUi() const noexcept {
    const QPoint globalCursorLogical = QCursor::pos();
    const bool overOcr = ocrPanel_ && ocrPanel_->isVisible() &&
                         ocrPanel_->frameGeometry().contains(globalCursorLogical);
    const bool overActionBar = actionBar_ && actionBar_->isVisible() &&
                               actionBar_->frameGeometry().contains(globalCursorLogical);
    const bool overStyleBar = styleBar_ && styleBar_->isVisible() &&
                              styleBar_->frameGeometry().contains(globalCursorLogical);
    const bool hasStylePopup =
        styleBar_ &&
        (styleBar_->hasOpenPopup() || styleBar_->isNumericInputOpen() || styleBar_->isHexInputOpen());
    return overOcr || overActionBar || overStyleBar || hasStylePopup;
}

void CaptureController::clearEraserVisualsOnOverlays() {
    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->clearEraserCursorVisual();
            overlay->clearEraserHoverTargets();
        }
    }
}

void CaptureController::updateEraserVisuals(core::PhysicalPoint globalPos) {
    if (!session_.isActive() || session_.state() != core::CaptureState::Adjusting ||
        !session_.hasSelection() || activeTool_ != core::AnnotationTool::Eraser) {
        clearEraserVisualsOnOverlays();
        return;
    }

    const core::PhysicalPoint ringPos = isErasing_ ? clampToSelection(globalPos) : globalPos;
    CaptureOverlayWidget* activeOv = overlayContaining(ringPos);
    if (activeOv == nullptr && isErasing_) {
        activeOv = overlayContaining(globalPos);
    }

    const bool insideSel = isErasing_ ? true : session_.selection().contains(globalPos);
    const bool overUi = !isErasing_ && isCursorOverFloatingUi();
    const bool showRing = (activeOv != nullptr) && insideSel && !overUi;

    // Multi-monitor guarantee: live Eraser ring is shown strictly on the monitor containing
    // ringPos and cleared on every sibling monitor.
    for (auto& overlay : overlays_) {
        if (!overlay) {
            continue;
        }
        if (showRing && overlay.data() == activeOv) {
            overlay->setEraserCursorVisual(
                true,
                overlay->globalPhysicalToLocalLogicalPoint(ringPos),
                static_cast<qreal>(eraserWidthLogical_));
            overlay->setToolCursor(core::AnnotationTool::Eraser, true);
        } else {
            overlay->clearEraserCursorVisual();
            overlay->setToolCursor(core::AnnotationTool::Eraser, false);
        }
    }

    if (showRing && !isErasing_) {
        const double dpr = activeDprAt(globalPos);
        const double radiusPhys =
            std::max(1.0, (static_cast<double>(eraserWidthLogical_) * dpr) * 0.5);
        const std::vector<std::size_t> hitIndices =
            core::findWholeObjectsHitByEraser(annotationDoc_, globalPos, radiusPhys);
        std::vector<core::AnnotationItem> targets;
        targets.reserve(hitIndices.size());
        for (const std::size_t idx : hitIndices) {
            if (const core::AnnotationItem* item = annotationDoc_.at(idx)) {
                targets.push_back(*item);
            }
        }
        for (auto& overlay : overlays_) {
            if (overlay) {
                overlay->setEraserHoverTargets(targets);
            }
        }
    } else {
        for (auto& overlay : overlays_) {
            if (overlay) {
                overlay->clearEraserHoverTargets();
            }
        }
    }
}

void CaptureController::onOverlayPointerLeft(CaptureOverlayWidget* sourceOverlay) {
    if (!session_.isActive() || activeTool_ != core::AnnotationTool::Eraser || isErasing_) {
        return;
    }
    if (sourceOverlay != nullptr) {
        sourceOverlay->clearEraserCursorVisual();
    }
    const core::PhysicalPoint cursorPos = capturer_.currentCursorPhysicalPos();
    if (!session_.selection().contains(cursorPos) || isCursorOverFloatingUi()) {
        clearEraserVisualsOnOverlays();
    }
}

void CaptureController::cancelActiveAnnotationEdit() {
    if (!isEditingAnnotation_) {
        return;
    }
    const bool hadHidden = hiddenAnnotationIndex_.has_value();
    isEditingAnnotation_ = false;
    editingAnnotationHandle_ = core::AnnotationHandle::None;
    editingOriginalItem_.reset();
    activePreviewItem_.reset();
    hiddenAnnotationIndex_.reset();

    if (hadHidden) {
        syncCommittedAnnotationsToOverlays();
    }
    syncPreviewAnnotationToOverlays();
    syncSelectionChromeToOverlays();
    refreshHoverCursors(capturer_.currentCursorPhysicalPos());
}

void CaptureController::clearSelectedAnnotation(bool updateUi) {
    if (!selectedAnnotationIndex_.has_value()) {
        return;
    }
    selectedAnnotationIndex_.reset();
    resetWheelEditState();
    resetColorDragCoalesceState();
    if (updateUi) {
        syncSelectionChromeToOverlays();
        updateActionBarPosition();
        refreshHoverCursors(capturer_.currentCursorPhysicalPos());
    }
}

void CaptureController::deleteSelectedAnnotation() {
    if (!selectedAnnotationIndex_.has_value()) {
        return;
    }
    if (isEditingAnnotation_) {
        cancelActiveAnnotationEdit();
    }
    const std::size_t idx = *selectedAnnotationIndex_;
    const core::AnnotationItem* item = annotationDoc_.at(idx);
    if (item == nullptr) {
        selectedAnnotationIndex_.reset();
        syncSelectionChromeToOverlays();
        updateActionBarPosition();
        return;
    }

    core::AnnotationItem removedCopy = *item;
    commandStack_.execute(std::make_unique<core::DeleteAnnotationCommand>(
        annotationDoc_, idx, std::move(removedCopy)));
    selectedAnnotationIndex_.reset();
    hiddenAnnotationIndex_.reset();

    syncCommittedAnnotationsToOverlays();
    syncSelectionChromeToOverlays();
    updateUndoRedoUi();
    updateActionBarPosition();
    refreshHoverCursors(capturer_.currentCursorPhysicalPos());
}

void CaptureController::applyStyleToSelectedAnnotation(
    const std::optional<QColor>& newColor,
    std::optional<int> newStrokeLogical,
    std::optional<int> newFontLogical,
    std::optional<core::ArrowLinePreset> newArrowPreset,
    std::optional<core::TextFormatStyle> newTextFormat,
    std::uint64_t coalesceKey) {
    if (!selectedAnnotationIndex_.has_value()) {
        return;
    }
    if (coalesceKey == 0) {
        resetWheelEditState();
        resetColorDragCoalesceState();
    }
    const std::size_t idx = *selectedAnnotationIndex_;
    const core::AnnotationItem* current = annotationDoc_.at(idx);
    if (current == nullptr) {
        return;
    }

    const core::AnnotationItem beforeItem = *current;
    core::AnnotationItem afterItem = beforeItem;

    const auto toRgba = [](const QColor& c) -> core::RgbaColor {
        return {
            static_cast<std::uint8_t>(c.red()),
            static_cast<std::uint8_t>(c.green()),
            static_cast<std::uint8_t>(c.blue()),
            static_cast<std::uint8_t>(c.alpha()),
        };
    };

    if (auto* box = std::get_if<core::BoxAnnotation>(&afterItem)) {
        if (newColor.has_value()) {
            box->color = toRgba(*newColor);
        }
        if (newStrokeLogical.has_value()) {
            const double dpr = activeDprAt(box->bounds.topLeft());
            box->strokeWidthPx =
                std::max(1, static_cast<int>(std::lround(*newStrokeLogical * dpr)));
        }
    } else if (auto* arrow = std::get_if<core::ArrowAnnotation>(&afterItem)) {
        if (newColor.has_value()) {
            arrow->color = toRgba(*newColor);
        }
        if (newStrokeLogical.has_value()) {
            const double dpr = activeDprAt(arrow->start);
            arrow->strokeWidthPx =
                std::max(1, static_cast<int>(std::lround(*newStrokeLogical * dpr)));
        }
        if (newArrowPreset.has_value()) {
            arrow->headStyle = core::headStyleForPreset(*newArrowPreset);
            arrow->strokeStyle = core::strokeStyleForPreset(*newArrowPreset);
        }
    } else if (auto* brush = std::get_if<core::BrushAnnotation>(&afterItem)) {
        if (newColor.has_value()) {
            brush->color = toRgba(*newColor);
        }
        if (newStrokeLogical.has_value()) {
            const core::PhysicalPoint refPt =
                brush->points.empty() ? session_.selection().topLeft() : brush->points.front();
            const double dpr = activeDprAt(refPt);
            brush->strokeWidthPx =
                std::max(1, static_cast<int>(std::lround(*newStrokeLogical * dpr)));
        }
    } else if (auto* text = std::get_if<core::TextAnnotation>(&afterItem)) {
        bool needsRemeasure = false;
        if (newColor.has_value()) {
            text->color = toRgba(*newColor);
        }
        if (newFontLogical.has_value()) {
            const CaptureOverlayWidget* host = overlayContaining(text->anchor);
            const double scaleY = (host != nullptr && host->height() > 0)
                ? static_cast<double>(host->monitor().physicalBounds.height) /
                      static_cast<double>(host->height())
                : activeDprAt(text->anchor);
            text->fontPixelSize = std::max(
                core::kMinAnnotationFontSizePx,
                static_cast<int>(std::lround(*newFontLogical * scaleY)));
            needsRemeasure = true;
        }
        if (newTextFormat.has_value()) {
            text->setFormatStyle(*newTextFormat);
            needsRemeasure = true;
        }
        if (needsRemeasure) {
            text->measuredSize = AnnotationRenderer::measureTextPhysicalSize(*text);
        }
    } else {
        return;
    }

    if (beforeItem == afterItem || !core::isAnnotationValid(afterItem)) {
        return;
    }

    const core::PhysicalRect dirtyRect =
        core::annotationBounds(beforeItem).united(core::annotationBounds(afterItem));
    commandStack_.execute(std::make_unique<core::UpdateAnnotationCommand>(
        annotationDoc_, idx, beforeItem, afterItem, coalesceKey));
    syncCommittedAnnotationsToOverlays(dirtyRect);
    syncSelectionChromeToOverlays();
    updateUndoRedoUi();
    syncStyleBarToState();
}

void CaptureController::validateSelectionAfterHistoryChange() {
    if (!selectedAnnotationIndex_.has_value()) {
        return;
    }
    const core::AnnotationItem* item = annotationDoc_.at(*selectedAnnotationIndex_);
    if (item == nullptr || std::holds_alternative<core::MosaicAnnotation>(*item)) {
        selectedAnnotationIndex_.reset();
    }
}

void CaptureController::performUndo() {
    commitActiveInlineText();
    if (isEditingAnnotation_) {
        cancelActiveAnnotationEdit();
    }
    if (isErasing_) {
        cancelActiveErase();
    }
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    resetWheelEditState();
    resetColorDragCoalesceState();
    clearAllWheelIndicators();
    if (commandStack_.undo()) {
        validateSelectionAfterHistoryChange();
        syncCommittedAnnotationsToOverlays();
        syncSelectionChromeToOverlays();
        updateUndoRedoUi();
        updateActionBarPosition();
        refreshHoverCursors(capturer_.currentCursorPhysicalPos());
    }
}

void CaptureController::performRedo() {
    commitActiveInlineText();
    if (isEditingAnnotation_) {
        cancelActiveAnnotationEdit();
    }
    if (isErasing_) {
        cancelActiveErase();
    }
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    resetWheelEditState();
    resetColorDragCoalesceState();
    clearAllWheelIndicators();
    if (commandStack_.redo()) {
        validateSelectionAfterHistoryChange();
        syncCommittedAnnotationsToOverlays();
        syncSelectionChromeToOverlays();
        updateUndoRedoUi();
        updateActionBarPosition();
        refreshHoverCursors(capturer_.currentCursorPhysicalPos());
    }
}

void CaptureController::clearAllWheelIndicators() {
    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->clearWheelThicknessIndicator();
        }
    }
}

void CaptureController::resetWheelEditState() noexcept {
    wheelAccumulator_.reset();
    activeWheelCoalesceKey_ = 0;
    activeWheelCoalesceIndex_.reset();
}

void CaptureController::resetColorDragCoalesceState() noexcept {
    activeColorCoalesceKey_ = 0;
    activeColorCoalesceIndex_.reset();
}

std::uint64_t CaptureController::nextOrActiveColorDragCoalesceKey(std::size_t targetIndex) {
    if (activeColorCoalesceKey_ == 0 ||
        !activeColorCoalesceIndex_.has_value() ||
        *activeColorCoalesceIndex_ != targetIndex) {
        activeColorCoalesceKey_ = ++wheelCoalesceSeq_;
        activeColorCoalesceIndex_ = targetIndex;
    }
    return activeColorCoalesceKey_;
}

void CaptureController::applyColorPreview(const QColor& color) {
    if (!color.isValid()) {
        return;
    }
    annotationColor_ = QColor(color.red(), color.green(), color.blue());
    // Live preview during S-V / Hue dragging: ZERO settings.ini disk I/O, CJK IME safe.
    if (hasActiveInlineText()) {
        for (auto& overlay : overlays_) {
            if (overlay && overlay->hasInlineTextEditor()) {
                overlay->updateInlineTextStyle(annotationColor_, fontSizeLogical_, textFormat_);
            }
        }
        return;
    }
    if (selectedAnnotationIndex_.has_value()) {
        const std::uint64_t coalesceKey =
            nextOrActiveColorDragCoalesceKey(*selectedAnnotationIndex_);
        applyStyleToSelectedAnnotation(
            annotationColor_, std::nullopt, std::nullopt, std::nullopt, std::nullopt, coalesceKey);
    }
}

void CaptureController::applyColorCommit(const QColor& color) {
    if (!color.isValid()) {
        resetColorDragCoalesceState();
        return;
    }
    const core::RgbaColor rgba{
        static_cast<std::uint8_t>(std::clamp(color.red(), 0, 255)),
        static_cast<std::uint8_t>(std::clamp(color.green(), 0, 255)),
        static_cast<std::uint8_t>(std::clamp(color.blue(), 0, 255)),
        255U,
    };
    annotationColor_ = QColor(rgba.r, rgba.g, rgba.b);

    const std::string canonicalHex = core::formatHexColor(rgba);
    settings_.setAnnotationColor(
        QString::fromLatin1(canonicalHex.data(), static_cast<qsizetype>(canonicalHex.size())));

    if (core::recordRecentCustomColor(recentCustomColors_, rgba, core::kAnnotationPresetColors)) {
        settings_.setRecentCustomAnnotationColors(recentCustomColors_);
        if (styleBar_) {
            styleBar_->setRecentCustomColors(recentCustomColors_);
        }
    }

    // Safeguard 1: prioritize active InlineTextEditor (including double-click re-edit)
    // before mutating any selected committed item.
    if (hasActiveInlineText()) {
        resetColorDragCoalesceState();
        for (auto& overlay : overlays_) {
            if (overlay && overlay->hasInlineTextEditor()) {
                overlay->updateInlineTextStyle(annotationColor_, fontSizeLogical_, textFormat_);
                if (!styleBar_ || !styleBar_->isHexInputOpen()) {
                    overlay->focusInlineTextEditor();
                }
            }
        }
        if (actionBar_ && actionBar_->isVisible()) {
            actionBar_->raise();
        }
        if (styleBar_ && styleBar_->isVisible()) {
            styleBar_->raise();
            styleBar_->raiseActivePopup();
        }
        return;
    }

    if (selectedAnnotationIndex_.has_value()) {
        const std::uint64_t finalCoalesceKey =
            (activeColorCoalesceKey_ != 0 &&
             activeColorCoalesceIndex_.has_value() &&
             *activeColorCoalesceIndex_ == *selectedAnnotationIndex_)
                ? activeColorCoalesceKey_
                : 0;
        applyStyleToSelectedAnnotation(
            annotationColor_,
            std::nullopt,
            std::nullopt,
            std::nullopt,
            std::nullopt,
            finalCoalesceKey);
    }
    resetColorDragCoalesceState();
}

void CaptureController::restoreFocusAfterStyleInput() {
    if (!session_.isActive()) {
        return;
    }
    if (CaptureOverlayWidget* host = activeInlineTextOverlay()) {
        host->focusInlineTextEditor();
    } else {
        CaptureOverlayWidget* target = badgeOwnerForRect(session_.selection());
        if (target == nullptr && !overlays_.empty()) {
            target = overlays_.front().data();
        }
        if (target != nullptr) {
            target->activateWindow();
            target->setFocus(Qt::OtherFocusReason);
        }
    }
    // Keep floating bars and any open popup (e.g. ColorPalettePopup) above the activated overlay.
    if (actionBar_ && actionBar_->isVisible()) {
        actionBar_->raise();
    }
    if (styleBar_ && styleBar_->isVisible()) {
        styleBar_->raise();
        styleBar_->raiseActivePopup();
    }
}

bool CaptureController::isColorMagnifierActive() const noexcept {
    if (!session_.isActive()) {
        return false;
    }
    if (standaloneColorPickerActive_ || eyedropperActive_) {
        return true;
    }
    return session_.state() == core::CaptureState::Selecting && !historyNav_.isViewingHistory();
}

QString CaptureController::currentMagnifierHintText() const {
    if (standaloneColorPickerActive_) {
        return localization_.tr(core::TextKey::ColorPickerHintStandalone);
    }
    if (eyedropperActive_) {
        return localization_.tr(core::TextKey::ColorPickerHintEyedropper);
    }
    return localization_.tr(core::TextKey::ColorPickerHintCapture);
}

void CaptureController::updateMagnifierAtCursor(core::PhysicalPoint globalPos) {
    if (!isColorMagnifierActive()) {
        clearMagnifierOnOverlays();
        return;
    }

    CaptureOverlayWidget* target = overlayContaining(globalPos);
    const QString hintText = currentMagnifierHintText();
    for (auto& overlay : overlays_) {
        if (!overlay) {
            continue;
        }
        if (overlay.data() == target) {
            overlay->setMagnifierState(CaptureOverlayWidget::MagnifierState{
                .visible = true,
                .cursorGlobalPhys = globalPos,
                .copyFormat = colorPickerFormat_,
                .hintText = hintText,
            });
        } else if (overlay->hasMagnifier()) {
            overlay->clearMagnifier();
        }
    }
}

void CaptureController::clearMagnifierOnOverlays() {
    for (auto& overlay : overlays_) {
        if (overlay && overlay->hasMagnifier()) {
            overlay->clearMagnifier();
        }
    }
}

void CaptureController::toggleColorPickerFormat() {
    colorPickerFormat_ = core::toggleColorCopyFormat(colorPickerFormat_);
    settings_.setColorPickerFormat(colorPickerFormat_);
    updateMagnifierAtCursor(capturer_.currentCursorPhysicalPos());
}

void CaptureController::commitColorPickToClipboard(core::PhysicalPoint globalPos) {
    std::optional<core::RgbaColor> sampled;
    if (const CaptureOverlayWidget* target = overlayContaining(globalPos)) {
        sampled = target->samplePixelAtGlobalPhysical(globalPos);
    }
    if (!sampled.has_value()) {
        return;
    }

    const std::string formatted = core::formatColorForCopy(*sampled, colorPickerFormat_);
    const QString colorText =
        QString::fromLatin1(formatted.data(), static_cast<qsizetype>(formatted.size()));

    // Free all capture overlays & buffers immediately (does not write to capture history).
    endSession();

    // Advance clipboard generation so any slower in-flight Copy as File job cannot overwrite.
    (void)ClipboardFileHelper::advanceClipboardGeneration();
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        cb->setText(colorText);
    }

    emit statusNotification(
        localization_.tr(core::TextKey::ColorPickerCopiedTitle),
        localization_.tr(core::TextKey::ColorPickerCopiedMessage).arg(colorText),
        false);
}

void CaptureController::beginEyedropperMode() {
    if (!session_.isActive() || standaloneColorPickerActive_ || eyedropperActive_ ||
        session_.state() != core::CaptureState::Adjusting || !session_.hasSelection()) {
        return;
    }

    if (isEditingAnnotation_) {
        cancelActiveAnnotationEdit();
    }
    if (isErasing_) {
        cancelActiveErase();
    }
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    if (styleBar_) {
        if (styleBar_->isNumericInputOpen()) {
            styleBar_->commitNumericInput();
        }
        if (styleBar_->isHexInputOpen()) {
            styleBar_->commitHexInput(false);
        }
        if (styleBar_->hasOpenPopup()) {
            styleBar_->closeActivePopup();
        }
    }
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    clearAllWheelIndicators();
    clearEraserVisualsOnOverlays();

    eyedropperHadInlineText_ = hasActiveInlineText();
    eyedropperHadOcrPanel_ = (ocrPanel_ && ocrPanel_->isVisible());
    eyedropperActive_ = true;

    if (actionBar_) {
        actionBar_->hide();
    }
    if (styleBar_) {
        styleBar_->hide();
    }
    if (eyedropperHadOcrPanel_ && ocrPanel_) {
        ocrPanel_->hide();
    }

    CaptureOverlayWidget* focusTarget = activeInlineTextOverlay();
    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->setInlineTextMouseTransparent(true);
            overlay->setCursor(Qt::CrossCursor);
        }
    }
    if (focusTarget == nullptr) {
        focusTarget = overlayContaining(capturer_.currentCursorPhysicalPos());
    }
    if (focusTarget == nullptr) {
        focusTarget = badgeOwnerForRect(session_.selection());
    }
    if (focusTarget != nullptr) {
        focusTarget->activateWindow();
        focusTarget->setFocus(Qt::OtherFocusReason);
    }

    updateMagnifierAtCursor(capturer_.currentCursorPhysicalPos());
}

void CaptureController::exitEyedropperMode(bool applyPickedColor,
                                           std::optional<QColor> pickedColor) {
    if (!eyedropperActive_) {
        return;
    }

    const bool restoreInlineText = eyedropperHadInlineText_;
    const bool restoreOcrPanel = eyedropperHadOcrPanel_;
    eyedropperActive_ = false;
    eyedropperHadInlineText_ = false;
    eyedropperHadOcrPanel_ = false;

    clearMagnifierOnOverlays();
    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->setInlineTextMouseTransparent(false);
        }
    }

    if (applyPickedColor && pickedColor.has_value()) {
        applyColorCommit(*pickedColor);
    }

    updateActionBarPosition();

    if (restoreOcrPanel && ocrPanel_) {
        ocrPanel_->show();
        repositionOcrPanel();
    }

    if (restoreInlineText && activeInlineTextOverlay() != nullptr) {
        activeInlineTextOverlay()->focusInlineTextEditor();
        if (actionBar_ && actionBar_->isVisible()) {
            actionBar_->raise();
        }
        if (styleBar_ && styleBar_->isVisible()) {
            styleBar_->raise();
        }
    } else if (restoreOcrPanel) {
        restoreFocusToActiveOverlay();
        if (actionBar_ && actionBar_->isVisible()) {
            actionBar_->raise();
        }
        if (styleBar_ && styleBar_->isVisible()) {
            styleBar_->raise();
        }
    } else {
        refreshHoverCursors(capturer_.currentCursorPhysicalPos());
    }
}

std::uint64_t CaptureController::nextOrActiveWheelCoalesceKey(std::size_t targetIndex) {
    const auto now = Clock::now();
    const auto elapsedMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(now - lastWheelEditTime_).count();
    if (activeWheelCoalesceKey_ == 0 ||
        !activeWheelCoalesceIndex_.has_value() ||
        *activeWheelCoalesceIndex_ != targetIndex ||
        elapsedMs > kWheelCoalesceWindowMs) {
        activeWheelCoalesceKey_ = ++wheelCoalesceSeq_;
        activeWheelCoalesceIndex_ = targetIndex;
    }
    lastWheelEditTime_ = now;
    return activeWheelCoalesceKey_;
}

void CaptureController::scheduleWheelSettingsSave() {
    wheelSettingsDirty_ = true;
    wheelSettingsSaveTimer_.start(kWheelSettingsSaveDebounceMs);
}

void CaptureController::flushPendingWheelSettings() {
    wheelSettingsSaveTimer_.stop();
    if (!wheelSettingsDirty_) {
        return;
    }
    wheelSettingsDirty_ = false;
    settings_.setAnnotationStrokeWidth(strokeWidthLogical_);
    settings_.setAnnotationFontSize(fontSizeLogical_);
    settings_.setAnnotationMosaicBlockSize(mosaicBlockSizePx_);
    settings_.setAnnotationMosaicBrushWidth(mosaicBrushWidthLogical_);
    settings_.setAnnotationEraserWidth(eraserWidthLogical_);
}

void CaptureController::onOverlayWheel(CaptureOverlayWidget* sourceOverlay,
                                       core::PhysicalPoint fallbackPos,
                                       QPointF localLogicalPos,
                                       int angleDeltaY,
                                       bool* handled) {
    (void)fallbackPos;
    if (handled != nullptr) {
        *handled = false;
    }
    if (!session_.isActive() || sourceOverlay == nullptr ||
        standaloneColorPickerActive_ || eyedropperActive_) {
        return;
    }

    const QPoint globalCursorLogical = QCursor::pos();
    const bool overOcr = ocrPanel_ && ocrPanel_->isVisible() &&
                         ocrPanel_->frameGeometry().contains(globalCursorLogical);
    const bool overActionBar = actionBar_ && actionBar_->isVisible() &&
                               actionBar_->frameGeometry().contains(globalCursorLogical);
    const bool overStyleBar = styleBar_ && styleBar_->isVisible() &&
                              styleBar_->frameGeometry().contains(globalCursorLogical);

    const core::AnnotationTool targetTool = effectiveStyleTool();
    const bool allow = core::shouldHandleAnnotationWheel(core::AnnotationWheelGuardInput{
        .isAdjustingWithSelection =
            (session_.state() == core::CaptureState::Adjusting && session_.hasSelection()),
        .isDraggingSelection = session_.isDragging(),
        .isDrawingAnnotation = isDrawingAnnotation_,
        .isEditingAnnotation = isEditingAnnotation_,
        .isErasing = isErasing_,
        .hasActiveInlineText = hasActiveInlineText(),
        .hasOpenStyleBarPopup = styleBar_ && styleBar_->hasOpenPopup(),
        .hasOpenStyleBarNumericInput =
            styleBar_ && (styleBar_->isNumericInputOpen() || styleBar_->isHexInputOpen()),
        .cursorOverFloatingUi = overOcr || overActionBar || overStyleBar,
        .effectiveTool = targetTool,
    });
    if (!allow) {
        return;
    }

    // Consume wheel events while in an eligible annotation mode even for sub-notch touchpad deltas
    // so partial accumulation doesn't leak unexpectedly.
    if (handled != nullptr) {
        *handled = true;
    }

    const int notches = wheelAccumulator_.addDelta(angleDeltaY);
    if (notches == 0) {
        return;
    }

    if (tooltip_) {
        tooltip_->dismissImmediately();
    }

    CaptureOverlayWidget::WheelThicknessIndicator indicator{};
    indicator.anchorLocalLogical = localLogicalPos;

    if (targetTool == core::AnnotationTool::Box || targetTool == core::AnnotationTool::Arrow ||
        targetTool == core::AnnotationTool::Brush) {
        int currentLogical = strokeWidthLogical_;
        QColor ringColor = annotationColor_;

        if (selectedAnnotationIndex_.has_value()) {
            if (const core::AnnotationItem* item = annotationDoc_.at(*selectedAnnotationIndex_)) {
                if (const auto* box = std::get_if<core::BoxAnnotation>(item)) {
                    const double dpr = activeDprAt(box->bounds.topLeft());
                    currentLogical = core::clampAnnotationStrokeWidth(
                        static_cast<int>(std::lround(box->strokeWidthPx / dpr)));
                    ringColor = QColor(box->color.r, box->color.g, box->color.b, box->color.a);
                } else if (const auto* arrow = std::get_if<core::ArrowAnnotation>(item)) {
                    const double dpr = activeDprAt(arrow->start);
                    currentLogical = core::clampAnnotationStrokeWidth(
                        static_cast<int>(std::lround(arrow->strokeWidthPx / dpr)));
                    ringColor =
                        QColor(arrow->color.r, arrow->color.g, arrow->color.b, arrow->color.a);
                } else if (const auto* brush = std::get_if<core::BrushAnnotation>(item)) {
                    const core::PhysicalPoint refPt =
                        brush->points.empty() ? session_.selection().topLeft()
                                              : brush->points.front();
                    const double dpr = activeDprAt(refPt);
                    currentLogical = core::clampAnnotationStrokeWidth(
                        static_cast<int>(std::lround(brush->strokeWidthPx / dpr)));
                    ringColor =
                        QColor(brush->color.r, brush->color.g, brush->color.b, brush->color.a);
                }
            }
        }

        const int nextLogical = core::stepAnnotationStrokeWidth(currentLogical, notches);
        strokeWidthLogical_ = nextLogical;
        scheduleWheelSettingsSave();
        if (styleBar_) {
            const QSignalBlocker blocker(styleBar_);
            styleBar_->setSelectedStrokeWidth(nextLogical);
        }
        if (selectedAnnotationIndex_.has_value()) {
            const std::uint64_t key = nextOrActiveWheelCoalesceKey(*selectedAnnotationIndex_);
            applyStyleToSelectedAnnotation(
                std::nullopt, nextLogical, std::nullopt, std::nullopt, std::nullopt, key);
        }

        indicator.kind = CaptureOverlayWidget::WheelThicknessIndicator::Kind::StrokeRing;
        indicator.visualExtentLogical = static_cast<qreal>(nextLogical);
        indicator.accentColor = ringColor;
        indicator.labelText = QStringLiteral("%1 px").arg(nextLogical);
    } else if (targetTool == core::AnnotationTool::Mosaic) {
        if (mosaicShape_ == core::MosaicShape::Brush) {
            const int nextBrush = core::stepMosaicBrushWidth(mosaicBrushWidthLogical_, notches);
            mosaicBrushWidthLogical_ = nextBrush;
            scheduleWheelSettingsSave();
            if (styleBar_) {
                const QSignalBlocker blocker(styleBar_);
                styleBar_->setSelectedMosaicBrushWidth(nextBrush);
            }

            indicator.kind = CaptureOverlayWidget::WheelThicknessIndicator::Kind::StrokeRing;
            indicator.visualExtentLogical = static_cast<qreal>(nextBrush);
            indicator.accentColor = toolbar_theme::checkedBorder();
            indicator.labelText = QStringLiteral("%1 px").arg(nextBrush);
        } else {
            const int nextBlock = core::stepMosaicBlockSize(mosaicBlockSizePx_, notches);
            mosaicBlockSizePx_ = nextBlock;
            scheduleWheelSettingsSave();
            if (styleBar_) {
                const QSignalBlocker blocker(styleBar_);
                styleBar_->setSelectedMosaicBlockSize(nextBlock);
            }

            // Convert physical mosaic block size to exact logical widget pixels so the preview
            // square matches rendered mosaic cells 1:1 on 125%/150%/200% displays.
            const qreal monDpr = std::max<qreal>(1.0, sourceOverlay->monitor().devicePixelRatio);
            indicator.kind = CaptureOverlayWidget::WheelThicknessIndicator::Kind::MosaicBlock;
            indicator.visualExtentLogical =
                std::max<qreal>(4.0, static_cast<qreal>(nextBlock) / monDpr);
            indicator.accentColor = toolbar_theme::checkedBorder();
            indicator.labelText = QStringLiteral("%1 px").arg(nextBlock);
        }
    } else if (targetTool == core::AnnotationTool::Text) {
        int currentFont = fontSizeLogical_;
        if (selectedAnnotationIndex_.has_value()) {
            if (const core::AnnotationItem* item = annotationDoc_.at(*selectedAnnotationIndex_)) {
                if (const auto* text = std::get_if<core::TextAnnotation>(item)) {
                    const CaptureOverlayWidget* host = overlayContaining(text->anchor);
                    currentFont = (host != nullptr)
                        ? host->physicalFontSizeToLogical(text->fontPixelSize)
                        : core::clampAnnotationFontSize(static_cast<int>(
                              std::lround(text->fontPixelSize / activeDprAt(text->anchor))));
                }
            }
        }

        const int nextFont = core::stepAnnotationFontSize(currentFont, notches);
        fontSizeLogical_ = nextFont;
        scheduleWheelSettingsSave();
        if (styleBar_) {
            const QSignalBlocker blocker(styleBar_);
            styleBar_->setSelectedFontSize(nextFont);
        }
        if (selectedAnnotationIndex_.has_value()) {
            const std::uint64_t key = nextOrActiveWheelCoalesceKey(*selectedAnnotationIndex_);
            applyStyleToSelectedAnnotation(
                std::nullopt, std::nullopt, nextFont, std::nullopt, std::nullopt, key);
        }

        indicator.kind = CaptureOverlayWidget::WheelThicknessIndicator::Kind::TextSize;
        indicator.labelText = QStringLiteral("Aa %1 px").arg(nextFont);
    } else if (targetTool == core::AnnotationTool::Eraser) {
        const int nextEraser = core::stepEraserDiameter(eraserWidthLogical_, notches);
        eraserWidthLogical_ = nextEraser;
        scheduleWheelSettingsSave();
        if (styleBar_) {
            const QSignalBlocker blocker(styleBar_);
            styleBar_->setSelectedEraserWidth(nextEraser);
        }

        const core::PhysicalPoint cursorPos = capturer_.currentCursorPhysicalPos();
        updateEraserVisuals(cursorPos);

        const bool insideSelection = session_.selection().contains(cursorPos);
        indicator.kind = insideSelection
                             ? CaptureOverlayWidget::WheelThicknessIndicator::Kind::EraserSize
                             : CaptureOverlayWidget::WheelThicknessIndicator::Kind::StrokeRing;
        indicator.visualExtentLogical = static_cast<qreal>(nextEraser);
        indicator.accentColor = toolbar_theme::textPrimary();
        indicator.labelText = QStringLiteral("%1 px").arg(nextEraser);
    }

    // Multi-monitor hygiene: clear any active indicator on sibling monitors before showing here.
    for (auto& overlay : overlays_) {
        if (overlay && overlay.data() != sourceOverlay) {
            overlay->clearWheelThicknessIndicator();
        }
    }
    sourceOverlay->showWheelThicknessIndicator(indicator);
}

void CaptureController::updateUndoRedoUi() {
    if (actionBar_) {
        actionBar_->setUndoRedoState(commandStack_.canUndo(), commandStack_.canRedo());
    }
}

void CaptureController::updateHistoryBadgeToOverlays() {
    if (!historyNav_.isViewingHistory()) {
        for (auto& overlay : overlays_) {
            if (overlay) {
                overlay->setHistoryBadgeText(QString());
            }
        }
        return;
    }

    const core::HistoryCursorStatus st = historyNav_.status(historyStore_, session_.monitors());
    const std::string hint = core::formatHistoryBadgeHint(
        captureShortcuts_.historyPrev,
        captureShortcuts_.historyNext,
        localization_.resolvedLanguage());
    const QString hintText =
        QString::fromUtf8(hint.data(), static_cast<qsizetype>(hint.size()));
    QString badgeText =
        (st.oneBasedIndex > 0 && st.totalAvailable > 0)
            ? localization_.tr(core::TextKey::HistoryBadgeIndexed)
                  .arg(st.oneBasedIndex)
                  .arg(st.totalAvailable)
            : localization_.tr(core::TextKey::HistoryBadgePlain);
    if (!hintText.isEmpty()) {
        badgeText += QStringLiteral("  ") + hintText;
    }

    CaptureOverlayWidget* owner = badgeOwnerForRect(session_.selection());
    if (owner == nullptr) {
        for (const auto& overlay : overlays_) {
            if (overlay && overlay->monitor().isPrimary) {
                owner = overlay.data();
                break;
            }
        }
    }
    if (owner == nullptr && !overlays_.empty()) {
        owner = overlays_.front().data();
    }

    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->setHistoryBadgeText(overlay.data() == owner ? badgeText : QString());
        }
    }
}

void CaptureController::navigateHistoryOlder() {
    const auto& liveMonitors = session_.monitors();
    for (;;) {
        const auto target = historyNav_.peekOlder(historyStore_, liveMonitors);
        if (!target.has_value()) {
            return;
        }
        if (switchToHistorySlot(*target)) {
            return;
        }
    }
}

void CaptureController::navigateHistoryNewer() {
    const auto& liveMonitors = session_.monitors();
    for (;;) {
        const auto target = historyNav_.peekNewer(historyStore_, liveMonitors);
        if (!target.has_value()) {
            return;
        }
        if (switchToHistorySlot(*target)) {
            return;
        }
    }
}

bool CaptureController::switchToHistorySlot(std::uint64_t targetEntryId) {
    if (!session_.isActive() || targetEntryId == historyNav_.activeEntryId()) {
        return true;
    }

    std::vector<QImage> targetImages;
    const core::CaptureHistoryEntry* targetEntry = nullptr;

    if (targetEntryId == 0) {
        if (liveCapturedImages_.size() != capturedMonitors_.size()) {
            return false;
        }
        targetImages = liveCapturedImages_;
    } else {
        targetEntry = historyStore_.findById(targetEntryId);
        if (targetEntry == nullptr) {
            return false;
        }
        auto loaded = historyStorage_.loadEntryImages(*targetEntry);
        if (!loaded.has_value() || loaded->size() != capturedMonitors_.size()) {
            if (auto removedDir = historyStore_.removeEntry(targetEntryId)) {
                historyStorage_.deleteDirectoriesAsync({*removedDir});
            }
            return false;
        }
        targetImages = std::move(*loaded);
    }

    // Stash current slot's unsaved selection & annotations for this session.
    sessionDrafts_[historyNav_.activeEntryId()] = SessionSlotDraft{
        .selection = session_.selection(),
        .annotations = annotationDoc_.items(),
    };

    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    clearAllWheelIndicators();
    if (ocrPanel_ && ocrPanel_->isVisible()) {
        closeOcrPanel(false);
    } else {
        clearOverlayTranslation(true);
        lastCompletedOcrGen_ = 0;
        lastOcrSelectionPhys_ = {};
        lastOcrTextLines_.clear();
    }
    if (styleBar_) {
        styleBar_->closePresetPopup();
    }

    eyedropperActive_ = false;
    eyedropperHadInlineText_ = false;
    eyedropperHadOcrPanel_ = false;
    suppressNextLeftRelease_ = false;
    clearMagnifierOnOverlays();

    isDrawingAnnotation_ = false;
    activePreviewItem_.reset();
    isErasing_ = false;
    eraserModifiedAny_ = false;
    eraserBeforeItems_.clear();
    eraserGestureDirtyBounds_ = {};
    selectedAnnotationIndex_.reset();
    hiddenAnnotationIndex_.reset();
    reEditingTextIndex_.reset();
    reEditingTextOriginal_.reset();
    isEditingAnnotation_ = false;
    editingAnnotationHandle_ = core::AnnotationHandle::None;
    editingOriginalItem_.reset();
    resetWheelEditState();
    activeTool_ = core::AnnotationTool::None;
    if (actionBar_) {
        actionBar_->setActiveTool(core::AnnotationTool::None);
    }

    historyNav_.setActiveEntryId(targetEntryId);

    for (std::size_t i = 0; i < capturedMonitors_.size(); ++i) {
        capturedMonitors_[i].image = targetImages[i];
        if (i < overlays_.size() && overlays_[i]) {
            overlays_[i]->setCapturedImage(targetImages[i]);
        }
    }

    core::PhysicalRect targetSelection{};
    std::vector<core::AnnotationItem> targetAnnotations;
    if (const auto it = sessionDrafts_.find(targetEntryId); it != sessionDrafts_.end()) {
        targetSelection = it->second.selection;
        targetAnnotations = it->second.annotations;
    } else if (targetEntry != nullptr) {
        targetSelection = targetEntry->selection;
        targetAnnotations = targetEntry->annotations;
    }

    const bool isLive = (targetEntryId == 0);
    if (!isLive) {
        cancelPendingSubElementScan();
    }
    session_.setWindowHoverEnabled(isLive);
    session_.restoreSelection(targetSelection);
    annotationDoc_.replaceAll(std::move(targetAnnotations));
    commandStack_.clear();

    const core::PhysicalPoint cursorPos = capturer_.currentCursorPhysicalPos();
    if (isLive && session_.state() == core::CaptureState::Selecting) {
        // Safeguard 1: immediately restore Live window auto-detection & clean chrome on frame 1.
        if (actionBar_) {
            actionBar_->hide();
        }
        if (styleBar_) {
            styleBar_->hide();
        }
        for (auto& overlay : overlays_) {
            if (overlay) {
                overlay->setHoverHandle(core::ResizeHandle::None);
            }
        }
        session_.updateHoverWindow(cursorPos);
        requestSubElementsForHoveredWindowIfNeeded(cursorPos);
        updateMagnifierAtCursor(cursorPos);
    }

    syncOverlays();
    updateUndoRedoUi();
    updateHistoryBadgeToOverlays();
    updateActionBarPosition();

    if (session_.state() == core::CaptureState::Adjusting) {
        refreshHoverCursors(cursorPos);
    } else {
        for (auto& overlay : overlays_) {
            if (overlay) {
                overlay->setHoverHandle(core::ResizeHandle::None);
            }
        }
    }
    return true;
}

void CaptureController::recordOrUpdateHistoryBeforeEndSession() {
    const core::PhysicalRect sel = session_.selection();
    if (sel.isEmpty()) {
        return;
    }

    std::vector<core::AnnotationItem> annotations = annotationDoc_.items();
    if (historyNav_.isViewingHistory()) {
        // Re-commit from history: update selection & editable annotations in place (0 PNG re-encode).
        (void)historyStore_.updateEntryState(
            historyNav_.activeEntryId(), sel, std::move(annotations));
        return;
    }

    if (capturedMonitors_.empty()) {
        return;
    }

    std::vector<core::MonitorDescriptor> descriptors;
    std::vector<QImage> monitorImages;
    descriptors.reserve(capturedMonitors_.size());
    monitorImages.reserve(capturedMonitors_.size());
    for (const auto& mon : capturedMonitors_) {
        descriptors.push_back(mon.descriptor);
        monitorImages.push_back(mon.image);
    }

    const std::uint64_t entryId = historyStore_.allocateNextId();
    HistoryEntryPaths paths = historyStorage_.buildEntryPaths(entryId, descriptors.size());
    std::string fallbackDir = paths.entryDirPath;

    core::AddHistoryResult added = historyStore_.addPendingEntry(
        entryId,
        std::move(descriptors),
        sel,
        std::move(annotations),
        paths.entryDirPath,
        paths.monitorImagePaths);
    if (!added.evictedDirPaths.empty()) {
        historyStorage_.deleteDirectoriesAsync(std::move(added.evictedDirPaths));
    }

    historyStorage_.saveEntryImagesAsync(
        entryId,
        std::move(paths.entryDirPath),
        std::move(paths.monitorImagePaths),
        std::move(monitorImages),
        this,
        [this, fallbackDir = std::move(fallbackDir)](std::uint64_t completedId, bool ok) {
            if (ok) {
                if (!historyStore_.markEntryReady(completedId)) {
                    // Entry was evicted before background PNG write completed; remove orphan dir.
                    historyStorage_.deleteDirectoriesAsync({fallbackDir});
                    return;
                }
                if (session_.isActive() && historyNav_.isViewingHistory()) {
                    updateHistoryBadgeToOverlays();
                }
            } else {
                if (auto failedDir = historyStore_.removeEntry(completedId)) {
                    historyStorage_.deleteDirectoriesAsync({*failedDir});
                } else {
                    historyStorage_.deleteDirectoriesAsync({fallbackDir});
                }
            }
        });
}

void CaptureController::cancelPendingSubElementScan() {
    ++subElementSessionGen_;
    subElementScanInFlight_ = false;
    subElementDetector_.cancelPending(subElementSessionGen_);
}

void CaptureController::refreshLiveHover() {
    if (session_.state() != core::CaptureState::Selecting || session_.isDragging() ||
        historyNav_.isViewingHistory()) {
        return;
    }
    const auto cursorPos = capturer_.currentCursorPhysicalPos();
    if (session_.updateHoverWindow(cursorPos)) {
        syncSelectionAndHoverToOverlays();
    }
    // A partial result may need another pass even when the pointer stayed still.
    requestSubElementsForHoveredWindowIfNeeded(cursorPos);
}

void CaptureController::requestSubElementsForHoveredWindowIfNeeded(core::PhysicalPoint cursorPos) {
    if (!firstPaintLogged_ || subElementScanInFlight_ ||
        session_.state() != core::CaptureState::Selecting ||
        session_.isDragging() ||
        historyNav_.isViewingHistory()) {
        return;
    }

    const std::optional<core::WindowCandidate> hoveredWin = session_.hoveredTopLevelWindow();
    if (!hoveredWin.has_value() || hoveredWin->nativeHandle == 0 ||
        hoveredWin->bounds.isEmpty()) {
        return;
    }

    const std::uintptr_t hwnd = hoveredWin->nativeHandle;
    if (!session_.needsSubElementProbe(hwnd, cursorPos)) {
        return;
    }

    const core::PhysicalRect targetRect = session_.subElementProbeTargetRect(hwnd, cursorPos);
    if (targetRect.isEmpty()) {
        return;
    }
    // One outstanding request per generation. Hover keeps updating from memory
    // while it runs, and completion re-samples the latest point (including A-B-A).
    const bool initialProbe = !session_.hasSubElementsForWindow(hwnd);
    subElementScanInFlight_ = true;
    const std::uint64_t gen = subElementSessionGen_;
    const QPointer<CaptureController> self(this);

    subElementDetector_.requestSubElements(
        platform::SubElementRequest{
            .sessionGeneration = gen,
            .windowHandle = hwnd,
            .windowBounds = hoveredWin->bounds,
            .cursorPoint = cursorPos,
            .hasCursorPoint = true,
            .initialProbe = initialProbe,
            .includeChildHwnds = initialProbe,
            .probeTargetRect = targetRect,
        },
        [self, cursorPos](std::uint64_t completedGen,
                           std::uintptr_t completedHwnd,
                           platform::SubElementScanResult scanResult) {
            if (QCoreApplication::instance() == nullptr) {
                return;
            }
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self,
                 completedGen,
                 completedHwnd,
                 cursorPos,
                 result = std::move(scanResult)]() mutable {
                    if (!self) {
                        return;
                    }
                    if (completedGen != self->subElementSessionGen_) {
                        return;
                    }

                    self->subElementScanInFlight_ = false;
                    self->session_.mergeSubElementScan(completedHwnd, cursorPos, std::move(result));
                    self->refreshLiveHover();
                },
                Qt::QueuedConnection);
        });
}

CaptureOverlayWidget* CaptureController::badgeOwnerForRect(
    core::PhysicalRect activeRect) const noexcept {
    if (activeRect.isEmpty()) {
        return nullptr;
    }

    CaptureOverlayWidget* firstIntersecting = nullptr;
    for (const auto& overlay : overlays_) {
        if (!overlay) {
            continue;
        }
        const core::PhysicalRect overlap =
            activeRect.intersected(overlay->monitor().physicalBounds);
        if (overlap.isEmpty()) {
            continue;
        }
        if (firstIntersecting == nullptr) {
            firstIntersecting = overlay.data();
        }
        if (overlap.left() == activeRect.left() && overlap.top() == activeRect.top()) {
            return overlay.data();
        }
    }

    // Safeguard 4: if topLeft lies in a non-rectangular multi-monitor dead corner,
    // fall back cleanly to the first intersecting monitor.
    return firstIntersecting;
}

void CaptureController::syncSelectionAndHoverToOverlays() {
    const core::PhysicalRect sel = session_.selection();
    const std::optional<core::PhysicalRect> hover = session_.hoveredWindowRect();
    const core::PhysicalRect activeRect =
        !sel.isEmpty() ? sel : hover.value_or(core::PhysicalRect{});
    const CaptureOverlayWidget* badgeOwner = badgeOwnerForRect(activeRect);

    const bool showHandles = session_.state() == core::CaptureState::Adjusting &&
                             !session_.isDragging() &&
                             activeTool_ == core::AnnotationTool::None;

    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->setSelectionVisual(
                sel, showHandles, hover, overlay.data() == badgeOwner);
        }
    }
}

void CaptureController::syncOverlays() {
    syncSelectionAndHoverToOverlays();
    syncCommittedAnnotationsToOverlays();
    syncSelectionChromeToOverlays();
}

void CaptureController::syncCommittedAnnotationsToOverlays(
    std::optional<core::PhysicalRect> dirtyGlobalPhys) {
    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->syncCommittedAnnotations(
                annotationDoc_, hiddenAnnotationIndex_, dirtyGlobalPhys);
        }
    }
}

void CaptureController::syncPreviewAnnotationToOverlays() {
    const bool showChrome = isEditingAnnotation_ && activePreviewItem_.has_value();
    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->setPreviewAnnotation(activePreviewItem_, showChrome);
        }
    }
}

void CaptureController::syncSelectionChromeToOverlays() {
    std::optional<core::AnnotationItem> chromeItem;
    if (selectedAnnotationIndex_.has_value() && !reEditingTextIndex_.has_value() &&
        !hiddenAnnotationIndex_.has_value()) {
        if (const core::AnnotationItem* item = annotationDoc_.at(*selectedAnnotationIndex_)) {
            if (!std::holds_alternative<core::MosaicAnnotation>(*item)) {
                chromeItem = *item;
            }
        }
    }

    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->setSelectedAnnotationChrome(chromeItem);
        }
    }
}

core::AnnotationTool CaptureController::effectiveStyleTool() const noexcept {
    if (reEditingTextIndex_.has_value()) {
        return core::AnnotationTool::Text;
    }
    if (selectedAnnotationIndex_.has_value()) {
        if (const core::AnnotationItem* item = annotationDoc_.at(*selectedAnnotationIndex_)) {
            if (std::holds_alternative<core::BoxAnnotation>(*item)) {
                return core::AnnotationTool::Box;
            }
            if (std::holds_alternative<core::ArrowAnnotation>(*item)) {
                return core::AnnotationTool::Arrow;
            }
            if (std::holds_alternative<core::BrushAnnotation>(*item)) {
                return core::AnnotationTool::Brush;
            }
            if (std::holds_alternative<core::TextAnnotation>(*item)) {
                return core::AnnotationTool::Text;
            }
        }
    }
    return activeTool_;
}

void CaptureController::syncStyleBarToState() {
    if (!styleBar_) {
        return;
    }

    // Safeguard 1: block signals while syncing style bar to selected/re-edited annotation state.
    const QSignalBlocker blocker(styleBar_);
    const core::AnnotationTool tool = effectiveStyleTool();
    styleBar_->setActiveTool(tool);

    if (reEditingTextIndex_.has_value()) {
        styleBar_->setSelectedColor(annotationColor_);
        styleBar_->setSelectedTextFormat(textFormat_);
        styleBar_->setSelectedFontSize(fontSizeLogical_);
        return;
    }

    if (selectedAnnotationIndex_.has_value()) {
        if (const core::AnnotationItem* item = annotationDoc_.at(*selectedAnnotationIndex_)) {
            if (const auto* box = std::get_if<core::BoxAnnotation>(item)) {
                const double dpr = activeDprAt(box->bounds.topLeft());
                const int logicalStroke =
                    std::max(1, static_cast<int>(std::lround(box->strokeWidthPx / dpr)));
                styleBar_->setSelectedColor(
                    QColor(box->color.r, box->color.g, box->color.b, box->color.a));
                styleBar_->setSelectedStrokeWidth(logicalStroke);
                return;
            }
            if (const auto* arrow = std::get_if<core::ArrowAnnotation>(item)) {
                const double dpr = activeDprAt(arrow->start);
                const int logicalStroke =
                    std::max(1, static_cast<int>(std::lround(arrow->strokeWidthPx / dpr)));
                styleBar_->setSelectedColor(
                    QColor(arrow->color.r, arrow->color.g, arrow->color.b, arrow->color.a));
                styleBar_->setSelectedStrokeWidth(logicalStroke);
                styleBar_->setSelectedArrowLinePreset(
                    core::arrowLinePresetFromStyles(arrow->headStyle, arrow->strokeStyle));
                return;
            }
            if (const auto* brush = std::get_if<core::BrushAnnotation>(item)) {
                const core::PhysicalPoint refPt =
                    brush->points.empty() ? session_.selection().topLeft() : brush->points.front();
                const double dpr = activeDprAt(refPt);
                const int logicalStroke = core::clampAnnotationStrokeWidth(
                    static_cast<int>(std::lround(brush->strokeWidthPx / dpr)));
                styleBar_->setSelectedColor(
                    QColor(brush->color.r, brush->color.g, brush->color.b, brush->color.a));
                styleBar_->setSelectedStrokeWidth(logicalStroke);
                return;
            }
            if (const auto* text = std::get_if<core::TextAnnotation>(item)) {
                const CaptureOverlayWidget* host = overlayContaining(text->anchor);
                const int logicalFont = (host != nullptr)
                    ? host->physicalFontSizeToLogical(text->fontPixelSize)
                    : core::clampAnnotationFontSize(static_cast<int>(std::lround(
                          text->fontPixelSize / activeDprAt(text->anchor))));
                styleBar_->setSelectedColor(
                    QColor(text->color.r, text->color.g, text->color.b, text->color.a));
                styleBar_->setSelectedTextFormat(text->formatStyle());
                styleBar_->setSelectedFontSize(logicalFont);
                return;
            }
        }
    }

    styleBar_->setSelectedColor(annotationColor_);
    styleBar_->setSelectedStrokeWidth(strokeWidthLogical_);
    styleBar_->setSelectedArrowLinePreset(arrowLinePreset_);
    styleBar_->setSelectedTextFormat(textFormat_);
    styleBar_->setSelectedFontSize(fontSizeLogical_);
    styleBar_->setSelectedMosaicShape(mosaicShape_);
    styleBar_->setSelectedMosaicBlockSize(mosaicBlockSizePx_);
    styleBar_->setSelectedMosaicBrushWidth(mosaicBrushWidthLogical_);
    styleBar_->setSelectedEraserWidth(eraserWidthLogical_);
}

void CaptureController::refreshHoverCursors(core::PhysicalPoint globalPos) {
    if (session_.state() != core::CaptureState::Adjusting || session_.isDragging() ||
        isDrawingAnnotation_ || isEditingAnnotation_ || isErasing_ || hasActiveInlineText()) {
        return;
    }

    if (activeTool_ == core::AnnotationTool::Eraser) {
        updateEraserVisuals(globalPos);
        return;
    }

    const bool insideSel = session_.selection().contains(globalPos);
    const int hitMargin = annotationHitMarginPhysical(globalPos);

    for (auto& overlay : overlays_) {
        if (!overlay) {
            continue;
        }
        const int handleRadius = overlay->handleHitRadiusPhysical();

        if (activeTool_ == core::AnnotationTool::Mosaic) {
            overlay->setToolCursor(activeTool_, insideSel);
            continue;
        }

        if (activeTool_ == core::AnnotationTool::None) {
            const auto outerHit = session_.hitTest(globalPos, handleRadius);
            if (outerHit != core::ResizeHandle::None && outerHit != core::ResizeHandle::MoveBody) {
                overlay->setHoverHandle(outerHit);
                continue;
            }
        }

        const core::AnnotationHitResult annHit = core::hitTestDocument(
            annotationDoc_, globalPos, selectedAnnotationIndex_, handleRadius, hitMargin);
        if (annHit.hit()) {
            overlay->setAnnotationEditCursor(annHit.handle);
            continue;
        }

        if (activeTool_ == core::AnnotationTool::None) {
            const auto selHit = session_.hitTest(globalPos, handleRadius);
            overlay->setHoverHandle(selHit);
        } else {
            overlay->setToolCursor(activeTool_, insideSel);
        }
    }
}

QRect CaptureController::physicalRectToDesktopLogical(const core::MonitorDescriptor& targetMon,
                                                      core::PhysicalRect physRect,
                                                      QRect* outMonitorLogical,
                                                      QScreen** outScreen) const {
    const CaptureOverlayWidget* liveOverlay = nullptr;
    for (const auto& ov : overlays_) {
        if (ov && ov->monitor().physicalBounds == targetMon.physicalBounds &&
            ov->monitor().id == targetMon.id) {
            liveOverlay = ov.data();
            break;
        }
    }
    if (liveOverlay == nullptr) {
        for (const auto& ov : overlays_) {
            if (ov && ov->monitor().id == targetMon.id) {
                liveOverlay = ov.data();
                break;
            }
        }
    }

    QRect monitorLogical(targetMon.logicalBounds.x,
                         targetMon.logicalBounds.y,
                         targetMon.logicalBounds.width,
                         targetMon.logicalBounds.height);
    QScreen* targetScreen = findBestQtScreenForDescriptor(targetMon);

    if (liveOverlay != nullptr && !liveOverlay->geometry().isEmpty()) {
        monitorLogical = liveOverlay->geometry();
        if (const QWindow* handle = liveOverlay->windowHandle();
            handle != nullptr && handle->screen() != nullptr) {
            targetScreen = handle->screen();
        }
    }

    if (outMonitorLogical != nullptr) {
        *outMonitorLogical = monitorLogical;
    }
    if (outScreen != nullptr) {
        *outScreen = targetScreen;
    }

    if (physRect.isEmpty() || targetMon.physicalBounds.width <= 0 ||
        targetMon.physicalBounds.height <= 0 || monitorLogical.width() <= 0 ||
        monitorLogical.height() <= 0) {
        return {};
    }

    const double scaleX =
        static_cast<double>(monitorLogical.width()) /
        static_cast<double>(targetMon.physicalBounds.width);
    const double scaleY =
        static_cast<double>(monitorLogical.height()) /
        static_cast<double>(targetMon.physicalBounds.height);

    const int lx1 = monitorLogical.x() +
                    static_cast<int>(std::floor(
                        static_cast<double>(physRect.left() - targetMon.physicalBounds.x) *
                        scaleX));
    const int ly1 = monitorLogical.y() +
                    static_cast<int>(std::floor(
                        static_cast<double>(physRect.top() - targetMon.physicalBounds.y) *
                        scaleY));
    const int lx2 = monitorLogical.x() +
                    static_cast<int>(std::ceil(
                        static_cast<double>(physRect.right() - targetMon.physicalBounds.x) *
                        scaleX));
    const int ly2 = monitorLogical.y() +
                    static_cast<int>(std::ceil(
                        static_cast<double>(physRect.bottom() - targetMon.physicalBounds.y) *
                        scaleY));
    return QRect(lx1, ly1, std::max(1, lx2 - lx1), std::max(1, ly2 - ly1));
}

void CaptureController::updateActionBarPosition() {
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    clearAllWheelIndicators();

    if (!actionBar_) {
        return;
    }

    if (session_.state() != core::CaptureState::Adjusting || session_.isDragging() ||
        !session_.hasSelection()) {
        actionBar_->hide();
        if (styleBar_) {
            styleBar_->hide();
        }
        return;
    }

    const core::PhysicalRect sel = session_.selection();
    const core::MonitorDescriptor* targetMon = session_.monitorForRect(sel);
    if (targetMon == nullptr) {
        actionBar_->hide();
        if (styleBar_) {
            styleBar_->hide();
        }
        return;
    }

    const core::PhysicalRect overlap = sel.intersected(targetMon->physicalBounds);
    const core::PhysicalRect anchorPhys = overlap.isEmpty() ? sel : overlap;

    QRect monitorLogical;
    QScreen* targetScreen = nullptr;
    const QRect selLogicalDesktop =
        physicalRectToDesktopLogical(*targetMon, anchorPhys, &monitorLogical, &targetScreen);

    actionBar_->positionForSelection(selLogicalDesktop, monitorLogical, targetScreen);
    actionBar_->show();
    actionBar_->raise();

    if (styleBar_) {
        const core::AnnotationTool styleTool = effectiveStyleTool();
        if (styleTool == core::AnnotationTool::None) {
            styleBar_->hide();
        } else {
            syncStyleBarToState();
            styleBar_->positionRelativeToActionBar(
                actionBar_->geometry(), monitorLogical, targetScreen);
            styleBar_->show();
            styleBar_->raise();
        }
    }

    if (ocrPanel_ && ocrPanel_->isVisible()) {
        repositionOcrPanel();
    }
}

QImage CaptureController::composeCroppedSelection(SelectionComposeMode mode) const {
    const core::PhysicalRect sel = session_.selection();
    if (sel.isEmpty()) {
        return {};
    }

    // Build untouched base image (normalized to 0xFF alpha on captured pixels,
    // transparent 0x00000000 on any L-shaped non-rectangular dead zones).
    QImage baseImage(sel.width, sel.height, QImage::Format_ARGB32);
    if (baseImage.isNull()) {
        return {};
    }
    baseImage.fill(0x00000000u);

    for (const auto& mon : capturedMonitors_) {
        const core::PhysicalRect overlap = sel.intersected(mon.descriptor.physicalBounds);
        if (overlap.isEmpty()) {
            continue;
        }

        const int srcOffsetX = overlap.x - mon.descriptor.physicalBounds.x;
        const int srcOffsetY = overlap.y - mon.descriptor.physicalBounds.y;
        const int dstOffsetX = overlap.x - sel.x;
        const int dstOffsetY = overlap.y - sel.y;

        for (int row = 0; row < overlap.height; ++row) {
            const auto* srcLine =
                reinterpret_cast<const std::uint32_t*>(mon.image.constScanLine(srcOffsetY + row)) +
                srcOffsetX;
            auto* dstLine =
                reinterpret_cast<std::uint32_t*>(baseImage.scanLine(dstOffsetY + row)) +
                dstOffsetX;
            for (int col = 0; col < overlap.width; ++col) {
                dstLine[col] = srcLine[col] | 0xFF000000u;
            }
        }
    }

    if (mode == SelectionComposeMode::CleanBase) {
        return baseImage;
    }

    const core::AnnotationRenderFilter renderFilter =
        (mode == SelectionComposeMode::OcrRedacted)
            ? core::AnnotationRenderFilter::RedactionsOnly
            : core::AnnotationRenderFilter::All;

    const bool hasOverlayPatches =
        (mode == SelectionComposeMode::FullExport) && overlayTranslationEnabled_ &&
        !overlayTranslationPatches_.empty();
    const bool hasRenderableAnnotations =
        (renderFilter == core::AnnotationRenderFilter::All)
            ? !annotationDoc_.empty()
            : std::any_of(annotationDoc_.items().begin(),
                          annotationDoc_.items().end(),
                          core::isOcrRedactingAnnotation);
    if (!hasRenderableAnnotations && !hasOverlayPatches) {
        return baseImage;
    }

    // Keep baseImage untouched so MosaicCache always samples original pixels (100% WYSIWYG).
    QImage composited = baseImage.copy();
    MosaicCache exportMosaicCache;
    {
        QPainter painter(&composited);
        painter.setClipRect(composited.rect());
        if (hasOverlayPatches) {
            OverlayTranslationRenderer::renderOverlayPatches(
                painter,
                QPointF(0.0, 0.0),
                1.0,
                1.0,
                overlayTranslationPatches_,
                composited.width(),
                composited.height());
        }
        if (hasRenderableAnnotations) {
            AnnotationRenderer::renderDocument(painter,
                                               annotationDoc_,
                                               sel.topLeft(),
                                               exportMosaicCache,
                                               baseImage,
                                               std::nullopt,
                                               std::nullopt,
                                               renderFilter);
        }
    }
    return composited;
}

void CaptureController::onPointerPressed(core::PhysicalPoint fallbackPos,
                                         int handleRadiusPx,
                                         Qt::MouseButton button) {
    (void)fallbackPos;
    if (!session_.isActive()) {
        return;
    }

    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    clearAllWheelIndicators();

    if (standaloneColorPickerActive_) {
        if (button == Qt::LeftButton) {
            commitColorPickToClipboard(capturer_.currentCursorPhysicalPos());
        } else if (button == Qt::RightButton) {
            endSession();
        }
        return;
    }

    if (eyedropperActive_) {
        if (button == Qt::LeftButton) {
            const core::PhysicalPoint globalPos = capturer_.currentCursorPhysicalPos();
            std::optional<QColor> picked;
            if (const CaptureOverlayWidget* target = overlayContaining(globalPos)) {
                if (const auto sampled = target->samplePixelAtGlobalPhysical(globalPos)) {
                    picked = QColor(sampled->r, sampled->g, sampled->b);
                }
            }
            suppressNextLeftRelease_ = true;
            exitEyedropperMode(picked.has_value(), picked);
        } else if (button == Qt::RightButton) {
            exitEyedropperMode(false, std::nullopt);
        }
        return;
    }

    if (button == Qt::RightButton) {
        // Progressive back-out:
        // 1. Mid-drag annotation edit -> cancel edit & restore original item
        // 2. Mid-drag new stroke -> cancel active stroke
        // 3. Open inline text -> cancel active text box (restores original if re-editing)
        // 4. Selected annotation -> clear annotation selection
        // 5. Active annotation tool -> exit back to AnnotationTool::None
        // 6. Mid-drag capture selection -> cancel capture drag
        // 7. 2-step right-click: Adjusting -> clear selection; Selecting -> cancel session.
        if (isEditingAnnotation_) {
            cancelActiveAnnotationEdit();
            return;
        }
        if (isErasing_) {
            cancelActiveErase();
            return;
        }
        if (isDrawingAnnotation_) {
            cancelActiveStroke();
            return;
        }
        if (hasActiveInlineText()) {
            cancelActiveInlineText();
            return;
        }
        if (selectedAnnotationIndex_.has_value()) {
            clearSelectedAnnotation(true);
            return;
        }
        if (activeTool_ != core::AnnotationTool::None) {
            setActiveTool(core::AnnotationTool::None);
            return;
        }
        if (ocrPanel_ && ocrPanel_->isVisible()) {
            closeOcrPanel(true);
            return;
        }

        if (session_.isDragging()) {
            // Safeguard 2: right-click mid-drag cancels drag cleanly back to Selecting/Adjusting
            // without ending the whole session or allowing stale release completion.
            session_.cancelDrag();
            if (session_.state() == core::CaptureState::Selecting) {
                const auto cursorPos = capturer_.currentCursorPhysicalPos();
                session_.updateHoverWindow(cursorPos);
                syncSelectionAndHoverToOverlays();
                requestSubElementsForHoveredWindowIfNeeded(cursorPos);
                updateMagnifierAtCursor(cursorPos);
            } else {
                syncOverlays();
                updateActionBarPosition();
            }
            return;
        }

        if (session_.state() == core::CaptureState::Adjusting && session_.hasSelection()) {
            // Safeguard 5: clear all annotation selection/edit state on 2-step reset.
            selectedAnnotationIndex_.reset();
            hiddenAnnotationIndex_.reset();
            reEditingTextIndex_.reset();
            reEditingTextOriginal_.reset();
            isEditingAnnotation_ = false;
            editingOriginalItem_.reset();
            activePreviewItem_.reset();

            annotationDoc_.clear();
            commandStack_.clear();
            clearOverlayTranslation(true);
            lastCompletedOcrGen_ = 0;
            lastOcrSelectionPhys_ = {};
            lastOcrTextLines_.clear();
            updateUndoRedoUi();
            session_.clearSelection();
            if (actionBar_) {
                actionBar_->hide();
            }
            if (styleBar_) {
                styleBar_->hide();
            }
            const auto cursorPos = capturer_.currentCursorPhysicalPos();
            session_.updateHoverWindow(cursorPos);
            syncOverlays();
            updateHistoryBadgeToOverlays();
            requestSubElementsForHoveredWindowIfNeeded(cursorPos);
            for (auto& overlay : overlays_) {
                if (overlay) {
                    overlay->setHoverHandle(core::ResizeHandle::None);
                }
            }
            updateMagnifierAtCursor(cursorPos);
        } else {
            endSession();
        }
        return;
    }

    if (button != Qt::LeftButton) {
        return;
    }

    // Safeguard 2: starting a drag/click on the capture overlay while CaptureOcrPanel stays
    // open restores keyboard focus to the active overlay so Ctrl+Z / Enter work seamlessly.
    if (ocrPanel_ && ocrPanel_->isVisible()) {
        restoreFocusToActiveOverlay();
    }

    // Clicking outside an active InlineTextEditor commits its text cleanly without
    // immediately spawning another stroke/editor on the same click.
    if (hasActiveInlineText()) {
        commitActiveInlineText();
        return;
    }

    const core::PhysicalPoint globalPos = capturer_.currentCursorPhysicalPos();

    // Post-draw annotation selection / edit check (works in None, Box, Arrow, Brush, Text modes;
    // Mosaic and Eraser act directly without hijacking clicks).
    if (session_.state() == core::CaptureState::Adjusting && session_.hasSelection() &&
        activeTool_ != core::AnnotationTool::Mosaic &&
        activeTool_ != core::AnnotationTool::Eraser) {
        bool allowAnnotationHit = true;
        if (activeTool_ == core::AnnotationTool::None) {
            const auto outerHit = session_.hitTest(globalPos, handleRadiusPx);
            if (outerHit != core::ResizeHandle::None && outerHit != core::ResizeHandle::MoveBody) {
                // Safeguard 5: outer 8 capture handles take priority & clear annotation selection.
                allowAnnotationHit = false;
            }
        }

        if (allowAnnotationHit) {
            const int hitMargin = annotationHitMarginPhysical(globalPos);
            const core::AnnotationHitResult annHit = core::hitTestDocument(
                annotationDoc_, globalPos, selectedAnnotationIndex_, handleRadiusPx, hitMargin);
            if (annHit.hit()) {
                if (const core::AnnotationItem* hitItem = annotationDoc_.at(annHit.index)) {
                    selectedAnnotationIndex_ = annHit.index;
                    isEditingAnnotation_ = true;
                    editingAnnotationHandle_ = annHit.handle;
                    editingDragStart_ = globalPos;
                    editingOriginalItem_ = *hitItem;
                    // Lazy hidden-index rebuild: defer hiding from committedLayer_ until first
                    // non-zero drag pixel so pure click-to-select does 0 layer rebuilds.
                    syncSelectionChromeToOverlays();
                    updateActionBarPosition();
                    return;
                }
            }
        }
    }

    // Clicking empty space or capture-frame handles clears any existing annotation selection.
    if (selectedAnnotationIndex_.has_value()) {
        clearSelectedAnnotation(true);
    }

    // Annotation tool mode (when Adjusting with a valid selection)
    if (session_.state() == core::CaptureState::Adjusting && session_.hasSelection() &&
        activeTool_ != core::AnnotationTool::None) {
        if (!session_.selection().contains(globalPos)) {
            return;
        }

        if (activeTool_ == core::AnnotationTool::Text) {
            if (styleBar_) {
                if (styleBar_->isNumericInputOpen()) {
                    styleBar_->commitNumericInput();
                }
                if (styleBar_->isHexInputOpen()) {
                    styleBar_->commitHexInput(false);
                }
                if (styleBar_->hasOpenPopup()) {
                    styleBar_->closeActivePopup();
                }
            }
            if (CaptureOverlayWidget* targetOverlay = overlayContaining(globalPos)) {
                targetOverlay->beginInlineText(
                    globalPos, annotationColor_, fontSizeLogical_, textFormat_);
            }
            return;
        }

        const core::PhysicalPoint clamped = clampToSelection(globalPos);

        if (activeTool_ == core::AnnotationTool::Eraser) {
            isErasing_ = true;
            eraserModifiedAny_ = false;
            eraserBeforeItems_ = annotationDoc_.items();
            eraserGestureDirtyBounds_ = {};
            lastEraserPos_ = clamped;
            updateEraserVisuals(globalPos);
            applyEraserCapsuleStep(clamped, clamped);
            return;
        }

        const double dpr = activeDprAt(clamped);
        const int strokePx = std::max(1, static_cast<int>(std::lround(strokeWidthLogical_ * dpr)));
        const int brushPx =
            std::max(4, static_cast<int>(std::lround(mosaicBrushWidthLogical_ * dpr)));

        isDrawingAnnotation_ = true;
        annotationDragStart_ = clamped;

        switch (activeTool_) {
        case core::AnnotationTool::Box:
            activePreviewItem_ = core::BoxAnnotation{
                .bounds = {clamped.x, clamped.y, 0, 0},
                .color = activeRgbaColor(),
                .strokeWidthPx = strokePx,
            };
            break;
        case core::AnnotationTool::Arrow:
            activePreviewItem_ = core::ArrowAnnotation{
                .start = clamped,
                .end = clamped,
                .color = activeRgbaColor(),
                .strokeWidthPx = strokePx,
                .headStyle = core::headStyleForPreset(arrowLinePreset_),
                .strokeStyle = core::strokeStyleForPreset(arrowLinePreset_),
            };
            break;
        case core::AnnotationTool::Brush: {
            core::BrushAnnotation brush{};
            brush.color = activeRgbaColor();
            brush.strokeWidthPx = strokePx;
            (void)core::appendBrushPointDecimated(brush, clamped);
            activePreviewItem_ = std::move(brush);
            break;
        }
        case core::AnnotationTool::Mosaic:
            if (mosaicShape_ == core::MosaicShape::Rect) {
                activePreviewItem_ = core::MosaicAnnotation{
                    .shape = core::MosaicShape::Rect,
                    .points = {},
                    .rect = {clamped.x, clamped.y, 0, 0},
                    .brushWidthPx = brushPx,
                    .blockSizePx = mosaicBlockSizePx_,
                };
            } else {
                activePreviewItem_ = core::MosaicAnnotation{
                    .shape = core::MosaicShape::Brush,
                    .points = {clamped},
                    .rect = {},
                    .brushWidthPx = brushPx,
                    .blockSizePx = mosaicBlockSizePx_,
                };
            }
            break;
        case core::AnnotationTool::Text:
        case core::AnnotationTool::Eraser:
        case core::AnnotationTool::None:
            break;
        }

        syncPreviewAnnotationToOverlays();
        return;
    }

    // Standard selection / move / resize drag (or Snipaste-style click-vs-drag on hovered window)
    if (session_.state() == core::CaptureState::Selecting) {
        cancelPendingSubElementScan();
    }
    if (overlayTranslationEnabled_ || !overlayTranslationPatches_.empty() ||
        !overlayPendingBlocks_.empty()) {
        cancelCaptureTranslation();
        clearOverlayTranslation(true);
        lastCompletedOcrGen_ = 0;
        lastOcrSelectionPhys_ = {};
        lastOcrTextLines_.clear();
        if (ocrPanel_) {
            ocrPanel_->setOverlayAvailable(false);
        }
    }
    const double dpr = activeDprAt(globalPos);
    const int clickDragThresholdPx = std::max(4, static_cast<int>(std::lround(5.0 * dpr)));
    session_.beginDrag(globalPos, handleRadiusPx, clickDragThresholdPx);
    if (actionBar_) {
        actionBar_->hide();
    }
    if (styleBar_) {
        styleBar_->hide();
    }
    syncSelectionAndHoverToOverlays();
    if (!annotationDoc_.empty()) {
        syncCommittedAnnotationsToOverlays();
    }
}

void CaptureController::onPointerMoved(core::PhysicalPoint fallbackPos) {
    (void)fallbackPos;
    if (!session_.isActive()) {
        return;
    }

    const core::PhysicalPoint globalPos = capturer_.currentCursorPhysicalPos();

    if (standaloneColorPickerActive_ || eyedropperActive_) {
        updateMagnifierAtCursor(globalPos);
        return;
    }

    if (isEditingAnnotation_ && editingOriginalItem_.has_value()) {
        const int dx = globalPos.x - editingDragStart_.x;
        const int dy = globalPos.y - editingDragStart_.y;
        if (!hiddenAnnotationIndex_.has_value()) {
            if (dx == 0 && dy == 0) {
                return;
            }
            // Rebuild committedLayer_ once at drag start with the active item hidden.
            hiddenAnnotationIndex_ = selectedAnnotationIndex_;
            syncCommittedAnnotationsToOverlays();
            syncSelectionChromeToOverlays();
        }

        const core::PhysicalRect sel = session_.selection();
        if (editingAnnotationHandle_ == core::AnnotationHandle::Body) {
            activePreviewItem_ =
                core::moveAnnotationClamped(*editingOriginalItem_, dx, dy, sel);
        } else if (core::isBoxResizeHandle(editingAnnotationHandle_)) {
            if (const auto* box = std::get_if<core::BoxAnnotation>(&(*editingOriginalItem_))) {
                activePreviewItem_ =
                    core::resizeBoxByHandle(*box, editingAnnotationHandle_, globalPos, sel);
            }
        } else if (core::isArrowEndpointHandle(editingAnnotationHandle_)) {
            if (const auto* arrow = std::get_if<core::ArrowAnnotation>(&(*editingOriginalItem_))) {
                activePreviewItem_ =
                    core::moveArrowEndpoint(*arrow, editingAnnotationHandle_, globalPos, sel);
            }
        } else if (core::isTextResizeHandle(editingAnnotationHandle_)) {
            if (const auto* text = std::get_if<core::TextAnnotation>(&(*editingOriginalItem_))) {
                const double dpr = activeDprAt(text->anchor);
                const int minWidthPx = std::max(
                    24, static_cast<int>(std::lround(core::kMinTextWrapWidthLogicalPx * dpr)));
                core::TextAnnotation resized = core::resizeTextWidthByHandle(
                    *text, editingAnnotationHandle_, globalPos, sel, minWidthPx);
                resized.measuredSize = AnnotationRenderer::measureTextPhysicalSize(resized);
                activePreviewItem_ = std::move(resized);
            }
        }

        syncPreviewAnnotationToOverlays();
        return;
    }

    if (isErasing_) {
        const core::PhysicalPoint clamped = clampToSelection(globalPos);
        updateEraserVisuals(globalPos);
        if (clamped != lastEraserPos_) {
            applyEraserCapsuleStep(lastEraserPos_, clamped);
            lastEraserPos_ = clamped;
        }
        return;
    }

    if (isDrawingAnnotation_ && activePreviewItem_.has_value()) {
        const core::PhysicalPoint clamped = clampToSelection(globalPos);

        if (auto* box = std::get_if<core::BoxAnnotation>(&(*activePreviewItem_))) {
            box->bounds = core::PhysicalRect::fromPoints(annotationDragStart_, clamped);
        } else if (auto* arrow = std::get_if<core::ArrowAnnotation>(&(*activePreviewItem_))) {
            arrow->end = clamped;
        } else if (auto* brush = std::get_if<core::BrushAnnotation>(&(*activePreviewItem_))) {
            if (core::appendBrushPointDecimated(*brush, clamped)) {
                for (auto& overlay : overlays_) {
                    if (overlay) {
                        overlay->appendPreviewBrushPoint(clamped);
                    }
                }
            }
            return;
        } else if (auto* mosaic = std::get_if<core::MosaicAnnotation>(&(*activePreviewItem_))) {
            if (mosaic->shape == core::MosaicShape::Rect) {
                mosaic->rect = core::PhysicalRect::fromPoints(annotationDragStart_, clamped);
            } else {
                if (mosaic->points.empty()) {
                    mosaic->points.push_back(clamped);
                } else {
                    const auto& last = mosaic->points.back();
                    const int dx = clamped.x - last.x;
                    const int dy = clamped.y - last.y;
                    if (dx * dx + dy * dy >= kMosaicPointThinningSq) {
                        mosaic->points.push_back(clamped);
                    }
                }
            }
        }

        syncPreviewAnnotationToOverlays();
        return;
    }

    if (session_.isDragging()) {
        session_.updateDrag(globalPos);
        syncSelectionAndHoverToOverlays();
        if (historyNav_.isViewingHistory()) {
            updateHistoryBadgeToOverlays();
        }
        if (!annotationDoc_.empty()) {
            syncCommittedAnnotationsToOverlays();
        }
        if (isColorMagnifierActive()) {
            updateMagnifierAtCursor(globalPos);
        }
        return;
    }

    if (session_.state() == core::CaptureState::Selecting) {
        if (session_.updateHoverWindow(globalPos)) {
            syncSelectionAndHoverToOverlays();
        }
        requestSubElementsForHoveredWindowIfNeeded(globalPos);
        if (isColorMagnifierActive()) {
            updateMagnifierAtCursor(globalPos);
        }
        return;
    }

    if (session_.state() == core::CaptureState::Adjusting) {
        refreshHoverCursors(globalPos);
    }
}

void CaptureController::onPointerReleased(core::PhysicalPoint fallbackPos,
                                          Qt::MouseButton button) {
    (void)fallbackPos;
    if (!session_.isActive() || button != Qt::LeftButton) {
        return;
    }

    if (suppressNextLeftRelease_) {
        suppressNextLeftRelease_ = false;
        return;
    }

    if (standaloneColorPickerActive_ || eyedropperActive_) {
        return;
    }

    if (isEditingAnnotation_) {
        isEditingAnnotation_ = false;
        const bool hadHidden = hiddenAnnotationIndex_.has_value();
        auto original = std::move(editingOriginalItem_);
        auto preview = std::move(activePreviewItem_);
        editingOriginalItem_.reset();
        activePreviewItem_.reset();
        editingAnnotationHandle_ = core::AnnotationHandle::None;
        hiddenAnnotationIndex_.reset();

        // Safeguard 3: validate geometry before committing; revert cleanly if invalid or no-op.
        if (hadHidden && selectedAnnotationIndex_.has_value() && original.has_value() &&
            preview.has_value() && core::isAnnotationValid(*preview) && *preview != *original) {
            commandStack_.execute(std::make_unique<core::UpdateAnnotationCommand>(
                annotationDoc_, *selectedAnnotationIndex_, std::move(*original), std::move(*preview)));
            updateUndoRedoUi();
        }

        if (hadHidden) {
            syncCommittedAnnotationsToOverlays();
        }
        syncPreviewAnnotationToOverlays();
        syncSelectionChromeToOverlays();
        refreshHoverCursors(capturer_.currentCursorPhysicalPos());
        return;
    }

    if (isErasing_) {
        isErasing_ = false;
        auto beforeItems = std::move(eraserBeforeItems_);
        eraserBeforeItems_.clear();
        const bool modified = eraserModifiedAny_;
        eraserModifiedAny_ = false;
        const core::PhysicalRect gestureDirty = eraserGestureDirtyBounds_;
        eraserGestureDirtyBounds_ = {};

        if (modified && beforeItems != annotationDoc_.items()) {
            commandStack_.execute(std::make_unique<core::ReplaceAnnotationsCommand>(
                annotationDoc_, std::move(beforeItems), annotationDoc_.items()));
            syncCommittedAnnotationsToOverlays(
                gestureDirty.isEmpty() ? std::nullopt
                                       : std::optional<core::PhysicalRect>{gestureDirty});
            updateUndoRedoUi();
        }
        updateEraserVisuals(capturer_.currentCursorPhysicalPos());
        return;
    }

    if (isDrawingAnnotation_) {
        isDrawingAnnotation_ = false;
        auto item = std::move(activePreviewItem_);
        activePreviewItem_.reset();
        syncPreviewAnnotationToOverlays();

        if (item.has_value() && core::isAnnotationValid(*item)) {
            commandStack_.execute(
                std::make_unique<core::AddAnnotationCommand>(annotationDoc_, std::move(*item)));
            syncCommittedAnnotationsToOverlays();
            updateUndoRedoUi();
        }
        return;
    }

    // Safeguard 2: ignore stale release (including release #2 right after double-click opens
    // InlineTextEditor, or after right-click cancelDrag).
    if (!session_.isDragging()) {
        return;
    }

    const core::PhysicalPoint globalPos = capturer_.currentCursorPhysicalPos();
    session_.updateDrag(globalPos);
    session_.endDrag();
    if (session_.state() == core::CaptureState::Selecting) {
        session_.updateHoverWindow(globalPos);
        requestSubElementsForHoveredWindowIfNeeded(globalPos);
        updateMagnifierAtCursor(globalPos);
    } else {
        cancelPendingSubElementScan();
        clearMagnifierOnOverlays();
    }
    syncOverlays();
    if (historyNav_.isViewingHistory()) {
        updateHistoryBadgeToOverlays();
    }
    updateActionBarPosition();
    refreshHoverCursors(globalPos);
}

void CaptureController::onPointerDoubleClicked(core::PhysicalPoint fallbackPos,
                                               Qt::MouseButton button) {
    (void)fallbackPos;
    if (!session_.isActive() || standaloneColorPickerActive_ || eyedropperActive_ ||
        button != Qt::LeftButton ||
        session_.state() != core::CaptureState::Adjusting || !session_.hasSelection() ||
        hasActiveInlineText()) {
        return;
    }

    const core::PhysicalPoint globalPos = capturer_.currentCursorPhysicalPos();

    // Double-click committed Text -> open InlineTextEditor re-edit; double-click Box/Arrow ->
    // absorb cleanly so it never falls through to double-click-to-Copy (Safeguard 2).
    if (activeTool_ != core::AnnotationTool::Mosaic &&
        activeTool_ != core::AnnotationTool::Eraser) {
        const int handleRadius = annotationHandleRadiusPhysical(globalPos);
        const int hitMargin = annotationHitMarginPhysical(globalPos);
        const core::AnnotationHitResult annHit = core::hitTestDocument(
            annotationDoc_, globalPos, selectedAnnotationIndex_, handleRadius, hitMargin);
        if (annHit.hit()) {
            if (isEditingAnnotation_) {
                cancelActiveAnnotationEdit();
            }
            if (const core::AnnotationItem* hitItem = annotationDoc_.at(annHit.index);
                hitItem != nullptr && std::holds_alternative<core::TextAnnotation>(*hitItem)) {
                beginReEditText(annHit.index, overlayContaining(globalPos));
            }
            return;
        }
    }

    // Do not trigger Copy on double-click while an annotation tool is active.
    if (activeTool_ != core::AnnotationTool::None) {
        return;
    }

    if (session_.selection().contains(globalPos)) {
        commitCopy();
    }
}

void CaptureController::onFirstOverlayPainted() {
    if (firstPaintLogged_) {
        return;
    }
    firstPaintLogged_ = true;

    const auto now = Clock::now();
    const double firstPaintMs =
        std::chrono::duration<double, std::milli>(now - triggerTime_).count();
    recordPerfSample(lastCaptureDurationMs_, lastWindowSnapshotDurationMs_, firstPaintMs);

    // The signal is emitted inside paintEvent. Even starting the lazy worker
    // should wait until that event has returned.
    if (standaloneColorPickerActive_) {
        return;
    }
    QMetaObject::invokeMethod(this, [this, generation = subElementSessionGen_]() {
        if (generation == subElementSessionGen_) {
            refreshLiveHover();
        }
    }, Qt::QueuedConnection);
}

void CaptureController::recordPerfSample(double captureMs,
                                         double windowSnapshotMs,
                                         double firstPaintMs) const {
    const char* sourceTag = "tray";
    if (triggerSource_ == TriggerSource::Hotkey) {
        sourceTag = "hotkey";
    } else if (triggerSource_ == TriggerSource::ColorPickerTray) {
        sourceTag = "color_picker_tray";
    }

    const QString logLine =
        QStringLiteral(
            "[Perf] source=%1 monitors=%2 windows=%3 captureMs=%4 windowSnapshotMs=%5 firstPaintMs=%6")
            .arg(QString::fromLatin1(sourceTag))
            .arg(capturedMonitors_.size())
            .arg(lastWindowCandidateCount_)
            .arg(captureMs, 0, 'f', 2)
            .arg(windowSnapshotMs, 0, 'f', 2)
            .arg(firstPaintMs, 0, 'f', 2);
    qInfo().noquote() << logLine;

    if (qEnvironmentVariable("AIDIEDIEPASTE_LOG_PERF") == QStringLiteral("1")) {
        const auto perfLogPath = settings_.location().configDir / "perf.log";
        std::ofstream out(perfLogPath, std::ios::app);
        if (out.is_open()) {
            const QString ts = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
            out << ts.toStdString() << " " << logLine.toStdString() << '\n';
        }
    }
}

void CaptureController::commitCopy() {
    commitActiveInlineText();
    if (isEditingAnnotation_) {
        cancelActiveAnnotationEdit();
    }
    if (isErasing_) {
        cancelActiveErase();
    }
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    if (!session_.beginCommit()) {
        return;
    }

    const QImage cropped = composeCroppedSelection(SelectionComposeMode::FullExport);
    if (!cropped.isNull()) {
        recordOrUpdateHistoryBeforeEndSession();
    }
    // Immediately destroy overlays and release full-screen capture & annotation buffers.
    endSession();

    if (cropped.isNull()) {
        emit statusNotification(QStringLiteral("Aidiediepaste"),
                                localization_.tr(core::TextKey::NotifyCropFailed),
                                true);
        return;
    }

    // Advance shared global clipboard token so any slower in-flight Copy as File job is invalidated.
    (void)ClipboardFileHelper::advanceClipboardGeneration();
    const auto clipResult = clipboard_.copyImage(cropped);
    if (!clipResult.ok) {
        emit statusNotification(
            localization_.tr(core::TextKey::NotifyClipboardErrorTitle),
            localization_.formatClipboardError(clipResult.errorKind, clipResult.errorMessage),
            true);
    }
}

void CaptureController::commitCopyAsFile() {
    commitActiveInlineText();
    if (isEditingAnnotation_) {
        cancelActiveAnnotationEdit();
    }
    if (isErasing_) {
        cancelActiveErase();
    }
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    if (!session_.beginCommit()) {
        return;
    }

    QImage cropped = composeCroppedSelection(SelectionComposeMode::FullExport);
    if (!cropped.isNull()) {
        recordOrUpdateHistoryBeforeEndSession();
    }
    // Immediately destroy overlays and release full-screen capture & annotation buffers.
    endSession();

    if (cropped.isNull()) {
        emit statusNotification(QStringLiteral("Aidiediepaste"),
                                localization_.tr(core::TextKey::NotifyCropFailed),
                                true);
        return;
    }

    const std::uint64_t generation = ClipboardFileHelper::advanceClipboardGeneration();
    ClipboardFileHelper::stagePngForClipboardAsync(
        std::move(cropped),
        localization_.resolvedLanguage(),
        this,
        [this, generation](bool ok, const QString& pathOrError) {
            if (generation != ClipboardFileHelper::currentClipboardGeneration()) {
                return;
            }
            if (!ok) {
                emit statusNotification(
                    localization_.tr(core::TextKey::NotifyCopyAsFileFailedTitle),
                    pathOrError,
                    true);
                return;
            }
            const auto clipResult = clipboard_.copyFilePath(pathOrError.toStdString());
            if (!clipResult.ok) {
                emit statusNotification(
                    localization_.tr(core::TextKey::NotifyClipboardErrorTitle),
                    localization_.formatClipboardError(clipResult.errorKind,
                                                       clipResult.errorMessage),
                    true);
            }
        });
}

void CaptureController::commitSave() {
    commitActiveInlineText();
    if (isEditingAnnotation_) {
        cancelActiveAnnotationEdit();
    }
    if (isErasing_) {
        cancelActiveErase();
    }
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    if (!session_.beginCommit()) {
        return;
    }

    QImage cropped = composeCroppedSelection(SelectionComposeMode::FullExport);
    if (!cropped.isNull()) {
        recordOrUpdateHistoryBeforeEndSession();
    }
    // Immediately destroy overlays and release full-screen buffers before opening native dialog.
    endSession();

    if (cropped.isNull()) {
        emit statusNotification(QStringLiteral("Aidiediepaste"),
                                localization_.tr(core::TextKey::NotifyCropFailed),
                                true);
        return;
    }

    ImageSaveHelper::promptAndSaveAsync(
        std::move(cropped),
        settings_,
        localization_,
        this,
        [this](const QString& title, const QString& msg) {
            emit statusNotification(title, msg, true);
        });
}

void CaptureController::commitPin() {
    commitActiveInlineText();
    if (isEditingAnnotation_) {
        cancelActiveAnnotationEdit();
    }
    if (isErasing_) {
        cancelActiveErase();
    }
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    if (!session_.beginCommit()) {
        return;
    }

    const core::PhysicalRect sel = session_.selection();
    const core::MonitorDescriptor* targetMon = session_.monitorForRect(sel);
    QScreen* targetScreen = QGuiApplication::primaryScreen();
    QRect selLogicalDesktop;
    if (targetMon != nullptr) {
        QScreen* resolvedScreen = nullptr;
        selLogicalDesktop =
            physicalRectToDesktopLogical(*targetMon, sel, nullptr, &resolvedScreen);
        if (resolvedScreen != nullptr) {
            targetScreen = resolvedScreen;
        }
    }

    QImage cropped = composeCroppedSelection(SelectionComposeMode::FullExport);
    if (!cropped.isNull()) {
        recordOrUpdateHistoryBeforeEndSession();
    }
    // Immediately destroy overlays and release full-screen capture & annotation buffers.
    endSession();

    if (cropped.isNull()) {
        emit statusNotification(QStringLiteral("Aidiediepaste"),
                                localization_.tr(core::TextKey::NotifyCropPinFailed),
                                true);
        return;
    }

    emit pinImageReady(cropped, selLogicalDesktop, targetScreen);
}

void CaptureController::commitOcr() {
    if (!session_.isActive() || !session_.hasSelection()) {
        return;
    }
    commitActiveInlineText();
    if (isEditingAnnotation_) {
        cancelActiveAnnotationEdit();
    }
    if (isErasing_) {
        cancelActiveErase();
    }
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    clearAllWheelIndicators();
    if (styleBar_) {
        if (styleBar_->isNumericInputOpen()) {
            styleBar_->commitNumericInput();
        }
        if (styleBar_->isHexInputOpen()) {
            styleBar_->commitHexInput(false);
        }
        styleBar_->closeActivePopup();
    }

    // Keep capture session 100% open; render ONLY redacting annotations (Mosaic and Brush) over
    // the base screenshot while excluding Box/Arrow/Text callouts so redacted text is never read
    // by OCR or sent to translation, and non-redacting callouts still never hurt OCR accuracy.
    QImage cropped = composeCroppedSelection(SelectionComposeMode::OcrRedacted);
    if (cropped.isNull()) {
        emit statusNotification(QStringLiteral("Aidiediepaste"),
                                localization_.tr(core::TextKey::NotifyCropFailed),
                                true);
        return;
    }

    if (!ocrPanel_) {
        ocrPanel_ = new CaptureOcrPanel(localization_, tooltip_.data());
        connect(ocrPanel_,
                &CaptureOcrPanel::rerecognizeRequested,
                this,
                &CaptureController::commitOcr);
        connect(ocrPanel_,
                &CaptureOcrPanel::closeRequested,
                this,
                [this]() { closeOcrPanel(true); });
        connect(ocrPanel_,
                &CaptureOcrPanel::targetLanguageChanged,
                this,
                [this](core::TranslationTargetLanguage language) {
                    settings_.setTranslationTargetLanguage(language);
                    if (overlayTranslationEnabled_) {
                        handleCaptureOverlayToggled(true, language);
                    }
                });
        connect(ocrPanel_,
                &CaptureOcrPanel::translateRequested,
                this,
                &CaptureController::startCaptureTranslation);
        connect(ocrPanel_,
                &CaptureOcrPanel::overlayToggled,
                this,
                &CaptureController::handleCaptureOverlayToggled);
        connect(ocrPanel_,
                &CaptureOcrPanel::panelSizeChanged,
                this,
                &CaptureController::repositionOcrPanel);
    }

    cancelCaptureTranslation();
    clearOverlayTranslation(true);
    lastCompletedOcrGen_ = 0;
    lastOcrSelectionPhys_ = session_.selection();
    lastOcrTextLines_.clear();
    ocrPanel_->setTargetLanguage(settings_.translationTargetLanguage());
    ocrPanel_->setRecognizing(ocrService_.isRapidOcrAvailable());
    repositionOcrPanel();
    ocrPanel_->show();
    ocrPanel_->raise();
    ocrPanel_->activateWindow();

    const std::uint64_t gen = ocrService_.nextRequestGeneration();
    ocrRequestGeneration_ = gen;
    captureOcrInFlight_ = true;

    platform::OcrRequest req;
    req.requestGeneration = gen;
    req.image = std::move(cropped);
    req.languageTag = settings_.ocrLanguageTag();

    QPointer<CaptureController> self(this);
    ocrService_.recognizeAsync(
        std::move(req),
        [self](std::uint64_t finishedGen, platform::OcrResultData result) {
            if (QCoreApplication::instance() == nullptr) {
                return;
            }
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self, finishedGen, res = std::move(result)]() mutable {
                    if (self) {
                        self->handleOcrRecognitionFinished(finishedGen, std::move(res));
                    }
                },
                Qt::QueuedConnection);
        });
}

void CaptureController::repositionOcrPanel() {
    if (!ocrPanel_ || !session_.isActive() || !session_.hasSelection()) {
        return;
    }

    const core::PhysicalRect sel = session_.selection();
    const core::MonitorDescriptor* targetMon = session_.monitorForRect(sel);
    if (targetMon == nullptr) {
        return;
    }

    const core::PhysicalRect overlap = sel.intersected(targetMon->physicalBounds);
    const core::PhysicalRect anchorPhys = overlap.isEmpty() ? sel : overlap;

    QRect monitorLogical;
    QScreen* targetScreen = nullptr;
    const QRect selLogicalDesktop =
        physicalRectToDesktopLogical(*targetMon, anchorPhys, &monitorLogical, &targetScreen);

    QRect avoidRect;
    if (actionBar_ && actionBar_->isVisible()) {
        avoidRect = actionBar_->geometry();
    }
    if (styleBar_ && styleBar_->isVisible()) {
        avoidRect = avoidRect.isNull() ? styleBar_->geometry() : avoidRect.united(styleBar_->geometry());
    }

    ocrPanel_->positionOutsideSelection(selLogicalDesktop, avoidRect, monitorLogical, targetScreen);
    ocrPanel_->raise();
}

void CaptureController::closeOcrPanel(bool restoreOverlayFocus) {
    cancelCaptureTranslation();
    clearOverlayTranslation(true);
    lastCompletedOcrGen_ = 0;
    lastOcrSelectionPhys_ = {};
    lastOcrTextLines_.clear();
    ocrRequestGeneration_ = ocrService_.nextRequestGeneration();
    if (captureOcrInFlight_) {
        captureOcrInFlight_ = false;
        ocrService_.cancelPending(ocrRequestGeneration_);
    }
    if (ocrPanel_) {
        ocrPanel_->clearTranslation(true);
        ocrPanel_->hide();
    }
    ocrService_.releaseIdleResources();
    if (restoreOverlayFocus && session_.isActive()) {
        restoreFocusToActiveOverlay();
    }
}

void CaptureController::restoreFocusToActiveOverlay() {
    CaptureOverlayWidget* target = nullptr;
    if (session_.hasSelection()) {
        if (const core::MonitorDescriptor* mon = session_.monitorForRect(session_.selection())) {
            for (auto& ov : overlays_) {
                if (ov && ov->monitor().id == mon->id) {
                    target = ov.data();
                    break;
                }
            }
        }
    }
    if (target == nullptr) {
        for (auto& ov : overlays_) {
            if (ov) {
                target = ov.data();
                break;
            }
        }
    }
    if (target != nullptr) {
        target->activateWindow();
        target->setFocus(Qt::ActiveWindowFocusReason);
    }
    if (actionBar_ && actionBar_->isVisible()) {
        actionBar_->raise();
    }
    if (styleBar_ && styleBar_->isVisible()) {
        styleBar_->raise();
    }
    if (ocrPanel_ && ocrPanel_->isVisible()) {
        ocrPanel_->raise();
    }
}

void CaptureController::handleOcrRecognitionFinished(std::uint64_t generation,
                                                     platform::OcrResultData result) {
    if (generation == ocrRequestGeneration_) {
        captureOcrInFlight_ = false;
    }
    if (!session_.isActive() || generation != ocrRequestGeneration_ ||
        !ocrPanel_ || !ocrPanel_->isVisible()) {
        return;
    }

    if (!result.ok && result.errorKind != platform::OcrErrorKind::Cancelled &&
        !result.detail.empty()) {
        qWarning().noquote() << "[CaptureOCR] kind=" << static_cast<int>(result.errorKind)
                             << "detail="
                             << QString::fromUtf8(result.detail.data(),
                                                  static_cast<qsizetype>(result.detail.size()));
    }

    if (result.ok) {
        lastCompletedOcrGen_ = generation;
        lastOcrTextLines_ = result.textLines;
    } else {
        lastCompletedOcrGen_ = 0;
        lastOcrTextLines_.clear();
    }

    ocrPanel_->setRecognitionResult(result);
    if (result.ok && !result.recognizedText.empty()) {
        ocrPanel_->focusEditor();
    }
}

void CaptureController::startCaptureTranslation(const QString& sourceText,
                                                core::TranslationTargetLanguage targetLang) {
    if (!session_.isActive() || !ocrPanel_ || !ocrPanel_->isVisible()) {
        return;
    }

    cancelCaptureTranslation();
    if (!overlayTranslationEnabled_) {
        ocrPanel_->setOverlayActive(false);
    }

    const std::string sourceUtf8 = sourceText.trimmed().toStdString();
    if (sourceUtf8.empty()) {
        platform::TranslationResult emptyRes;
        emptyRes.errorKind = platform::TranslationErrorKind::EmptyText;
        ocrPanel_->setTranslationResult(emptyRes);
        return;
    }

    const std::uint64_t gen = translationService_.nextRequestGeneration();
    bool configured = false;
    platform::TranslationRequest req = buildTranslationRequestFromSettings(
        settings_.translationSettings(),
        secretProtector_,
        sourceUtf8,
        targetLang,
        gen,
        configured);

    ocrPanel_->setTranslating();

    if (!configured) {
        platform::TranslationResult unconf;
        unconf.errorKind = platform::TranslationErrorKind::NotConfigured;
        ocrPanel_->setTranslationResult(unconf);
        return;
    }

    translationRequestGeneration_ = gen;
    captureTranslationInFlight_ = true;

    QPointer<CaptureController> self(this);
    translationService_.translateAsync(
        std::move(req),
        [self](std::uint64_t finishedGen, platform::TranslationResult result) {
            if (QCoreApplication::instance() == nullptr) {
                return;
            }
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self, finishedGen, res = std::move(result)]() mutable {
                    if (self) {
                        self->handleCaptureTranslationFinished(finishedGen, std::move(res));
                    }
                },
                Qt::QueuedConnection);
        });
}

void CaptureController::handleCaptureTranslationFinished(std::uint64_t generation,
                                                         platform::TranslationResult result) {
    if (generation == translationRequestGeneration_) {
        captureTranslationInFlight_ = false;
    }
    if (!session_.isActive() || generation != translationRequestGeneration_ ||
        !ocrPanel_ || !ocrPanel_->isVisible()) {
        return;
    }

    ocrPanel_->setTranslationResult(result);
}

void CaptureController::handleCaptureOverlayToggled(bool enabled,
                                                    core::TranslationTargetLanguage targetLang) {
    if (!session_.isActive() || !ocrPanel_ || !ocrPanel_->isVisible()) {
        return;
    }

    if (!enabled) {
        if (!overlayPendingBlocks_.empty()) {
            cancelCaptureTranslation();
        }
        overlayTranslationEnabled_ = false;
        for (auto& overlay : overlays_) {
            if (overlay) {
                overlay->setOverlayTranslationEnabled(false);
            }
        }
        ocrPanel_->setOverlayActive(false);
        return;
    }

    const core::PhysicalRect sel = session_.selection();
    if (sel.isEmpty() || lastCompletedOcrGen_ == 0 || lastOcrTextLines_.empty() ||
        lastOcrSelectionPhys_ != sel) {
        overlayTranslationEnabled_ = false;
        ocrPanel_->setOverlayNoRegions();
        return;
    }

    // Instant A/B toggle cache hit when (ocrGen, targetLang) matches.
    if (overlayCacheOcrGen_ == lastCompletedOcrGen_ &&
        overlayCacheTargetLang_ == targetLang &&
        !overlayTranslationPatches_.empty()) {
        cancelCaptureTranslation();
        overlayTranslationEnabled_ = true;
        pushOverlayPatchesToOverlays();
        ocrPanel_->setOverlayResult(overlayCacheCombinedText_,
                                    overlayCacheResolvedTarget_,
                                    overlayTranslationPatches_.size());
        return;
    }

    cancelCaptureTranslation();

    std::vector<core::OverlayParagraphBlock> blocks =
        core::groupOcrLinesForOverlay(lastOcrTextLines_, sel.width, sel.height);
    if (blocks.empty()) {
        overlayTranslationEnabled_ = false;
        ocrPanel_->setOverlayNoRegions();
        return;
    }

    std::vector<std::string> sourceBlocks;
    sourceBlocks.reserve(blocks.size());
    for (const auto& block : blocks) {
        sourceBlocks.push_back(block.sourceText);
    }

    const std::uint64_t gen = translationService_.nextRequestGeneration();
    bool configured = false;
    platform::BatchTranslationRequest req = buildBatchTranslationRequestFromSettings(
        settings_.translationSettings(),
        secretProtector_,
        std::move(sourceBlocks),
        targetLang,
        gen,
        configured);

    if (!configured) {
        overlayTranslationEnabled_ = false;
        platform::TranslationResult unconf;
        unconf.errorKind = platform::TranslationErrorKind::NotConfigured;
        ocrPanel_->setOverlayError(unconf);
        return;
    }

    overlayPendingBlocks_ = std::move(blocks);
    overlayPendingTargetLang_ = targetLang;
    translationRequestGeneration_ = gen;
    captureTranslationInFlight_ = true;
    ocrPanel_->setOverlayTranslating();

    QPointer<CaptureController> self(this);
    translationService_.translateBatchAsync(
        std::move(req),
        [self](std::uint64_t finishedGen, platform::BatchTranslationResult result) {
            if (QCoreApplication::instance() == nullptr) {
                return;
            }
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self, finishedGen, res = std::move(result)]() mutable {
                    if (self) {
                        self->handleCaptureBatchTranslationFinished(finishedGen, std::move(res));
                    }
                },
                Qt::QueuedConnection);
        });
}

void CaptureController::handleCaptureBatchTranslationFinished(
    std::uint64_t generation,
    platform::BatchTranslationResult result) {
    if (generation == translationRequestGeneration_) {
        captureTranslationInFlight_ = false;
    }
    if (!session_.isActive() || generation != translationRequestGeneration_ ||
        !ocrPanel_ || !ocrPanel_->isVisible()) {
        return;
    }

    auto pendingBlocks = std::move(overlayPendingBlocks_);
    overlayPendingBlocks_.clear();

    if (!result.ok) {
        overlayTranslationEnabled_ = false;
        for (auto& overlay : overlays_) {
            if (overlay) {
                overlay->setOverlayTranslationEnabled(false);
            }
        }
        if (result.errorKind == platform::TranslationErrorKind::Cancelled) {
            ocrPanel_->setOverlayActive(false);
        } else {
            ocrPanel_->setOverlayError(adaptBatchErrorToTranslationResult(result));
        }
        return;
    }

    if (result.translatedBlocks.size() != pendingBlocks.size() ||
        lastOcrSelectionPhys_ != session_.selection()) {
        overlayTranslationEnabled_ = false;
        platform::TranslationResult err;
        err.errorKind = platform::TranslationErrorKind::ParseError;
        ocrPanel_->setOverlayError(err);
        return;
    }

    const QImage baseCrop = composeCroppedSelection(SelectionComposeMode::CleanBase);
    std::vector<OverlayTranslatedPatch> patches =
        buildOverlayTranslatedPatches(baseCrop, pendingBlocks, result.translatedBlocks);
    if (patches.empty()) {
        overlayTranslationEnabled_ = false;
        ocrPanel_->setOverlayNoRegions();
        return;
    }

    overlayTranslationPatches_ = std::move(patches);
    overlayTranslationEnabled_ = true;
    overlayCacheOcrGen_ = lastCompletedOcrGen_;
    overlayCacheTargetLang_ = overlayPendingTargetLang_;
    overlayCacheResolvedTarget_ = result.resolvedTargetLanguage;
    overlayCacheCombinedText_ = joinOverlayTranslatedBlocks(result.translatedBlocks);

    pushOverlayPatchesToOverlays();
    ocrPanel_->setOverlayResult(overlayCacheCombinedText_,
                                overlayCacheResolvedTarget_,
                                overlayTranslationPatches_.size());
}

void CaptureController::pushOverlayPatchesToOverlays() {
    const core::PhysicalRect sel = session_.selection();
    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->setOverlayTranslationPatches(
                sel, overlayTranslationPatches_, overlayTranslationEnabled_);
        }
    }
}

void CaptureController::clearOverlayTranslation(bool clearCache) {
    overlayTranslationEnabled_ = false;
    overlayPendingBlocks_.clear();
    if (clearCache) {
        overlayTranslationPatches_.clear();
        overlayCacheOcrGen_ = 0;
        overlayCacheCombinedText_.clear();
    }
    for (auto& overlay : overlays_) {
        if (overlay) {
            if (clearCache) {
                overlay->clearOverlayTranslation();
            } else {
                overlay->setOverlayTranslationEnabled(false);
            }
        }
    }
}

void CaptureController::cancelCaptureTranslation() {
    if (captureTranslationInFlight_ && translationRequestGeneration_ != 0) {
        translationService_.cancelPending(translationRequestGeneration_);
    }
    captureTranslationInFlight_ = false;
    translationRequestGeneration_ = 0;
    overlayPendingBlocks_.clear();
}

void CaptureController::commitScrollCapture() {
    if (!session_.isActive() || !session_.hasSelection()) {
        return;
    }

    commitActiveInlineText();
    if (isEditingAnnotation_) {
        cancelActiveAnnotationEdit();
    }
    if (isErasing_) {
        cancelActiveErase();
    }
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }

    const core::PhysicalRect sel = session_.selection();
    const core::MonitorDescriptor* targetMon = session_.monitorForRect(sel);
    if (targetMon == nullptr) {
        return;
    }

    // Clamp to a single active monitor so scrolling capture keeps uniform DPI and clean borders.
    const core::PhysicalRect clamped = sel.intersected(targetMon->physicalBounds);
    constexpr int kMinScrollRegionPx = 64;
    if (clamped.width < kMinScrollRegionPx || clamped.height < kMinScrollRegionPx) {
        emit statusNotification(
            localization_.tr(core::TextKey::ScrollHudTitle),
            localization_.tr(core::TextKey::ScrollErrRegionTooSmall),
            true);
        return;
    }

    const core::MonitorDescriptor monitorCopy = *targetMon;
    // Immediately destroy all capture overlays/toolbars and release full-screen buffers before
    // capturing Frame 0 of the live underlying desktop window.
    endSession();

    emit scrollCaptureRequested(clamped, monitorCopy);
}

} // namespace aidiediepaste::ui
