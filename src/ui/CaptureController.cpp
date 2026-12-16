#include "ui/CaptureController.h"

#include "core/config/AppSettings.h"
#include "platform/IClipboardService.h"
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
                                     platform::IClipboardService& clipboard,
                                     QObject* parent)
    : QObject(parent),
      settings_(settings),
      capturer_(capturer),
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

    if (!session_.onMonitorsCaptured(std::move(descriptors))) {
        endSession();
        return;
    }

    if (qApp != nullptr && !appFilterInstalled_) {
        qApp->installEventFilter(this);
        appFilterInstalled_ = true;
    }

    const core::PhysicalPoint cursorPos = capturer_.currentCursorPhysicalPos();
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

    actionBar_ = new CaptureActionBar();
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

    styleBar_ = new AnnotationStyleBar();
    styleBar_->setSelectedColor(annotationColor_);
    styleBar_->setSelectedStrokeWidth(strokeWidthLogical_);
    styleBar_->setSelectedFontSize(fontSizeLogical_);
    styleBar_->setSelectedMosaicShape(mosaicShape_);
    styleBar_->setSelectedMosaicBlockSize(mosaicBlockSizePx_);
    styleBar_->setSelectedMosaicBrushWidth(mosaicBrushWidthLogical_);

    connect(styleBar_, &AnnotationStyleBar::colorSelected, this, [this](const QColor& c) {
        annotationColor_ = c;
        settings_.setAnnotationColor(c.name());
        for (auto& overlay : overlays_) {
            if (overlay && overlay->hasInlineTextEditor()) {
                overlay->updateInlineTextStyle(annotationColor_, fontSizeLogical_);
            }
        }
    });
    connect(styleBar_, &AnnotationStyleBar::strokeWidthSelected, this, [this](int widthPx) {
        strokeWidthLogical_ = widthPx;
        settings_.setAnnotationStrokeWidth(widthPx);
    });
    connect(styleBar_, &AnnotationStyleBar::fontSizeSelected, this, [this](int sizePx) {
        fontSizeLogical_ = sizePx;
        settings_.setAnnotationFontSize(sizePx);
        for (auto& overlay : overlays_) {
            if (overlay && overlay->hasInlineTextEditor()) {
                overlay->updateInlineTextStyle(annotationColor_, fontSizeLogical_);
            }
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
    activeTool_ = core::AnnotationTool::None;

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
        if (isDrawingAnnotation_) {
            cancelActiveStroke();
            return true;
        }
        endSession();
        return true;
    }

    if (session_.state() == core::CaptureState::Adjusting && session_.hasSelection()) {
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

void CaptureController::setActiveTool(core::AnnotationTool tool) {
    commitActiveInlineText();
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }

    activeTool_ = tool;
    if (actionBar_) {
        actionBar_->setActiveTool(activeTool_);
    }
    if (styleBar_) {
        styleBar_->setActiveTool(activeTool_);
    }

    syncOverlays();
    updateActionBarPosition();

    const core::PhysicalPoint cursorPos = capturer_.currentCursorPhysicalPos();
    const bool insideSel = session_.selection().contains(cursorPos);
    for (auto& overlay : overlays_) {
        if (overlay) {
            if (activeTool_ == core::AnnotationTool::None) {
                const auto hit =
                    session_.hitTest(cursorPos, overlay->handleHitRadiusPhysical());
                overlay->setHoverHandle(hit);
            } else {
                overlay->setToolCursor(activeTool_, insideSel);
            }
        }
    }
}

void CaptureController::commitActiveInlineText() {
    bool committed = false;
    for (auto& overlay : overlays_) {
        if (overlay && overlay->hasInlineTextEditor()) {
            if (auto textItem = overlay->takeCommittedInlineText()) {
                core::AnnotationItem item = std::move(*textItem);
                if (core::isAnnotationValid(item)) {
                    commandStack_.execute(
                        std::make_unique<core::AddAnnotationCommand>(annotationDoc_,
                                                                     std::move(item)));
                    committed = true;
                }
            }
        }
    }

    if (committed) {
        syncCommittedAnnotationsToOverlays();
        updateUndoRedoUi();
    }
}

void CaptureController::cancelActiveInlineText() {
    for (auto& overlay : overlays_) {
        if (overlay && overlay->hasInlineTextEditor()) {
            overlay->cancelInlineText();
        }
    }
}

void CaptureController::cancelActiveStroke() {
    isDrawingAnnotation_ = false;
    activePreviewItem_.reset();
    syncPreviewAnnotationToOverlays();
}

void CaptureController::performUndo() {
    commitActiveInlineText();
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    if (commandStack_.undo()) {
        syncCommittedAnnotationsToOverlays();
        updateUndoRedoUi();
    }
}

void CaptureController::performRedo() {
    commitActiveInlineText();
    if (isDrawingAnnotation_) {
        cancelActiveStroke();
    }
    if (commandStack_.redo()) {
        syncCommittedAnnotationsToOverlays();
        updateUndoRedoUi();
    }
}

void CaptureController::updateUndoRedoUi() {
    if (actionBar_) {
        actionBar_->setUndoRedoState(commandStack_.canUndo(), commandStack_.canRedo());
    }
}

void CaptureController::syncOverlays() {
    const core::PhysicalRect sel = session_.selection();
    const bool showHandles = session_.state() == core::CaptureState::Adjusting &&
                             !session_.isDragging() &&
                             activeTool_ == core::AnnotationTool::None;

    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->setSelectionVisual(sel, showHandles);
        }
    }
    syncCommittedAnnotationsToOverlays();
}

void CaptureController::syncCommittedAnnotationsToOverlays() {
    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->syncCommittedAnnotations(annotationDoc_);
        }
    }
}

void CaptureController::syncPreviewAnnotationToOverlays() {
    for (auto& overlay : overlays_) {
        if (overlay) {
            overlay->setPreviewAnnotation(activePreviewItem_);
        }
    }
}

void CaptureController::updateActionBarPosition() {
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
        if (activeTool_ == core::AnnotationTool::None) {
            styleBar_->hide();
        } else {
            styleBar_->setActiveTool(activeTool_);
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

    if (button == Qt::RightButton) {
        // Progressive back-out:
        // 1. Mid-drag stroke -> cancel active stroke
        // 2. Open inline text -> cancel active text box
        // 3. Active annotation tool -> exit back to AnnotationTool::None
        // 4. M2 2-step right-click: Adjusting -> clear selection; Selecting -> cancel session.
        if (isDrawingAnnotation_) {
            cancelActiveStroke();
            return;
        }
        if (hasActiveInlineText()) {
            cancelActiveInlineText();
            return;
        }
        if (activeTool_ != core::AnnotationTool::None) {
            setActiveTool(core::AnnotationTool::None);
            return;
        }

        if (session_.state() == core::CaptureState::Adjusting && session_.hasSelection()) {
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

    // Standard M2 selection / move / resize drag
    session_.beginDrag(globalPos, handleRadiusPx);
    if (actionBar_) {
        actionBar_->hide();
    }
    if (styleBar_) {
        styleBar_->hide();
    }
    syncOverlays();
}

void CaptureController::onPointerMoved(core::PhysicalPoint fallbackPos) {
    (void)fallbackPos;
    if (!session_.isActive()) {
        return;
    }

    const core::PhysicalPoint globalPos = capturer_.currentCursorPhysicalPos();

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
        syncOverlays();
        return;
    }

    if (session_.state() == core::CaptureState::Adjusting) {
        const bool insideSel = session_.selection().contains(globalPos);
        for (auto& overlay : overlays_) {
            if (overlay) {
                if (activeTool_ != core::AnnotationTool::None) {
                    overlay->setToolCursor(activeTool_, insideSel);
                } else {
                    const auto hit =
                        session_.hitTest(globalPos, overlay->handleHitRadiusPhysical());
                    overlay->setHoverHandle(hit);
                }
            }
        }
    }
}

void CaptureController::onPointerReleased(core::PhysicalPoint fallbackPos,
                                          Qt::MouseButton button) {
    (void)fallbackPos;
    if (!session_.isActive() || button != Qt::LeftButton) {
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

    if (!session_.isDragging()) {
        return;
    }

    session_.updateDrag(capturer_.currentCursorPhysicalPos());
    session_.endDrag();
    syncOverlays();
    updateActionBarPosition();
}

void CaptureController::onPointerDoubleClicked(core::PhysicalPoint fallbackPos,
                                               Qt::MouseButton button) {
    (void)fallbackPos;
    if (!session_.isActive() || button != Qt::LeftButton ||
        session_.state() != core::CaptureState::Adjusting || !session_.hasSelection()) {
        return;
    }

    // Do not trigger Copy on double-click while an annotation tool or inline text editor is active.
    if (activeTool_ != core::AnnotationTool::None || hasActiveInlineText()) {
        return;
    }

    const core::PhysicalPoint globalPos = capturer_.currentCursorPhysicalPos();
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
    recordPerfSample(lastCaptureDurationMs_, firstPaintMs);
}

void CaptureController::recordPerfSample(double captureMs, double firstPaintMs) const {
    const char* sourceTag = (triggerSource_ == TriggerSource::Hotkey) ? "hotkey" : "tray";

    const QString logLine = QStringLiteral(
                                "[Perf] source=%1 monitors=%2 captureMs=%3 firstPaintMs=%4")
                                .arg(QString::fromLatin1(sourceTag))
                                .arg(capturedMonitors_.size())
                                .arg(captureMs, 0, 'f', 2)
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
