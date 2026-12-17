#include "ui/CaptureController.h"

#include "core/config/AppSettings.h"
#include "platform/IClipboardService.h"
#include "platform/IWindowDetector.h"
#include "ui/ActionTooltip.h"
#include "ui/AnnotationRenderer.h"
#include "ui/AnnotationStyleBar.h"
#include "ui/CaptureActionBar.h"
#include "ui/CaptureOverlayWidget.h"
#include "ui/ImageSaveHelper.h"
#include "ui/MosaicCache.h"

#include <QApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QScreen>
#include <QSignalBlocker>
#include <QThreadPool>
#include <QTimer>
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

QScreen* findScreenForDescriptor(const core::MonitorDescriptor& desc) {
    const QString id = QString::fromStdString(desc.id);
    for (QScreen* screen : QGuiApplication::screens()) {
        if (screen != nullptr && screen->name().compare(id, Qt::CaseInsensitive) == 0) {
            return screen;
        }
    }
    return desc.isPrimary ? QGuiApplication::primaryScreen() : nullptr;
}

} // namespace

CaptureController::CaptureController(core::AppSettings& settings,
                                     platform::IScreenCapturer& capturer,
                                     platform::IWindowDetector& windowDetector,
                                     platform::IClipboardService& clipboard,
                                     QObject* parent)
    : QObject(parent),
      settings_(settings),
      capturer_(capturer),
      windowDetector_(windowDetector),
      clipboard_(clipboard) {
    loadAnnotationPreferences();
}

CaptureController::~CaptureController() {
    endSession();
}

void CaptureController::loadAnnotationPreferences() {
    const QColor savedColor(settings_.annotationColor());
    if (savedColor.isValid()) {
        annotationColor_ = savedColor;
    }
    strokeWidthLogical_ = settings_.annotationStrokeWidth();
    fontSizeLogical_ = settings_.annotationFontSize();
    mosaicBlockSizePx_ = settings_.annotationMosaicBlockSize();
    mosaicBrushWidthLogical_ = settings_.annotationMosaicBrushWidth();
    mosaicShape_ = (settings_.annotationMosaicShape() == QStringLiteral("rect"))
                       ? core::MosaicShape::Rect
                       : core::MosaicShape::Brush;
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

void CaptureController::beginCaptureNow(Clock::time_point triggerTime, TriggerSource source) {
    if (!session_.beginCapture()) {
        return;
    }

    loadAnnotationPreferences();
    annotationDoc_.clear();
    commandStack_.clear();
    activeTool_ = core::AnnotationTool::None;
    isDrawingAnnotation_ = false;
    activePreviewItem_.reset();
    selectedAnnotationIndex_.reset();
    hiddenAnnotationIndex_.reset();
    reEditingTextIndex_.reset();
    reEditingTextOriginal_.reset();
    isEditingAnnotation_ = false;
    editingAnnotationHandle_ = core::AnnotationHandle::None;
    editingOriginalItem_.reset();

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
            QStringLiteral("Aidiediepaste — Capture Failed"),
            QString::fromStdString(result.errorMessage.empty()
                                       ? "Unable to capture display monitors."
                                       : result.errorMessage),
            true);
        return;
    }

    capturedMonitors_ = std::move(result.monitors);

    std::vector<core::MonitorDescriptor> descriptors;
    descriptors.reserve(capturedMonitors_.size());
    for (const auto& mon : capturedMonitors_) {
        descriptors.push_back(mon.descriptor);
    }

    // Single top-level window snapshot at capture entry BEFORE overlays are created/shown.
    const auto snapStart = Clock::now();
    std::vector<core::PhysicalRect> windowCandidates =
        windowDetector_.snapshotVisibleWindows(descriptors);
    const auto snapDone = Clock::now();
    lastWindowSnapshotDurationMs_ =
        std::chrono::duration<double, std::milli>(snapDone - snapStart).count();
    lastWindowCandidateCount_ = windowCandidates.size();

    if (!session_.onMonitorsCaptured(std::move(descriptors))) {
        endSession();
        return;
    }

    session_.setWindowCandidates(std::move(windowCandidates));

    if (qApp != nullptr && !appFilterInstalled_) {
        qApp->installEventFilter(this);
        appFilterInstalled_ = true;
    }

    const core::PhysicalPoint cursorPos = capturer_.currentCursorPhysicalPos();
    // Zero-wiggle initial hover: highlight window under cursor before first overlay paint.
    session_.updateHoverWindow(cursorPos);
    const core::MonitorDescriptor* cursorMonitor = session_.monitorAt(cursorPos);

    CaptureOverlayWidget* focusTarget = nullptr;
    overlays_.reserve(capturedMonitors_.size());

    for (const auto& captured : capturedMonitors_) {
        QScreen* targetScreen = findScreenForDescriptor(captured.descriptor);
        auto* overlay = new CaptureOverlayWidget(captured.descriptor, captured.image, targetScreen);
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

        overlays_.push_back(overlay);
        if ((cursorMonitor != nullptr && captured.descriptor.id == cursorMonitor->id) ||
            (focusTarget == nullptr && captured.descriptor.isPrimary)) {
            focusTarget = overlay;
        }
    }

    if (focusTarget == nullptr && !overlays_.empty()) {
        focusTarget = overlays_.front();
    }

    tooltip_ = new ActionTooltip();
    tooltip_->hide();

    actionBar_ = new CaptureActionBar(tooltip_.data());
    connect(actionBar_,
            &CaptureActionBar::activeToolChanged,
            this,
            &CaptureController::setActiveTool);
    connect(actionBar_, &CaptureActionBar::undoRequested, this, &CaptureController::performUndo);
    connect(actionBar_, &CaptureActionBar::redoRequested, this, &CaptureController::performRedo);
    connect(actionBar_, &CaptureActionBar::pinRequested, this, &CaptureController::commitPin);
    connect(actionBar_, &CaptureActionBar::copyRequested, this, &CaptureController::commitCopy);
    connect(actionBar_, &CaptureActionBar::saveRequested, this, &CaptureController::commitSave);
    connect(actionBar_, &CaptureActionBar::cancelRequested, this, &CaptureController::endSession);
    actionBar_->hide();

    styleBar_ = new AnnotationStyleBar(tooltip_.data());
    styleBar_->setSelectedColor(annotationColor_);
    styleBar_->setSelectedStrokeWidth(strokeWidthLogical_);
    styleBar_->setSelectedFontSize(fontSizeLogical_);
    styleBar_->setSelectedMosaicShape(mosaicShape_);
    styleBar_->setSelectedMosaicBlockSize(mosaicBlockSizePx_);
    styleBar_->setSelectedMosaicBrushWidth(mosaicBrushWidthLogical_);

    connect(styleBar_, &AnnotationStyleBar::colorSelected, this, [this](const QColor& c) {
        annotationColor_ = c;
        settings_.setAnnotationColor(c.name());
        // Safeguard 1: prioritize active InlineTextEditor (including double-click re-edit)
        // before mutating any selected committed item.
        if (hasActiveInlineText()) {
            for (auto& overlay : overlays_) {
                if (overlay && overlay->hasInlineTextEditor()) {
                    overlay->updateInlineTextStyle(annotationColor_, fontSizeLogical_);
                }
            }
            return;
        }
        if (selectedAnnotationIndex_.has_value()) {
            applyStyleToSelectedAnnotation(c, std::nullopt, std::nullopt);
        }
    });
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
    connect(styleBar_, &AnnotationStyleBar::fontSizeSelected, this, [this](int sizePx) {
        fontSizeLogical_ = sizePx;
        settings_.setAnnotationFontSize(sizePx);
        // Safeguard 1: prioritize active InlineTextEditor before mutating committed item.
        if (hasActiveInlineText()) {
            for (auto& overlay : overlays_) {
                if (overlay && overlay->hasInlineTextEditor()) {
                    overlay->updateInlineTextStyle(annotationColor_, fontSizeLogical_);
                }
            }
            return;
        }
        if (selectedAnnotationIndex_.has_value()) {
            applyStyleToSelectedAnnotation(std::nullopt, std::nullopt, sizePx);
        }
    });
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
    styleBar_->hide();

    // Apply initial hovered-window visual before showing so frame 1 highlights immediately.
    syncSelectionAndHoverToOverlays();

    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->show();
        }
    }

    if (focusTarget != nullptr) {
        focusTarget->raise();
        focusTarget->activateWindow();
        focusTarget->setFocus(Qt::ActiveWindowFocusReason);
    }
}

void CaptureController::endSession() {
    if (appFilterInstalled_ && qApp != nullptr) {
        qApp->removeEventFilter(this);
        appFilterInstalled_ = false;
    }

    isDrawingAnnotation_ = false;
    activePreviewItem_.reset();
    selectedAnnotationIndex_.reset();
    hiddenAnnotationIndex_.reset();
    reEditingTextIndex_.reset();
    reEditingTextOriginal_.reset();
    isEditingAnnotation_ = false;
    editingAnnotationHandle_ = core::AnnotationHandle::None;
    editingOriginalItem_.reset();
    activeTool_ = core::AnnotationTool::None;

    if (tooltip_) {
        tooltip_->dismissImmediately();
        tooltip_->deleteLater();
        tooltip_.clear();
    }

    if (styleBar_) {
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
    capturedMonitors_.clear();
    capturedMonitors_.shrink_to_fit();
    annotationDoc_.clear();
    commandStack_.clear();

    session_.finishSession();
}

void CaptureController::waitForPendingSaves() {
    QThreadPool::globalInstance()->waitForDone();
}

bool CaptureController::hasActiveInlineText() const noexcept {
    for (const auto& overlay : overlays_) {
        if (overlay && overlay->hasInlineTextEditor()) {
            return true;
        }
    }
    return false;
}

bool CaptureController::isEventFromInlineText(const QObject* watched) const noexcept {
    for (const auto& overlay : overlays_) {
        if (overlay && overlay->isInlineTextWidget(watched)) {
            return true;
        }
    }
    return false;
}

bool CaptureController::eventFilter(QObject* watched, QEvent* event) {
    if (!session_.isActive() || event == nullptr || event->type() != QEvent::KeyPress) {
        return false;
    }

    // Safeguard 5: dismiss hover tooltip on key input without ever swallowing key or IME events.
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }

    // IME-safe isolation: while InlineTextEditor has focus, let InlineTextEditor::keyPressEvent
    // handle Esc / Ctrl+Enter and standard text keys directly so CJK IME composition works.
    if (hasActiveInlineText() && isEventFromInlineText(watched)) {
        return false;
    }

    const auto* keyEvent = static_cast<const QKeyEvent*>(event);
    const Qt::KeyboardModifiers mods = keyEvent->modifiers();
    const int key = keyEvent->key();

    if (key == Qt::Key_Escape) {
        if (hasActiveInlineText()) {
            cancelActiveInlineText();
            return true;
        }
        if (isEditingAnnotation_) {
            cancelActiveAnnotationEdit();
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

    if (session_.state() == core::CaptureState::Adjusting && session_.hasSelection()) {
        // Safeguard 4: Delete/Backspace removes selected annotation only when InlineTextEditor is closed.
        if ((key == Qt::Key_Delete || key == Qt::Key_Backspace) && !hasActiveInlineText() &&
            selectedAnnotationIndex_.has_value()) {
            deleteSelectedAnnotation();
            return true;
        }

        const bool ctrl = (mods & Qt::ControlModifier) != 0;
        const bool shift = (mods & Qt::ShiftModifier) != 0;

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
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            commitCopy();
            return true;
        }
        if (ctrl && key == Qt::Key_C) {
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
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    selectedAnnotationIndex_.reset();

    activeTool_ = tool;
    if (actionBar_) {
        actionBar_->setActiveTool(activeTool_);
    }

    syncOverlays();
    updateActionBarPosition();
    refreshHoverCursors(capturer_.currentCursorPhysicalPos());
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

    syncCommittedAnnotationsToOverlays();
    syncSelectionChromeToOverlays();
    updateActionBarPosition();

    const QString initialText = QString::fromUtf8(
        textItem->utf8Text.data(), static_cast<qsizetype>(textItem->utf8Text.size()));
    targetOverlay->beginInlineText(
        textItem->anchor, annotationColor_, fontSizeLogical_, initialText);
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

void CaptureController::applyStyleToSelectedAnnotation(const std::optional<QColor>& newColor,
                                                       std::optional<int> newStrokeLogical,
                                                       std::optional<int> newFontLogical) {
    if (!selectedAnnotationIndex_.has_value()) {
        return;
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
    } else if (auto* text = std::get_if<core::TextAnnotation>(&afterItem)) {
        if (newColor.has_value()) {
            text->color = toRgba(*newColor);
        }
        if (newFontLogical.has_value()) {
            const CaptureOverlayWidget* host = overlayContaining(text->anchor);
            const double scaleY = (host != nullptr && host->height() > 0)
                ? static_cast<double>(host->monitor().physicalBounds.height) /
                      static_cast<double>(host->height())
                : activeDprAt(text->anchor);
            text->fontPixelSize =
                std::max(8, static_cast<int>(std::lround(*newFontLogical * scaleY)));
            text->measuredSize = AnnotationRenderer::measureTextPhysicalSize(*text);
        }
    } else {
        return;
    }

    if (beforeItem == afterItem || !core::isAnnotationValid(afterItem)) {
        return;
    }

    commandStack_.execute(
        std::make_unique<core::UpdateAnnotationCommand>(annotationDoc_, idx, beforeItem, afterItem));
    syncCommittedAnnotationsToOverlays();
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
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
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
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    if (commandStack_.redo()) {
        validateSelectionAfterHistoryChange();
        syncCommittedAnnotationsToOverlays();
        syncSelectionChromeToOverlays();
        updateUndoRedoUi();
        updateActionBarPosition();
        refreshHoverCursors(capturer_.currentCursorPhysicalPos());
    }
}

void CaptureController::updateUndoRedoUi() {
    if (actionBar_) {
        actionBar_->setUndoRedoState(commandStack_.canUndo(), commandStack_.canRedo());
    }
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

void CaptureController::syncCommittedAnnotationsToOverlays() {
    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->syncCommittedAnnotations(annotationDoc_, hiddenAnnotationIndex_);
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
                return;
            }
            if (const auto* text = std::get_if<core::TextAnnotation>(item)) {
                const CaptureOverlayWidget* host = overlayContaining(text->anchor);
                const int logicalFont = (host != nullptr)
                    ? host->physicalFontSizeToLogical(text->fontPixelSize)
                    : std::max(10, static_cast<int>(std::lround(
                                       text->fontPixelSize / activeDprAt(text->anchor))));
                styleBar_->setSelectedColor(
                    QColor(text->color.r, text->color.g, text->color.b, text->color.a));
                styleBar_->setSelectedFontSize(logicalFont);
                return;
            }
        }
    }

    styleBar_->setSelectedColor(annotationColor_);
    styleBar_->setSelectedStrokeWidth(strokeWidthLogical_);
    styleBar_->setSelectedFontSize(fontSizeLogical_);
    styleBar_->setSelectedMosaicShape(mosaicShape_);
    styleBar_->setSelectedMosaicBlockSize(mosaicBlockSizePx_);
    styleBar_->setSelectedMosaicBrushWidth(mosaicBrushWidthLogical_);
}

void CaptureController::refreshHoverCursors(core::PhysicalPoint globalPos) {
    if (session_.state() != core::CaptureState::Adjusting || session_.isDragging() ||
        isDrawingAnnotation_ || isEditingAnnotation_ || hasActiveInlineText()) {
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

void CaptureController::updateActionBarPosition() {
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }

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

    const int lx1 = targetMon->logicalBounds.x +
                    static_cast<int>(std::floor(
                        targetMon->globalPhysicalToLocalLogicalX(anchorPhys.left())));
    const int ly1 = targetMon->logicalBounds.y +
                    static_cast<int>(std::floor(
                        targetMon->globalPhysicalToLocalLogicalY(anchorPhys.top())));
    const int lx2 = targetMon->logicalBounds.x +
                    static_cast<int>(std::ceil(
                        targetMon->globalPhysicalToLocalLogicalX(anchorPhys.right())));
    const int ly2 = targetMon->logicalBounds.y +
                    static_cast<int>(std::ceil(
                        targetMon->globalPhysicalToLocalLogicalY(anchorPhys.bottom())));

    const QRect selLogicalDesktop(lx1, ly1, std::max(1, lx2 - lx1), std::max(1, ly2 - ly1));
    const QRect monitorLogical(targetMon->logicalBounds.x,
                               targetMon->logicalBounds.y,
                               targetMon->logicalBounds.width,
                               targetMon->logicalBounds.height);
    QScreen* targetScreen = findScreenForDescriptor(*targetMon);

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
}

QImage CaptureController::composeCroppedSelection() const {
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

    if (annotationDoc_.empty()) {
        return baseImage;
    }

    // Keep baseImage untouched so MosaicCache always samples original pixels (100% WYSIWYG).
    QImage composited = baseImage.copy();
    MosaicCache exportMosaicCache;
    {
        QPainter painter(&composited);
        painter.setClipRect(composited.rect());
        AnnotationRenderer::renderDocument(
            painter, annotationDoc_, sel.topLeft(), exportMosaicCache, baseImage);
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

        if (session_.isDragging()) {
            // Safeguard 2: right-click mid-drag cancels drag cleanly back to Selecting/Adjusting
            // without ending the whole session or allowing stale release completion.
            session_.cancelDrag();
            if (session_.state() == core::CaptureState::Selecting) {
                session_.updateHoverWindow(capturer_.currentCursorPhysicalPos());
                syncSelectionAndHoverToOverlays();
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
            updateUndoRedoUi();
            session_.clearSelection();
            if (actionBar_) {
                actionBar_->hide();
            }
            if (styleBar_) {
                styleBar_->hide();
            }
            session_.updateHoverWindow(capturer_.currentCursorPhysicalPos());
            syncOverlays();
            for (auto& overlay : overlays_) {
                if (overlay) {
                    overlay->setHoverHandle(core::ResizeHandle::None);
                }
            }
        } else {
            endSession();
        }
        return;
    }

    if (button != Qt::LeftButton) {
        return;
    }

    // Clicking outside an active InlineTextEditor commits its text cleanly without
    // immediately spawning another stroke/editor on the same click.
    if (hasActiveInlineText()) {
        commitActiveInlineText();
        return;
    }

    const core::PhysicalPoint globalPos = capturer_.currentCursorPhysicalPos();

    // Post-draw annotation selection / edit check (works in None, Box, Arrow, Text modes;
    // Mosaic paints freely without hijacking clicks).
    if (session_.state() == core::CaptureState::Adjusting && session_.hasSelection() &&
        activeTool_ != core::AnnotationTool::Mosaic) {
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
            if (CaptureOverlayWidget* targetOverlay = overlayContaining(globalPos)) {
                targetOverlay->beginInlineText(globalPos, annotationColor_, fontSizeLogical_);
            }
            return;
        }

        const core::PhysicalPoint clamped = clampToSelection(globalPos);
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
            };
            break;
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
        case core::AnnotationTool::None:
            break;
        }

        syncPreviewAnnotationToOverlays();
        return;
    }

    // Standard selection / move / resize drag (or Snipaste-style click-vs-drag on hovered window)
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
        }

        syncPreviewAnnotationToOverlays();
        return;
    }

    if (isDrawingAnnotation_ && activePreviewItem_.has_value()) {
        const core::PhysicalPoint clamped = clampToSelection(globalPos);

        if (auto* box = std::get_if<core::BoxAnnotation>(&(*activePreviewItem_))) {
            box->bounds = core::PhysicalRect::fromPoints(annotationDragStart_, clamped);
        } else if (auto* arrow = std::get_if<core::ArrowAnnotation>(&(*activePreviewItem_))) {
            arrow->end = clamped;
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
        if (!annotationDoc_.empty()) {
            syncCommittedAnnotationsToOverlays();
        }
        return;
    }

    if (session_.state() == core::CaptureState::Selecting) {
        if (session_.updateHoverWindow(globalPos)) {
            syncSelectionAndHoverToOverlays();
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
    }
    syncOverlays();
    updateActionBarPosition();
    refreshHoverCursors(globalPos);
}

void CaptureController::onPointerDoubleClicked(core::PhysicalPoint fallbackPos,
                                               Qt::MouseButton button) {
    (void)fallbackPos;
    if (!session_.isActive() || button != Qt::LeftButton ||
        session_.state() != core::CaptureState::Adjusting || !session_.hasSelection() ||
        hasActiveInlineText()) {
        return;
    }

    const core::PhysicalPoint globalPos = capturer_.currentCursorPhysicalPos();

    // Double-click committed Text -> open InlineTextEditor re-edit; double-click Box/Arrow ->
    // absorb cleanly so it never falls through to double-click-to-Copy (Safeguard 2).
    if (activeTool_ != core::AnnotationTool::Mosaic) {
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
}

void CaptureController::recordPerfSample(double captureMs,
                                         double windowSnapshotMs,
                                         double firstPaintMs) const {
    const char* sourceTag = (triggerSource_ == TriggerSource::Hotkey) ? "hotkey" : "tray";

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
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    if (!session_.beginCommit()) {
        return;
    }

    const QImage cropped = composeCroppedSelection();
    // Immediately destroy overlays and release full-screen capture & annotation buffers.
    endSession();

    if (cropped.isNull()) {
        emit statusNotification(QStringLiteral("Aidiediepaste"),
                                QStringLiteral("Failed to crop selected region."),
                                true);
        return;
    }

    const auto clipResult = clipboard_.copyImage(cropped);
    if (!clipResult.ok) {
        emit statusNotification(
            QStringLiteral("Aidiediepaste — Clipboard Error"),
            QString::fromStdString(clipResult.errorMessage),
            true);
    }
}

void CaptureController::commitSave() {
    commitActiveInlineText();
    if (isEditingAnnotation_) {
        cancelActiveAnnotationEdit();
    }
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    if (!session_.beginCommit()) {
        return;
    }

    QImage cropped = composeCroppedSelection();
    // Immediately destroy overlays and release full-screen buffers before opening native dialog.
    endSession();

    if (cropped.isNull()) {
        emit statusNotification(QStringLiteral("Aidiediepaste"),
                                QStringLiteral("Failed to crop selected region."),
                                true);
        return;
    }

    ImageSaveHelper::promptAndSaveAsync(
        std::move(cropped),
        settings_,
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
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    if (!session_.beginCommit()) {
        return;
    }

    const core::PhysicalRect sel = session_.selection();
    const core::MonitorDescriptor* targetMon = session_.monitorForRect(sel);
    QScreen* targetScreen =
        targetMon != nullptr ? findScreenForDescriptor(*targetMon) : QGuiApplication::primaryScreen();

    QRect selLogicalDesktop;
    if (targetMon != nullptr) {
        const int lx1 = targetMon->logicalBounds.x +
                        static_cast<int>(std::floor(
                            targetMon->globalPhysicalToLocalLogicalX(sel.left())));
        const int ly1 = targetMon->logicalBounds.y +
                        static_cast<int>(std::floor(
                            targetMon->globalPhysicalToLocalLogicalY(sel.top())));
        const int lx2 = targetMon->logicalBounds.x +
                        static_cast<int>(std::ceil(
                            targetMon->globalPhysicalToLocalLogicalX(sel.right())));
        const int ly2 = targetMon->logicalBounds.y +
                        static_cast<int>(std::ceil(
                            targetMon->globalPhysicalToLocalLogicalY(sel.bottom())));
        selLogicalDesktop = QRect(lx1, ly1, std::max(1, lx2 - lx1), std::max(1, ly2 - ly1));
    }

    QImage cropped = composeCroppedSelection();
    // Immediately destroy overlays and release full-screen capture & annotation buffers.
    endSession();

    if (cropped.isNull()) {
        emit statusNotification(QStringLiteral("Aidiediepaste"),
                                QStringLiteral("Failed to crop selected region for pinning."),
                                true);
        return;
    }

    emit pinImageReady(cropped, selLogicalDesktop, targetScreen);
}

} // namespace aidiediepaste::ui
