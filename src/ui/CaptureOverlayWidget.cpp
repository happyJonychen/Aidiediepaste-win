#include "ui/CaptureOverlayWidget.h"

#include "core/capture/FloatingUiPlacement.h"
#include "platform/IPinWindowHelper.h"
#include "ui/AnnotationRenderer.h"
#include "ui/CaptureToolbarTheme.h"
#include "ui/InlineTextEditor.h"

#include <QApplication>
#include <QFont>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QRegion>
#include <QScreen>
#include <QShowEvent>
#include <QWheelEvent>
#include <QWindow>
#include <QtLogging>

#include <algorithm>
#include <array>
#include <cmath>

namespace aidiediepaste::ui {
namespace {

constexpr int kHandleSizeLogical = 8;
constexpr int kHandleHitRadiusLogical = 7;
constexpr int kAnnotationHandleDiameterLogical = 8;
constexpr int kAnnotationChromeDirtyPadLogical = 14;
constexpr int kBadgePaddingX = 8;
constexpr int kBadgePaddingY = 4;
constexpr int kBadgeOffsetY = 6;
constexpr int kHistoryBadgePaddingH = 12;
constexpr int kHistoryBadgePaddingV = 5;
constexpr int kHistoryBadgeTopMargin = 14;
constexpr int kDirtyMarginLogical = 18;
constexpr int kWheelIndicatorTimeoutMs = 700;
constexpr int kWheelPillPaddingH = 7;
constexpr int kWheelPillPaddingV = 3;
constexpr int kWheelPillOffset = 10;
constexpr int kIncrementalCommittedDirtyPadPhys = 4;
constexpr int kMagnifierGridCells = 11;
constexpr int kMagnifierGridHalf = kMagnifierGridCells / 2;
constexpr int kMagnifierCellPx = 12;
constexpr int kMagnifierGridSizePx = kMagnifierGridCells * kMagnifierCellPx;
constexpr int kMagnifierPad = 8;
constexpr int kMagnifierMinCardWidth = 156;
constexpr int kMagnifierGridInfoGap = 6;
constexpr int kMagnifierValueRowHeight = 18;
constexpr int kMagnifierCoordRowHeight = 14;
constexpr int kMagnifierHintRowHeight = 14;
constexpr int kMagnifierRowGap = 1;
constexpr int kMagnifierCardHeight =
    kMagnifierPad + kMagnifierGridSizePx + kMagnifierGridInfoGap + kMagnifierValueRowHeight +
    kMagnifierRowGap + kMagnifierCoordRowHeight + kMagnifierRowGap + kMagnifierHintRowHeight +
    kMagnifierPad;
constexpr int kMagnifierDirtyPad = 5;

core::PhysicalRect activeHighlightRect(const core::PhysicalRect& selection,
                                       const std::optional<core::PhysicalRect>& hoverWindow) {
    if (!selection.isEmpty()) {
        return selection;
    }
    if (hoverWindow.has_value() && !hoverWindow->isEmpty()) {
        return *hoverWindow;
    }
    return {};
}

QPixmap buildDimmedPixmap(const QPixmap& frozen) {
    QPixmap dimmed = frozen.copy();
    if (!dimmed.isNull()) {
        QPainter painter(&dimmed);
        painter.fillRect(dimmed.rect(), QColor(0, 0, 0, 128));
    }
    return dimmed;
}

Qt::CursorShape cursorForHandle(core::ResizeHandle handle) {
    switch (handle) {
    case core::ResizeHandle::TopLeft:
    case core::ResizeHandle::BottomRight:
        return Qt::SizeFDiagCursor;
    case core::ResizeHandle::TopRight:
    case core::ResizeHandle::BottomLeft:
        return Qt::SizeBDiagCursor;
    case core::ResizeHandle::Top:
    case core::ResizeHandle::Bottom:
        return Qt::SizeVerCursor;
    case core::ResizeHandle::Left:
    case core::ResizeHandle::Right:
        return Qt::SizeHorCursor;
    case core::ResizeHandle::MoveBody:
        return Qt::SizeAllCursor;
    case core::ResizeHandle::None:
        return Qt::CrossCursor;
    }
    return Qt::CrossCursor;
}

Qt::CursorShape cursorForAnnotationHandle(core::AnnotationHandle handle) {
    switch (handle) {
    case core::AnnotationHandle::BoxTopLeft:
    case core::AnnotationHandle::BoxBottomRight:
        return Qt::SizeFDiagCursor;
    case core::AnnotationHandle::BoxTopRight:
    case core::AnnotationHandle::BoxBottomLeft:
        return Qt::SizeBDiagCursor;
    case core::AnnotationHandle::BoxTop:
    case core::AnnotationHandle::BoxBottom:
        return Qt::SizeVerCursor;
    case core::AnnotationHandle::BoxLeft:
    case core::AnnotationHandle::BoxRight:
    case core::AnnotationHandle::TextLeft:
    case core::AnnotationHandle::TextRight:
        return Qt::SizeHorCursor;
    case core::AnnotationHandle::Body:
    case core::AnnotationHandle::ArrowStart:
    case core::AnnotationHandle::ArrowEnd:
        return Qt::SizeAllCursor;
    case core::AnnotationHandle::None:
        return Qt::CrossCursor;
    }
    return Qt::CrossCursor;
}

} // namespace

CaptureOverlayWidget::CaptureOverlayWidget(core::MonitorDescriptor monitor,
                                           const QImage& capturedImage,
                                           QScreen* targetScreen,
                                           platform::IPinWindowHelper* windowHelper,
                                           QWidget* parent)
    : QWidget(parent),
      monitor_(std::move(monitor)),
      windowHelper_(windowHelper),
      frozenImage_(capturedImage) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAutoFillBackground(false);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::CrossCursor);

    wheelIndicatorTimer_.setSingleShot(true);
    connect(&wheelIndicatorTimer_,
            &QTimer::timeout,
            this,
            &CaptureOverlayWidget::clearWheelThicknessIndicator);

    // Keep pixmaps in raw physical coordinates (dpr = 1.0) and map explicitly in paintEvent
    // so fractional DPI (125% / 150% / 175%) stays 1:1 sharp without crop or blur.
    frozenPixmap_ = QPixmap::fromImage(frozenImage_);
    frozenPixmap_.setDevicePixelRatio(1.0);
    dimmedPixmap_ = buildDimmedPixmap(frozenPixmap_);
    dimmedPixmap_.setDevicePixelRatio(1.0);

    // 1. Create the native QWindow/HWND BEFORE setGeometry so setScreen() binds the target
    //    screen first and prevents Qt from scaling coordinates with the primary screen's DPI.
    createWinId();
    if (QWindow* handle = windowHandle(); handle != nullptr && targetScreen != nullptr) {
        handle->setScreen(targetScreen);
    }

    // 2. Apply initial logical geometry on the target screen (never short-circuited by stale crect).
    const QRect targetGeom =
        (targetScreen != nullptr && !targetScreen->geometry().isEmpty())
            ? targetScreen->geometry()
            : QRect(monitor_.logicalBounds.x,
                    monitor_.logicalBounds.y,
                    std::max(1, monitor_.logicalBounds.width),
                    std::max(1, monitor_.logicalBounds.height));
    setGeometry(targetGeom);

    // 3. Enforce exact Win32 physical bounds immediately so multi-monitor mixed-DPI chains
    //    never place a secondary or 3rd overlay off-screen.
    enforceExactPhysicalBounds();
}

CaptureOverlayWidget::~CaptureOverlayWidget() {
    releaseBuffers();
}

void CaptureOverlayWidget::enforceExactPhysicalBounds() {
    if (windowHelper_ == nullptr || monitor_.physicalBounds.isEmpty()) {
        return;
    }

    const std::uintptr_t nativeId = static_cast<std::uintptr_t>(winId());
    if (nativeId == 0) {
        return;
    }

    applyingPhysicalGeometry_ = true;
    windowHelper_->applyPinWindowStyles(nativeId);
    windowHelper_->setWindowPhysicalRect(nativeId, monitor_.physicalBounds, true);

    // Verify via GetWindowRect: moving across mixed-DPI monitors can trigger a synchronous
    // DPI transition on the first SetWindowPos, so re-assert once if physical bounds differ.
    const auto actual = windowHelper_->windowPhysicalRect(nativeId);
    if (!actual.has_value() || *actual != monitor_.physicalBounds) {
        windowHelper_->setWindowPhysicalRect(nativeId, monitor_.physicalBounds, true);
        const auto verified = windowHelper_->windowPhysicalRect(nativeId);
        if (!verified.has_value() || *verified != monitor_.physicalBounds) {
            qWarning().noquote()
                << "[CaptureOverlay] Physical bounds mismatch for"
                << QString::fromStdString(monitor_.id)
                << "expected=" << monitor_.physicalBounds.x << monitor_.physicalBounds.y
                << monitor_.physicalBounds.width << "x" << monitor_.physicalBounds.height
                << "actual="
                << (verified.has_value()
                        ? QStringLiteral("%1 %2 %3x%4")
                              .arg(verified->x)
                              .arg(verified->y)
                              .arg(verified->width)
                              .arg(verified->height)
                        : QStringLiteral("<none>"));
        }
    }
    applyingPhysicalGeometry_ = false;
}

void CaptureOverlayWidget::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    enforceExactPhysicalBounds();
}

bool CaptureOverlayWidget::nativeEvent(const QByteArray& eventType,
                                       void* message,
                                       qintptr* result) {
    if (windowHelper_ != nullptr && message != nullptr &&
        (eventType == "windows_generic_MSG" || eventType == "windows_dispatcher_MSG")) {
        platform::DpiChangedEvent dpiEv{};
        if (windowHelper_->tryParseDpiChangedMessage(message, dpiEv)) {
            if (dpiEv.newDpr > 0.1) {
                monitor_.devicePixelRatio = dpiEv.newDpr;
            }
            // Consume WM_DPICHANGED so Qt/Windows never shifts or rescales the capture overlay
            // to Windows' suggestedRect on mixed-DPI transitions.
            if (!applyingPhysicalGeometry_) {
                enforceExactPhysicalBounds();
                update();
            }
            if (result != nullptr) {
                *result = 0;
            }
            return true;
        }
    }
    return QWidget::nativeEvent(eventType, message, result);
}

double CaptureOverlayWidget::globalPhysicalToWidgetLogicalX(int globalPhysicalX) const noexcept {
    const int logicalW = width() > 0 ? width() : monitor_.logicalBounds.width;
    if (monitor_.physicalBounds.width <= 0 || logicalW <= 0) {
        return 0.0;
    }
    return static_cast<double>(globalPhysicalX - monitor_.physicalBounds.x) *
           static_cast<double>(logicalW) / static_cast<double>(monitor_.physicalBounds.width);
}

double CaptureOverlayWidget::globalPhysicalToWidgetLogicalY(int globalPhysicalY) const noexcept {
    const int logicalH = height() > 0 ? height() : monitor_.logicalBounds.height;
    if (monitor_.physicalBounds.height <= 0 || logicalH <= 0) {
        return 0.0;
    }
    return static_cast<double>(globalPhysicalY - monitor_.physicalBounds.y) *
           static_cast<double>(logicalH) / static_cast<double>(monitor_.physicalBounds.height);
}

int CaptureOverlayWidget::handleHitRadiusPhysical() const noexcept {
    const double dpr = std::max(1.0, monitor_.devicePixelRatio);
    return std::max(6, static_cast<int>(std::lround(kHandleHitRadiusLogical * dpr)));
}

int CaptureOverlayWidget::physicalFontSizeToLogical(int physicalFontPx) const noexcept {
    const qreal scaleY = height() > 0
        ? static_cast<qreal>(monitor_.physicalBounds.height) / static_cast<qreal>(height())
        : monitor_.devicePixelRatio;
    return core::clampAnnotationFontSize(
        static_cast<int>(std::lround(physicalFontPx / std::max(0.1, scaleY))));
}

int CaptureOverlayWidget::physicalWidthToLogical(int physicalWidthPx) const noexcept {
    if (physicalWidthPx <= 0) {
        return 0;
    }
    const qreal scaleX = width() > 0
        ? static_cast<qreal>(monitor_.physicalBounds.width) / static_cast<qreal>(width())
        : monitor_.devicePixelRatio;
    return std::max(core::kMinTextWrapWidthLogicalPx,
                    static_cast<int>(std::lround(physicalWidthPx / std::max(0.1, scaleX))));
}

QPointF CaptureOverlayWidget::globalPhysicalToLocalLogicalPoint(
    core::PhysicalPoint globalPhys) const noexcept {
    return {globalPhysicalToWidgetLogicalX(globalPhys.x),
            globalPhysicalToWidgetLogicalY(globalPhys.y)};
}

QRect CaptureOverlayWidget::physicalRectToWidgetLogicalDirty(core::PhysicalRect globalPhys,
                                                             int logicalPad) const {
    const core::PhysicalRect overlap = globalPhys.intersected(monitor_.physicalBounds);
    if (overlap.isEmpty()) {
        return {};
    }
    const qreal x1 = globalPhysicalToWidgetLogicalX(overlap.left());
    const qreal y1 = globalPhysicalToWidgetLogicalY(overlap.top());
    const qreal x2 = globalPhysicalToWidgetLogicalX(overlap.right());
    const qreal y2 = globalPhysicalToWidgetLogicalY(overlap.bottom());
    return QRectF(QPointF(x1, y1), QPointF(x2, y2))
        .toAlignedRect()
        .adjusted(-logicalPad, -logicalPad, logicalPad, logicalPad)
        .intersected(rect());
}

void CaptureOverlayWidget::setSelectionVisual(core::PhysicalRect globalSelection,
                                              bool showHandles,
                                              std::optional<core::PhysicalRect> globalHoverWindow,
                                              bool showSizeBadge) {
    if (globalSelection_ == globalSelection && showHandles_ == showHandles &&
        globalHoverWindow_ == globalHoverWindow && showSizeBadge_ == showSizeBadge) {
        return;
    }

    const core::PhysicalRect oldActive = activeHighlightRect(globalSelection_, globalHoverWindow_);
    const QRect oldDirty = computeSelectionDirtyRect(oldActive, showSizeBadge_);

    globalSelection_ = globalSelection;
    globalHoverWindow_ = globalHoverWindow;
    showHandles_ = showHandles;
    showSizeBadge_ = showSizeBadge;

    const core::PhysicalRect newActive = activeHighlightRect(globalSelection_, globalHoverWindow_);
    const QRect newDirty = computeSelectionDirtyRect(newActive, showSizeBadge_);

    // Release lazy caches immediately if selection no longer touches this monitor.
    if (globalSelection_.intersected(monitor_.physicalBounds).isEmpty()) {
        committedPixmap_ = QPixmap();
        committedRevision_ = 0;
        committedHiddenIndex_.reset();
        mosaicCache_.clear();
    }

    // Minimal QRegion dirty-rect invalidation prevents full-4K repaints when switching
    // between distant windows and ensures clamped edge badges never leave artifacts.
    QRegion dirtyRegion;
    if (const QRect clippedOld = oldDirty.intersected(rect()); !clippedOld.isEmpty()) {
        dirtyRegion += clippedOld;
    }
    if (const QRect clippedNew = newDirty.intersected(rect()); !clippedNew.isEmpty()) {
        dirtyRegion += clippedNew;
    }
    if (!dirtyRegion.isEmpty()) {
        update(dirtyRegion);
    }
}

void CaptureOverlayWidget::setCapturedImage(const QImage& capturedImage) {
    cancelInlineText();

    frozenImage_ = capturedImage;
    frozenPixmap_ = QPixmap::fromImage(frozenImage_);
    frozenPixmap_.setDevicePixelRatio(1.0);
    dimmedPixmap_ = buildDimmedPixmap(frozenPixmap_);
    dimmedPixmap_.setDevicePixelRatio(1.0);

    // CRITICAL: clear MosaicCache and committed annotation layer so Mosaic annotations
    // always pixelate the newly displayed background rather than stale Live pixels.
    mosaicCache_.clear();
    committedPixmap_ = QPixmap();
    committedRevision_ = 0;
    committedHiddenIndex_.reset();
    previewItem_.reset();
    previewShowsChrome_ = false;
    selectedChromeItem_.reset();
    eraserCursor_ = {};
    eraserHoverTargets_.clear();
    overlaySelectionPhys_ = {};
    overlayTranslationPatches_.clear();
    overlayPatchLayouts_.clear();
    overlayTranslationEnabled_ = false;

    update();
}

void CaptureOverlayWidget::setHistoryBadgeText(const QString& text) {
    if (historyBadgeText_ == text) {
        return;
    }

    QRegion dirtyRegion;
    if (!historyBadgeText_.isEmpty()) {
        const QRect oldRect =
            computeHistoryBadgeRect(historyBadgeText_).adjusted(-3, -3, 3, 3).intersected(rect());
        if (!oldRect.isEmpty()) {
            dirtyRegion += oldRect;
        }
    }

    historyBadgeText_ = text;

    if (!historyBadgeText_.isEmpty()) {
        const QRect newRect =
            computeHistoryBadgeRect(historyBadgeText_).adjusted(-3, -3, 3, 3).intersected(rect());
        if (!newRect.isEmpty()) {
            dirtyRegion += newRect;
        }
    }

    if (!dirtyRegion.isEmpty()) {
        update(dirtyRegion);
    }
}

void CaptureOverlayWidget::setHoverHandle(core::ResizeHandle handle) {
    const Qt::CursorShape desired = cursorForHandle(handle);
    if (cursor().shape() != desired) {
        setCursor(desired);
    }
}

void CaptureOverlayWidget::setAnnotationEditCursor(core::AnnotationHandle handle) {
    const Qt::CursorShape desired = cursorForAnnotationHandle(handle);
    if (cursor().shape() != desired) {
        setCursor(desired);
    }
}

void CaptureOverlayWidget::setToolCursor(core::AnnotationTool tool, bool insideSelection) {
    Qt::CursorShape desired = Qt::ArrowCursor;
    if (insideSelection) {
        if (tool == core::AnnotationTool::Text) {
            desired = Qt::IBeamCursor;
        } else if (tool == core::AnnotationTool::Eraser) {
            desired = Qt::BlankCursor;
        } else {
            desired = Qt::CrossCursor;
        }
    } else if (tool == core::AnnotationTool::None) {
        desired = Qt::CrossCursor;
    }
    if (cursor().shape() != desired) {
        setCursor(desired);
    }
}

void CaptureOverlayWidget::syncCommittedAnnotations(
    const core::AnnotationDocument& document,
    std::optional<std::size_t> hiddenIndex,
    std::optional<core::PhysicalRect> dirtyGlobalPhys) {
    const core::PhysicalRect overlap = globalSelection_.intersected(monitor_.physicalBounds);
    const bool hasVisibleItems =
        !document.empty() &&
        !(document.size() == 1 && hiddenIndex.has_value() && *hiddenIndex == 0);

    // Multi-monitor memory hygiene: do not allocate committedPixmap_ on monitors outside selection.
    if (!hasVisibleItems || overlap.isEmpty()) {
        const bool hadLayer = !committedPixmap_.isNull();
        committedPixmap_ = QPixmap();
        committedRevision_ = document.revision();
        committedHiddenIndex_ = hiddenIndex;
        if (document.empty()) {
            mosaicCache_.clear();
        }
        if (hadLayer) {
            QRect dirty;
            if (dirtyGlobalPhys.has_value() && !dirtyGlobalPhys->isEmpty() && !overlap.isEmpty()) {
                const core::PhysicalRect paddedDirty{
                    dirtyGlobalPhys->x - kIncrementalCommittedDirtyPadPhys,
                    dirtyGlobalPhys->y - kIncrementalCommittedDirtyPadPhys,
                    dirtyGlobalPhys->width + kIncrementalCommittedDirtyPadPhys * 2,
                    dirtyGlobalPhys->height + kIncrementalCommittedDirtyPadPhys * 2,
                };
                dirty = physicalRectToWidgetLogicalDirty(paddedDirty.intersected(overlap), 4);
            } else {
                dirty =
                    computeSelectionDirtyRect(globalSelection_, showSizeBadge_).intersected(rect());
            }
            if (!dirty.isEmpty()) {
                update(dirty);
            }
        }
        return;
    }

    if (committedRevision_ == document.revision() && committedHiddenIndex_ == hiddenIndex &&
        !committedPixmap_.isNull()) {
        return;
    }

    // Incremental dirty-rect fast path: update ONLY the touched physical rectangle (+4 px AA pad,
    // clamped to selection overlap) directly on committedPixmap_ (dpr = 1.0, 1:1 physical coords)
    // so live Eraser drags sustain 60-120+ FPS on 4K displays without reallocating 33 MB buffers.
    if (dirtyGlobalPhys.has_value() && !dirtyGlobalPhys->isEmpty() && !committedPixmap_.isNull() &&
        committedHiddenIndex_ == hiddenIndex &&
        committedPixmap_.width() == monitor_.physicalBounds.width &&
        committedPixmap_.height() == monitor_.physicalBounds.height) {
        const core::PhysicalRect paddedDirty{
            dirtyGlobalPhys->x - kIncrementalCommittedDirtyPadPhys,
            dirtyGlobalPhys->y - kIncrementalCommittedDirtyPadPhys,
            dirtyGlobalPhys->width + kIncrementalCommittedDirtyPadPhys * 2,
            dirtyGlobalPhys->height + kIncrementalCommittedDirtyPadPhys * 2,
        };
        const core::PhysicalRect dirtyOverlap = paddedDirty.intersected(overlap);
        committedRevision_ = document.revision();
        if (dirtyOverlap.isEmpty()) {
            return;
        }

        const QRect localDirtyPhys(dirtyOverlap.x - monitor_.physicalBounds.x,
                                   dirtyOverlap.y - monitor_.physicalBounds.y,
                                   dirtyOverlap.width,
                                   dirtyOverlap.height);
        {
            QPainter painter(&committedPixmap_);
            painter.setClipRect(localDirtyPhys);
            painter.setCompositionMode(QPainter::CompositionMode_Source);
            painter.fillRect(localDirtyPhys, Qt::transparent);
            painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
            AnnotationRenderer::renderDocument(painter,
                                               document,
                                               monitor_.physicalBounds.topLeft(),
                                               mosaicCache_,
                                               frozenImage_,
                                               hiddenIndex,
                                               dirtyOverlap);
        }

        const QRect dirtyLogical = physicalRectToWidgetLogicalDirty(dirtyOverlap, 4);
        if (!dirtyLogical.isEmpty()) {
            update(dirtyLogical);
        }
        return;
    }

    QImage layer(monitor_.physicalBounds.width,
                 monitor_.physicalBounds.height,
                 QImage::Format_ARGB32_Premultiplied);
    if (layer.isNull()) {
        return;
    }
    layer.fill(Qt::transparent);

    {
        QPainter painter(&layer);
        // Clip committed annotations cleanly to the active selection overlap on this monitor.
        const QRect localClip(overlap.x - monitor_.physicalBounds.x,
                              overlap.y - monitor_.physicalBounds.y,
                              overlap.width,
                              overlap.height);
        painter.setClipRect(localClip);
        AnnotationRenderer::renderDocument(painter,
                                           document,
                                           monitor_.physicalBounds.topLeft(),
                                           mosaicCache_,
                                           frozenImage_,
                                           hiddenIndex);
    }

    committedPixmap_ = QPixmap::fromImage(layer);
    committedPixmap_.setDevicePixelRatio(1.0);
    committedRevision_ = document.revision();
    committedHiddenIndex_ = hiddenIndex;

    const QRect dirty =
        computeSelectionDirtyRect(globalSelection_, showSizeBadge_).intersected(rect());
    if (!dirty.isEmpty()) {
        update(dirty);
    }
}

void CaptureOverlayWidget::setPreviewAnnotation(std::optional<core::AnnotationItem> previewItem,
                                                bool showSelectionChrome) {
    if (previewItem_ == previewItem && previewShowsChrome_ == showSelectionChrome) {
        return;
    }

    const QRect oldDirty = computeAnnotationDirtyRect(previewItem_);
    previewItem_ = std::move(previewItem);
    previewShowsChrome_ = showSelectionChrome;
    const QRect newDirty = computeAnnotationDirtyRect(previewItem_);

    QRegion dirtyRegion;
    if (const QRect r = oldDirty.intersected(rect()); !r.isEmpty()) {
        dirtyRegion += r;
    }
    if (const QRect r = newDirty.intersected(rect()); !r.isEmpty()) {
        dirtyRegion += r;
    }
    if (!dirtyRegion.isEmpty()) {
        update(dirtyRegion);
    }
}

void CaptureOverlayWidget::appendPreviewBrushPoint(core::PhysicalPoint pt) {
    if (!previewItem_.has_value()) {
        return;
    }
    auto* brush = std::get_if<core::BrushAnnotation>(&(*previewItem_));
    if (brush == nullptr) {
        return;
    }

    brush->points.push_back(pt);
    if (brush->cachedPointBounds.isEmpty()) {
        brush->cachedPointBounds = core::computeBrushPointBounds(brush->points);
    } else {
        brush->cachedPointBounds = brush->cachedPointBounds.united({pt.x, pt.y, 1, 1});
    }

    // Dirty rect covers 0-indexed [n-3, n-2, n-1] so the entire updated quadratic-Bezier tail
    // quadTo(P_{n-2}, mid(P_{n-2}, P_{n-1})) -> lineTo(P_{n-1}) repaints with zero trails.
    const std::size_t n = brush->points.size();
    const std::size_t startIdx = (n >= 3U) ? (n - 3U) : 0U;
    int minX = brush->points[startIdx].x;
    int maxX = minX;
    int minY = brush->points[startIdx].y;
    int maxY = minY;
    for (std::size_t i = startIdx + 1U; i < n; ++i) {
        minX = std::min(minX, brush->points[i].x);
        maxX = std::max(maxX, brush->points[i].x);
        minY = std::min(minY, brush->points[i].y);
        maxY = std::max(maxY, brush->points[i].y);
    }

    const int padPhys = (std::max(1, brush->strokeWidthPx) + 1) / 2 + 6;
    const core::PhysicalRect segPhys{
        minX - padPhys,
        minY - padPhys,
        (maxX - minX) + 1 + padPhys * 2,
        (maxY - minY) + 1 + padPhys * 2,
    };
    const core::PhysicalRect overlap = segPhys.intersected(monitor_.physicalBounds);
    if (overlap.isEmpty()) {
        return;
    }

    const qreal x1 = globalPhysicalToWidgetLogicalX(overlap.left());
    const qreal y1 = globalPhysicalToWidgetLogicalY(overlap.top());
    const qreal x2 = globalPhysicalToWidgetLogicalX(overlap.right());
    const qreal y2 = globalPhysicalToWidgetLogicalY(overlap.bottom());
    const QRect dirty = QRectF(QPointF(x1, y1), QPointF(x2, y2))
                            .toAlignedRect()
                            .adjusted(-4, -4, 4, 4)
                            .intersected(rect());
    if (!dirty.isEmpty()) {
        update(dirty);
    }
}

void CaptureOverlayWidget::showWheelThicknessIndicator(
    const WheelThicknessIndicator& indicator) {
    if (indicator.kind == WheelThicknessIndicator::Kind::None) {
        clearWheelThicknessIndicator();
        return;
    }

    const QRect oldDirty = computeWheelIndicatorDirtyRect(wheelIndicator_);
    wheelIndicator_ = indicator;
    const QRect newDirty = computeWheelIndicatorDirtyRect(wheelIndicator_);

    wheelIndicatorTimer_.start(kWheelIndicatorTimeoutMs);

    QRegion dirtyRegion;
    if (const QRect r = oldDirty.intersected(rect()); !r.isEmpty()) {
        dirtyRegion += r;
    }
    if (const QRect r = newDirty.intersected(rect()); !r.isEmpty()) {
        dirtyRegion += r;
    }
    if (!dirtyRegion.isEmpty()) {
        update(dirtyRegion);
    }
}

void CaptureOverlayWidget::clearWheelThicknessIndicator() {
    wheelIndicatorTimer_.stop();
    if (wheelIndicator_.kind == WheelThicknessIndicator::Kind::None) {
        return;
    }
    const QRect oldDirty = computeWheelIndicatorDirtyRect(wheelIndicator_).intersected(rect());
    wheelIndicator_ = {};
    if (!oldDirty.isEmpty()) {
        update(oldDirty);
    }
}

void CaptureOverlayWidget::setSelectedAnnotationChrome(
    std::optional<core::AnnotationItem> selectedItem) {
    if (selectedChromeItem_ == selectedItem) {
        return;
    }

    const QRect oldDirty = computeAnnotationDirtyRect(selectedChromeItem_);
    selectedChromeItem_ = std::move(selectedItem);
    const QRect newDirty = computeAnnotationDirtyRect(selectedChromeItem_);

    QRegion dirtyRegion;
    if (const QRect r = oldDirty.intersected(rect()); !r.isEmpty()) {
        dirtyRegion += r;
    }
    if (const QRect r = newDirty.intersected(rect()); !r.isEmpty()) {
        dirtyRegion += r;
    }
    if (!dirtyRegion.isEmpty()) {
        update(dirtyRegion);
    }
}

void CaptureOverlayWidget::setEraserCursorVisual(bool visible,
                                                 QPointF centerLocalLogical,
                                                 qreal diameterLogical) {
    if (!visible) {
        clearEraserCursorVisual();
        return;
    }

    const qreal safeDiam = std::max<qreal>(2.0, diameterLogical);
    if (eraserCursor_.visible && eraserCursor_.centerLocalLogical == centerLocalLogical &&
        std::abs(eraserCursor_.diameterLogical - safeDiam) < 1e-3) {
        return;
    }

    const QRect oldDirty = computeEraserCursorDirtyRect(eraserCursor_);
    eraserCursor_.visible = true;
    eraserCursor_.centerLocalLogical = centerLocalLogical;
    eraserCursor_.diameterLogical = safeDiam;
    const QRect newDirty = computeEraserCursorDirtyRect(eraserCursor_);

    QRegion dirtyRegion;
    if (const QRect r = oldDirty.intersected(rect()); !r.isEmpty()) {
        dirtyRegion += r;
    }
    if (const QRect r = newDirty.intersected(rect()); !r.isEmpty()) {
        dirtyRegion += r;
    }
    if (!dirtyRegion.isEmpty()) {
        update(dirtyRegion);
    }
}

void CaptureOverlayWidget::clearEraserCursorVisual() {
    if (!eraserCursor_.visible) {
        return;
    }
    const QRect oldDirty = computeEraserCursorDirtyRect(eraserCursor_).intersected(rect());
    eraserCursor_.visible = false;
    if (!oldDirty.isEmpty()) {
        update(oldDirty);
    }
}

void CaptureOverlayWidget::setEraserHoverTargets(std::vector<core::AnnotationItem> targets) {
    if (eraserHoverTargets_ == targets) {
        return;
    }

    QRegion dirtyRegion;
    for (const auto& item : eraserHoverTargets_) {
        if (const QRect r = computeAnnotationDirtyRect(item).intersected(rect()); !r.isEmpty()) {
            dirtyRegion += r;
        }
    }
    eraserHoverTargets_ = std::move(targets);
    for (const auto& item : eraserHoverTargets_) {
        if (const QRect r = computeAnnotationDirtyRect(item).intersected(rect()); !r.isEmpty()) {
            dirtyRegion += r;
        }
    }
    if (!dirtyRegion.isEmpty()) {
        update(dirtyRegion);
    }
}

void CaptureOverlayWidget::clearEraserHoverTargets() {
    if (eraserHoverTargets_.empty()) {
        return;
    }
    QRegion dirtyRegion;
    for (const auto& item : eraserHoverTargets_) {
        if (const QRect r = computeAnnotationDirtyRect(item).intersected(rect()); !r.isEmpty()) {
            dirtyRegion += r;
        }
    }
    eraserHoverTargets_.clear();
    if (!dirtyRegion.isEmpty()) {
        update(dirtyRegion);
    }
}

void CaptureOverlayWidget::setOverlayTranslationPatches(
    core::PhysicalRect selectionPhys,
    std::vector<OverlayTranslatedPatch> patches,
    bool enabled) {
    const core::PhysicalRect oldRect =
        globalSelection_.isEmpty() ? overlaySelectionPhys_ : globalSelection_;
    const QRect oldDirty = computeSelectionDirtyRect(oldRect, false);

    overlaySelectionPhys_ = selectionPhys;
    overlayTranslationPatches_ = std::move(patches);
    overlayPatchLayouts_ =
        (!overlayTranslationPatches_.empty() && !overlaySelectionPhys_.isEmpty())
            ? OverlayTranslationRenderer::computeLayouts(
                  overlayTranslationPatches_,
                  overlaySelectionPhys_.width,
                  overlaySelectionPhys_.height)
            : std::vector<OverlayTranslationRenderer::PatchLayout>{};
    overlayTranslationEnabled_ = enabled && !overlayTranslationPatches_.empty();

    const core::PhysicalRect newRect =
        globalSelection_.isEmpty() ? overlaySelectionPhys_ : globalSelection_;
    const QRect newDirty = computeSelectionDirtyRect(newRect, false);

    QRegion dirtyRegion;
    if (const QRect r = oldDirty.intersected(rect()); !r.isEmpty()) {
        dirtyRegion += r;
    }
    if (const QRect r = newDirty.intersected(rect()); !r.isEmpty()) {
        dirtyRegion += r;
    }
    if (!dirtyRegion.isEmpty()) {
        update(dirtyRegion);
    }
}

void CaptureOverlayWidget::setOverlayTranslationEnabled(bool enabled) {
    const bool effective = enabled && !overlayTranslationPatches_.empty();
    if (overlayTranslationEnabled_ == effective) {
        return;
    }
    overlayTranslationEnabled_ = effective;
    const core::PhysicalRect target =
        globalSelection_.isEmpty() ? overlaySelectionPhys_ : globalSelection_;
    const QRect dirty = computeSelectionDirtyRect(target, false).intersected(rect());
    if (!dirty.isEmpty()) {
        update(dirty);
    }
}

void CaptureOverlayWidget::clearOverlayTranslation() {
    const bool hadVisible = overlayTranslationEnabled_ && !overlayTranslationPatches_.empty();
    const core::PhysicalRect target =
        globalSelection_.isEmpty() ? overlaySelectionPhys_ : globalSelection_;
    overlaySelectionPhys_ = {};
    overlayTranslationPatches_.clear();
    overlayPatchLayouts_.clear();
    overlayTranslationEnabled_ = false;
    if (hadVisible) {
        const QRect dirty = computeSelectionDirtyRect(target, false).intersected(rect());
        if (!dirty.isEmpty()) {
            update(dirty);
        }
    }
}

void CaptureOverlayWidget::beginInlineText(core::PhysicalPoint globalClickPos,
                                           const QColor& textColor,
                                           int fontLogicalPixelSize,
                                           core::TextFormatStyle textFormat,
                                           const QString& initialText,
                                           int initialWrapWidthLogical) {
    cancelInlineText();

    const core::PhysicalRect overlap = globalSelection_.intersected(monitor_.physicalBounds);
    if (overlap.isEmpty()) {
        return;
    }

    const int clickX =
        static_cast<int>(std::lround(globalPhysicalToWidgetLogicalX(globalClickPos.x)));
    const int clickY =
        static_cast<int>(std::lround(globalPhysicalToWidgetLogicalY(globalClickPos.y)));

    const int selX1 =
        static_cast<int>(std::floor(globalPhysicalToWidgetLogicalX(overlap.left())));
    const int selY1 =
        static_cast<int>(std::floor(globalPhysicalToWidgetLogicalY(overlap.top())));
    const int selX2 =
        static_cast<int>(std::ceil(globalPhysicalToWidgetLogicalX(overlap.right())));
    const int selY2 =
        static_cast<int>(std::ceil(globalPhysicalToWidgetLogicalY(overlap.bottom())));
    const QRect selectionBounds(selX1,
                                selY1,
                                std::max(core::kMinTextWrapWidthLogicalPx, selX2 - selX1),
                                std::max(24, selY2 - selY1));
    const QRect monitorBounds =
        rect().isValid() ? rect().adjusted(4, 4, -4, -4) : selectionBounds;

    inlineTextEditor_ = new InlineTextEditor(QPoint(clickX, clickY),
                                             selectionBounds,
                                             monitorBounds,
                                             textColor,
                                             fontLogicalPixelSize,
                                             textFormat,
                                             this,
                                             initialText,
                                             initialWrapWidthLogical);
    connect(inlineTextEditor_,
            &InlineTextEditor::commitRequested,
            this,
            &CaptureOverlayWidget::inlineTextCommitRequested);
    connect(inlineTextEditor_,
            &InlineTextEditor::cancelRequested,
            this,
            &CaptureOverlayWidget::inlineTextCancelRequested);

    inlineTextEditor_->show();
    inlineTextEditor_->raise();
    activateWindow();
    inlineTextEditor_->focusEditor(Qt::MouseFocusReason);
}

void CaptureOverlayWidget::updateInlineTextStyle(const QColor& textColor,
                                                 int fontLogicalPixelSize,
                                                 core::TextFormatStyle textFormat) {
    if (inlineTextEditor_) {
        inlineTextEditor_->applyStyle(textColor, fontLogicalPixelSize, textFormat);
    }
}

void CaptureOverlayWidget::focusInlineTextEditor() {
    if (!inlineTextEditor_) {
        return;
    }
    if (!isActiveWindow()) {
        // Activate without calling this->raise() so floating toolbars remain above the overlay.
        activateWindow();
    }
    if (!inlineTextHasFocus()) {
        inlineTextEditor_->focusEditor(Qt::OtherFocusReason);
    }
}

std::optional<core::TextAnnotation> CaptureOverlayWidget::takeCommittedInlineText() {
    if (!inlineTextEditor_) {
        return std::nullopt;
    }

    const QString text = inlineTextEditor_->toPlainText();
    const QPoint originLogical = inlineTextEditor_->textOriginInParent();
    const QColor color = inlineTextEditor_->textColor();
    const int logicalFontPx = inlineTextEditor_->fontLogicalPixelSize();
    const core::TextFormatStyle textFormat = inlineTextEditor_->textFormat();
    const int wrapWidthLogical = inlineTextEditor_->effectiveWrapWidthLogical();

    inlineTextEditor_->hide();
    inlineTextEditor_->deleteLater();
    inlineTextEditor_.clear();

    // Restore focus cleanly to overlay after editor closes.
    setFocus(Qt::OtherFocusReason);

    if (text.trimmed().isEmpty()) {
        return std::nullopt;
    }

    const qreal scaleX = width() > 0
        ? static_cast<qreal>(monitor_.physicalBounds.width) / static_cast<qreal>(width())
        : monitor_.devicePixelRatio;
    const qreal scaleY = height() > 0
        ? static_cast<qreal>(monitor_.physicalBounds.height) / static_cast<qreal>(height())
        : monitor_.devicePixelRatio;
    const int physicalFontPx = std::max(
        core::kMinAnnotationFontSizePx, static_cast<int>(std::lround(logicalFontPx * scaleY)));
    const int physicalWrapW = wrapWidthLogical > 0
        ? std::max(1, static_cast<int>(std::lround(wrapWidthLogical * scaleX)))
        : 0;

    const core::PhysicalPoint anchorPhys =
        localEventToGlobalPhysical(QPointF(originLogical));

    core::TextAnnotation annotation;
    annotation.anchor = anchorPhys;
    annotation.utf8Text = text.toUtf8().toStdString();
    annotation.color = core::RgbaColor{
        static_cast<std::uint8_t>(color.red()),
        static_cast<std::uint8_t>(color.green()),
        static_cast<std::uint8_t>(color.blue()),
        static_cast<std::uint8_t>(color.alpha()),
    };
    annotation.fontPixelSize = physicalFontPx;
    annotation.fontFamily = "Segoe UI";
    annotation.wrapWidthPx = physicalWrapW;
    annotation.setFormatStyle(textFormat);
    annotation.measuredSize = AnnotationRenderer::measureTextPhysicalSize(annotation);
    return annotation;
}

void CaptureOverlayWidget::cancelInlineText() {
    if (inlineTextEditor_) {
        inlineTextEditor_->hide();
        inlineTextEditor_->deleteLater();
        inlineTextEditor_.clear();
        setFocus(Qt::OtherFocusReason);
    }
}

void CaptureOverlayWidget::setInlineTextMouseTransparent(bool transparent) {
    if (inlineTextEditor_) {
        inlineTextEditor_->setAttribute(Qt::WA_TransparentForMouseEvents, transparent);
    }
}

void CaptureOverlayWidget::setMagnifierState(const MagnifierState& state) {
    if (magnifier_ == state) {
        return;
    }
    const QRect oldDirty = computeMagnifierDirtyRect(magnifier_).intersected(rect());
    magnifier_ = state;
    const QRect newDirty = computeMagnifierDirtyRect(magnifier_).intersected(rect());
    const QRect combined = oldDirty.united(newDirty);
    if (!combined.isEmpty()) {
        update(combined);
    }
}

void CaptureOverlayWidget::clearMagnifier() {
    if (!magnifier_.visible) {
        return;
    }
    const QRect oldDirty = computeMagnifierDirtyRect(magnifier_).intersected(rect());
    magnifier_ = {};
    if (!oldDirty.isEmpty()) {
        update(oldDirty);
    }
}

void CaptureOverlayWidget::setStandaloneColorPickerMode(bool enabled) {
    if (standaloneColorPickerMode_ == enabled) {
        return;
    }
    standaloneColorPickerMode_ = enabled;
    update();
}

std::optional<core::RgbaColor> CaptureOverlayWidget::samplePixelAtGlobalPhysical(
    core::PhysicalPoint globalPhys) const noexcept {
    if (frozenImage_.isNull()) {
        return std::nullopt;
    }
    const int lx = globalPhys.x - monitor_.physicalBounds.x;
    const int ly = globalPhys.y - monitor_.physicalBounds.y;
    if (lx < 0 || ly < 0 || lx >= frozenImage_.width() || ly >= frozenImage_.height()) {
        return std::nullopt;
    }
    const QRgb px = frozenImage_.pixel(lx, ly);
    return core::RgbaColor{
        static_cast<std::uint8_t>(qRed(px)),
        static_cast<std::uint8_t>(qGreen(px)),
        static_cast<std::uint8_t>(qBlue(px)),
        255U,
    };
}

bool CaptureOverlayWidget::hasInlineTextEditor() const noexcept {
    return !inlineTextEditor_.isNull();
}

bool CaptureOverlayWidget::inlineTextHasFocus() const noexcept {
    return inlineTextEditor_ && inlineTextEditor_->hasEditorFocus();
}

bool CaptureOverlayWidget::isInlineTextWidget(const QObject* obj) const noexcept {
    if (!inlineTextEditor_ || obj == nullptr) {
        return false;
    }
    for (const QObject* cur = obj; cur != nullptr; cur = cur->parent()) {
        if (cur == inlineTextEditor_.data()) {
            return true;
        }
    }
    return false;
}

InlineTextEditor* CaptureOverlayWidget::inlineTextEditor() const noexcept {
    return inlineTextEditor_.data();
}

void CaptureOverlayWidget::releaseBuffers() {
    cancelInlineText();
    wheelIndicatorTimer_.stop();
    wheelIndicator_ = {};
    magnifier_ = {};
    standaloneColorPickerMode_ = false;
    previewItem_.reset();
    previewShowsChrome_ = false;
    selectedChromeItem_.reset();
    eraserCursor_ = {};
    eraserHoverTargets_.clear();
    overlaySelectionPhys_ = {};
    overlayTranslationPatches_.clear();
    overlayPatchLayouts_.clear();
    overlayTranslationEnabled_ = false;
    globalHoverWindow_.reset();
    showSizeBadge_ = false;
    historyBadgeText_.clear();
    committedPixmap_ = QPixmap();
    committedRevision_ = 0;
    committedHiddenIndex_.reset();
    mosaicCache_.clear();
    frozenPixmap_ = QPixmap();
    dimmedPixmap_ = QPixmap();
    frozenImage_ = QImage();
}

QRect CaptureOverlayWidget::computeSizeBadgeRect(const QRectF& localLogicalSel,
                                                 const QString& labelText) const {
    QFont badgeFont = font();
    badgeFont.setPointSize(9);
    badgeFont.setBold(true);
    const QFontMetrics fm(badgeFont);

    const int badgeW = fm.horizontalAdvance(labelText) + kBadgePaddingX * 2;
    const int badgeH = fm.height() + kBadgePaddingY * 2;

    int x = static_cast<int>(std::floor(localLogicalSel.left()));
    int y = static_cast<int>(std::floor(localLogicalSel.top())) - badgeH - kBadgeOffsetY;

    if (y < 4) {
        y = static_cast<int>(std::floor(localLogicalSel.top())) + kBadgeOffsetY;
    }
    x = std::clamp(x, 4, std::max(4, width() - badgeW - 4));
    y = std::clamp(y, 4, std::max(4, height() - badgeH - 4));
    return QRect(x, y, badgeW, badgeH);
}

QRect CaptureOverlayWidget::computeHistoryBadgeRect(const QString& text) const {
    if (text.isEmpty()) {
        return {};
    }
    const QFontMetrics fm(toolbar_theme::uiFont(12, QFont::Medium));
    const int pillW = fm.horizontalAdvance(text) + kHistoryBadgePaddingH * 2 + 2;
    const int pillH = fm.height() + kHistoryBadgePaddingV * 2 + 2;
    const int x = std::clamp((width() - pillW) / 2, 8, std::max(8, width() - pillW - 8));
    const int y = std::clamp(kHistoryBadgeTopMargin, 8, std::max(8, height() - pillH - 8));
    return {x, y, pillW, pillH};
}

QRect CaptureOverlayWidget::computeEraserCursorDirtyRect(
    const EraserCursorVisual& visual) const {
    if (!visual.visible) {
        return {};
    }
    const qreal half = std::max<qreal>(4.0, visual.diameterLogical * 0.5) + 6.0;
    return QRectF(visual.centerLocalLogical.x() - half,
                  visual.centerLocalLogical.y() - half,
                  half * 2.0,
                  half * 2.0)
        .toAlignedRect();
}

QRect CaptureOverlayWidget::computeWheelIndicatorPillRect(
    const WheelThicknessIndicator& indicator) const {
    if (indicator.kind == WheelThicknessIndicator::Kind::None || indicator.labelText.isEmpty()) {
        return {};
    }

    const QFontMetrics fm(toolbar_theme::uiFont(11, QFont::DemiBold));
    const int pillW = fm.horizontalAdvance(indicator.labelText) + kWheelPillPaddingH * 2 + 4;
    const int pillH = fm.height() + kWheelPillPaddingV * 2 + 4;

    const qreal halfExtent = (indicator.kind == WheelThicknessIndicator::Kind::TextSize)
                                 ? 4.0
                                 : std::max<qreal>(6.0, indicator.visualExtentLogical * 0.5);
    const qreal ax = indicator.anchorLocalLogical.x();
    const qreal ay = indicator.anchorLocalLogical.y();

    int x = static_cast<int>(std::lround(ax + halfExtent + kWheelPillOffset));
    int y = static_cast<int>(std::lround(ay + halfExtent + kWheelPillOffset));

    if (x + pillW > width() - 6) {
        x = static_cast<int>(std::lround(ax - halfExtent - kWheelPillOffset)) - pillW;
    }
    if (y + pillH > height() - 6) {
        y = static_cast<int>(std::lround(ay - halfExtent - kWheelPillOffset)) - pillH;
    }

    x = std::clamp(x, 6, std::max(6, width() - pillW - 6));
    y = std::clamp(y, 6, std::max(6, height() - pillH - 6));
    return {x, y, pillW, pillH};
}

QRect CaptureOverlayWidget::computeWheelIndicatorDirtyRect(
    const WheelThicknessIndicator& indicator) const {
    if (indicator.kind == WheelThicknessIndicator::Kind::None) {
        return {};
    }

    QRect dirty = computeWheelIndicatorPillRect(indicator).adjusted(-4, -4, 4, 4);
    if (indicator.kind == WheelThicknessIndicator::Kind::StrokeRing ||
        indicator.kind == WheelThicknessIndicator::Kind::MosaicBlock) {
        const qreal half = std::max<qreal>(3.0, indicator.visualExtentLogical * 0.5) + 6.0;
        const QRect shapeRect = QRectF(indicator.anchorLocalLogical.x() - half,
                                       indicator.anchorLocalLogical.y() - half,
                                       half * 2.0,
                                       half * 2.0)
                                    .toAlignedRect();
        dirty = dirty.isEmpty() ? shapeRect : dirty.united(shapeRect);
    }
    return dirty;
}

QRect CaptureOverlayWidget::computeSelectionDirtyRect(core::PhysicalRect globalSelection,
                                                      bool includeBadge) const {
    if (globalSelection.isEmpty()) {
        return {};
    }

    const core::PhysicalRect overlap = globalSelection.intersected(monitor_.physicalBounds);
    if (overlap.isEmpty()) {
        return {};
    }

    const qreal x1 = globalPhysicalToWidgetLogicalX(overlap.left());
    const qreal y1 = globalPhysicalToWidgetLogicalY(overlap.top());
    const qreal x2 = globalPhysicalToWidgetLogicalX(overlap.right());
    const qreal y2 = globalPhysicalToWidgetLogicalY(overlap.bottom());
    const QRectF localSel(QPointF(x1, y1), QPointF(x2, y2));

    QRect dirty = localSel.toAlignedRect().adjusted(
        -kDirtyMarginLogical, -kDirtyMarginLogical, kDirtyMarginLogical, kDirtyMarginLogical);

    if (includeBadge) {
        const QString labelText =
            QStringLiteral("%1 × %2").arg(globalSelection.width).arg(globalSelection.height);
        const QRect badgeRect = computeSizeBadgeRect(localSel, labelText).adjusted(-4, -4, 4, 4);
        dirty = dirty.united(badgeRect);
    }
    return dirty;
}

QRect CaptureOverlayWidget::computeAnnotationDirtyRect(
    const std::optional<core::AnnotationItem>& item) const {
    if (!item.has_value()) {
        return {};
    }

    const core::PhysicalRect bounds = core::annotationBounds(*item);
    const core::PhysicalRect overlap = bounds.intersected(monitor_.physicalBounds);
    if (overlap.isEmpty()) {
        return {};
    }

    const qreal x1 = globalPhysicalToWidgetLogicalX(overlap.left());
    const qreal y1 = globalPhysicalToWidgetLogicalY(overlap.top());
    const qreal x2 = globalPhysicalToWidgetLogicalX(overlap.right());
    const qreal y2 = globalPhysicalToWidgetLogicalY(overlap.bottom());
    return QRectF(QPointF(x1, y1), QPointF(x2, y2))
        .toAlignedRect()
        .adjusted(-kAnnotationChromeDirtyPadLogical,
                  -kAnnotationChromeDirtyPadLogical,
                  kAnnotationChromeDirtyPadLogical,
                  kAnnotationChromeDirtyPadLogical);
}

core::PhysicalPoint CaptureOverlayWidget::localEventToGlobalPhysical(
    const QPointF& localPos) const {
    const int logicalW = width() > 0 ? width() : monitor_.logicalBounds.width;
    const int logicalH = height() > 0 ? height() : monitor_.logicalBounds.height;
    const double scaleX = logicalW > 0
        ? static_cast<double>(monitor_.physicalBounds.width) / static_cast<double>(logicalW)
        : monitor_.devicePixelRatio;
    const double scaleY = logicalH > 0
        ? static_cast<double>(monitor_.physicalBounds.height) / static_cast<double>(logicalH)
        : monitor_.devicePixelRatio;

    const int localPhysX = std::clamp(
        static_cast<int>(std::lround(localPos.x() * scaleX)), 0, monitor_.physicalBounds.width);
    const int localPhysY = std::clamp(
        static_cast<int>(std::lround(localPos.y() * scaleY)), 0, monitor_.physicalBounds.height);
    return {monitor_.physicalBounds.x + localPhysX, monitor_.physicalBounds.y + localPhysY};
}

void CaptureOverlayWidget::drawPhysicalRegion(QPainter& painter,
                                              const QPixmap& source,
                                              const QRect& dirtyLogical) const {
    if (source.isNull() || dirtyLogical.isEmpty() || width() <= 0 || height() <= 0) {
        return;
    }

    const qreal physW = static_cast<qreal>(source.width());
    const qreal physH = static_cast<qreal>(source.height());
    const qreal logicalW = static_cast<qreal>(width());
    const qreal logicalH = static_cast<qreal>(height());
    const qreal scaleX = physW / logicalW;
    const qreal scaleY = physH / logicalH;

    const int sx1 = std::clamp(static_cast<int>(std::floor(dirtyLogical.left() * scaleX)),
                               0,
                               source.width());
    const int sy1 = std::clamp(static_cast<int>(std::floor(dirtyLogical.top() * scaleY)),
                               0,
                               source.height());
    const int sx2 = std::clamp(static_cast<int>(std::ceil((dirtyLogical.right() + 1) * scaleX)),
                               0,
                               source.width());
    const int sy2 = std::clamp(static_cast<int>(std::ceil((dirtyLogical.bottom() + 1) * scaleY)),
                               0,
                               source.height());
    if (sx2 <= sx1 || sy2 <= sy1) {
        return;
    }

    const QRectF srcRect(sx1, sy1, sx2 - sx1, sy2 - sy1);
    const QRectF dstRect(sx1 / scaleX,
                         sy1 / scaleY,
                         (sx2 - sx1) / scaleX,
                         (sy2 - sy1) / scaleY);
    painter.drawPixmap(dstRect, source, srcRect);
}

void CaptureOverlayWidget::drawAnnotationSelectionChrome(QPainter& painter,
                                                         const core::AnnotationItem& item) const {
    const auto drawCircularHandle = [this, &painter](core::PhysicalPoint pt) {
        const bool onThisMonitor =
            pt.x >= monitor_.physicalBounds.left() && pt.x <= monitor_.physicalBounds.right() &&
            pt.y >= monitor_.physicalBounds.top() && pt.y <= monitor_.physicalBounds.bottom();
        if (!onThisMonitor) {
            return;
        }
        const qreal hx = globalPhysicalToWidgetLogicalX(pt.x);
        const qreal hy = globalPhysicalToWidgetLogicalY(pt.y);
        const qreal r = static_cast<qreal>(kAnnotationHandleDiameterLogical) * 0.5;
        painter.setPen(QPen(QColor(0x25, 0x63, 0xEB), 1.5));
        painter.setBrush(Qt::white);
        painter.drawEllipse(QPointF(hx, hy), r, r);
    };

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    if (const auto* box = std::get_if<core::BoxAnnotation>(&item)) {
        if (!box->bounds.isEmpty()) {
            const core::PhysicalRect overlap = box->bounds.intersected(monitor_.physicalBounds);
            if (!overlap.isEmpty()) {
                const qreal bx1 = globalPhysicalToWidgetLogicalX(overlap.left());
                const qreal by1 = globalPhysicalToWidgetLogicalY(overlap.top());
                const qreal bx2 = globalPhysicalToWidgetLogicalX(overlap.right());
                const qreal by2 = globalPhysicalToWidgetLogicalY(overlap.bottom());
                QPen outlinePen(QColor(0x25, 0x63, 0xEB), 1.0, Qt::DashLine);
                outlinePen.setCosmetic(true);
                painter.setPen(outlinePen);
                painter.setBrush(Qt::NoBrush);
                painter.drawRect(QRectF(QPointF(bx1, by1), QPointF(bx2, by2)));
            }

            constexpr std::array<core::AnnotationHandle, 8> kHandles = {{
                core::AnnotationHandle::BoxTopLeft,
                core::AnnotationHandle::BoxTop,
                core::AnnotationHandle::BoxTopRight,
                core::AnnotationHandle::BoxLeft,
                core::AnnotationHandle::BoxRight,
                core::AnnotationHandle::BoxBottomLeft,
                core::AnnotationHandle::BoxBottom,
                core::AnnotationHandle::BoxBottomRight,
            }};
            for (const core::AnnotationHandle handle : kHandles) {
                drawCircularHandle(core::boxHandleCenter(*box, handle));
            }
        }
    } else if (const auto* arrow = std::get_if<core::ArrowAnnotation>(&item)) {
        if (arrow->start != arrow->end) {
            drawCircularHandle(arrow->start);
            drawCircularHandle(arrow->end);
        }
    } else if (const auto* brush = std::get_if<core::BrushAnnotation>(&item)) {
        const core::PhysicalRect pts = core::brushPointsBounds(*brush);
        if (!pts.isEmpty()) {
            const int halfStroke = (std::max(1, brush->strokeWidthPx) + 1) / 2;
            const core::PhysicalRect paddedPhys{
                pts.x - halfStroke,
                pts.y - halfStroke,
                pts.width + halfStroke * 2,
                pts.height + halfStroke * 2,
            };
            const core::PhysicalRect overlap = paddedPhys.intersected(monitor_.physicalBounds);
            if (!overlap.isEmpty()) {
                const qreal bx1 = globalPhysicalToWidgetLogicalX(overlap.left()) - 2.0;
                const qreal by1 = globalPhysicalToWidgetLogicalY(overlap.top()) - 2.0;
                const qreal bx2 = globalPhysicalToWidgetLogicalX(overlap.right()) + 2.0;
                const qreal by2 = globalPhysicalToWidgetLogicalY(overlap.bottom()) + 2.0;
                QPen framePen(QColor(0x25, 0x63, 0xEB), 1.0, Qt::DashLine);
                framePen.setCosmetic(true);
                painter.setPen(framePen);
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(QRectF(QPointF(bx1, by1), QPointF(bx2, by2)), 3.0, 3.0);
            }
        }
    } else if (const auto* text = std::get_if<core::TextAnnotation>(&item)) {
        const core::PhysicalRect eff = core::textEffectiveBounds(*text);
        const core::PhysicalRect overlap = eff.intersected(monitor_.physicalBounds);
        if (!overlap.isEmpty()) {
            const qreal tx1 = globalPhysicalToWidgetLogicalX(overlap.left()) - 2.0;
            const qreal ty1 = globalPhysicalToWidgetLogicalY(overlap.top()) - 2.0;
            const qreal tx2 = globalPhysicalToWidgetLogicalX(overlap.right()) + 2.0;
            const qreal ty2 = globalPhysicalToWidgetLogicalY(overlap.bottom()) + 2.0;
            QPen framePen(QColor(0x25, 0x63, 0xEB), 1.0, Qt::DashLine);
            framePen.setCosmetic(true);
            painter.setPen(framePen);
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(QPointF(tx1, ty1), QPointF(tx2, ty2)), 2.0, 2.0);
        }
        if (!eff.isEmpty()) {
            drawCircularHandle(core::textHandleCenter(*text, core::AnnotationHandle::TextLeft));
            drawCircularHandle(core::textHandleCenter(*text, core::AnnotationHandle::TextRight));
        }
    }

    painter.restore();
}

void CaptureOverlayWidget::drawEraserHoverHighlight(QPainter& painter,
                                                    const core::AnnotationItem& item) const {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    QPen whiteBack(QColor(255, 255, 255, 225), 2.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    whiteBack.setCosmetic(true);
    QPen crimsonDash(QColor(0xDC, 0x26, 0x26, 235), 1.5, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin);
    crimsonDash.setCosmetic(true);
    const QColor softFill(0xEF, 0x44, 0x44, 34);

    if (const auto* box = std::get_if<core::BoxAnnotation>(&item)) {
        if (!box->bounds.isEmpty()) {
            const core::PhysicalRect overlap = box->bounds.intersected(monitor_.physicalBounds);
            if (!overlap.isEmpty()) {
                const qreal bx1 = globalPhysicalToWidgetLogicalX(box->bounds.left());
                const qreal by1 = globalPhysicalToWidgetLogicalY(box->bounds.top());
                const qreal bx2 = globalPhysicalToWidgetLogicalX(box->bounds.right());
                const qreal by2 = globalPhysicalToWidgetLogicalY(box->bounds.bottom());
                const QRectF r(QPointF(bx1, by1), QPointF(bx2, by2));
                const qreal strokeLogical = std::max<qreal>(
                    1.0,
                    static_cast<qreal>(std::max(1, box->strokeWidthPx)) /
                        std::max<qreal>(1.0, monitor_.devicePixelRatio));

                // Hollow border-only highlight so users immediately see interior stays safe.
                painter.setBrush(Qt::NoBrush);
                painter.setPen(QPen(QColor(0xEF, 0x44, 0x44, 80), strokeLogical + 6.0));
                painter.drawRect(r);
                painter.setPen(whiteBack);
                painter.drawRect(r);
                painter.setPen(crimsonDash);
                painter.drawRect(r);
            }
        }
    } else if (const auto* arrow = std::get_if<core::ArrowAnnotation>(&item)) {
        if (arrow->start != arrow->end && width() > 0 && height() > 0 &&
            monitor_.physicalBounds.width > 0 && monitor_.physicalBounds.height > 0) {
            const qreal invScaleX = static_cast<qreal>(width()) /
                                    static_cast<qreal>(monitor_.physicalBounds.width);
            const qreal invScaleY = static_cast<qreal>(height()) /
                                    static_cast<qreal>(monitor_.physicalBounds.height);
            const core::PhysicalPoint origin = monitor_.physicalBounds.topLeft();
            const QPointF p1(static_cast<qreal>(arrow->start.x - origin.x),
                             static_cast<qreal>(arrow->start.y - origin.y));
            const QPointF p2(static_cast<qreal>(arrow->end.x - origin.x),
                             static_cast<qreal>(arrow->end.y - origin.y));
            const qreal dx = p2.x() - p1.x();
            const qreal dy = p2.y() - p1.y();
            const qreal len = std::hypot(dx, dy);
            if (len >= 1.0) {
                painter.save();
                painter.scale(invScaleX, invScaleY);

                const qreal stroke = static_cast<qreal>(std::max(1, arrow->strokeWidthPx));
                QPen haloPen(QColor(0xEF, 0x44, 0x44, 85),
                             stroke + 6.0,
                             Qt::SolidLine,
                             Qt::RoundCap,
                             Qt::RoundJoin);
                painter.setPen(haloPen);
                painter.setBrush(Qt::NoBrush);
                painter.drawLine(p1, p2);

                if (arrow->headStyle == core::LineHeadStyle::Arrow) {
                    const qreal ux = dx / len;
                    const qreal uy = dy / len;
                    const qreal nx = -uy;
                    const qreal ny = ux;
                    const qreal headLen = std::clamp(stroke * 4.2, 12.0, len * 0.65);
                    const qreal headHalfW = headLen * 0.44;
                    const qreal neckOffset = headLen * 0.78;
                    const QPointF shaftEnd(p2.x() - ux * neckOffset, p2.y() - uy * neckOffset);
                    const QPointF baseCenter(p2.x() - ux * headLen, p2.y() - uy * headLen);
                    const QPointF leftWing(baseCenter.x() + nx * headHalfW,
                                           baseCenter.y() + ny * headHalfW);
                    const QPointF rightWing(baseCenter.x() - nx * headHalfW,
                                            baseCenter.y() - ny * headHalfW);

                    if (len > neckOffset) {
                        painter.setPen(whiteBack);
                        painter.drawLine(p1, shaftEnd);
                        painter.setPen(crimsonDash);
                        painter.drawLine(p1, shaftEnd);
                    }

                    QPolygonF head;
                    head << p2 << leftWing << shaftEnd << rightWing;
                    painter.setBrush(QColor(0xEF, 0x44, 0x44, 52));
                    painter.setPen(whiteBack);
                    painter.drawPolygon(head);
                    painter.setBrush(Qt::NoBrush);
                    painter.setPen(crimsonDash);
                    painter.drawPolygon(head);
                } else {
                    painter.setPen(whiteBack);
                    painter.drawLine(p1, p2);
                    painter.setPen(crimsonDash);
                    painter.drawLine(p1, p2);
                }
                painter.restore();
            }
        }
    } else if (const auto* text = std::get_if<core::TextAnnotation>(&item)) {
        const core::PhysicalRect eff = core::textEffectiveBounds(*text);
        if (!eff.isEmpty() && !eff.intersected(monitor_.physicalBounds).isEmpty()) {
            const qreal tx1 = globalPhysicalToWidgetLogicalX(eff.left()) - 2.0;
            const qreal ty1 = globalPhysicalToWidgetLogicalY(eff.top()) - 2.0;
            const qreal tx2 = globalPhysicalToWidgetLogicalX(eff.right()) + 2.0;
            const qreal ty2 = globalPhysicalToWidgetLogicalY(eff.bottom()) + 2.0;
            const QRectF r(QPointF(tx1, ty1), QPointF(tx2, ty2));
            painter.setBrush(softFill);
            painter.setPen(whiteBack);
            painter.drawRoundedRect(r, 3.0, 3.0);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(crimsonDash);
            painter.drawRoundedRect(r, 3.0, 3.0);
        }
    } else if (const auto* mosaic = std::get_if<core::MosaicAnnotation>(&item);
               mosaic != nullptr && mosaic->shape == core::MosaicShape::Rect) {
        if (!mosaic->rect.isEmpty() && !mosaic->rect.intersected(monitor_.physicalBounds).isEmpty()) {
            const qreal mx1 = globalPhysicalToWidgetLogicalX(mosaic->rect.left());
            const qreal my1 = globalPhysicalToWidgetLogicalY(mosaic->rect.top());
            const qreal mx2 = globalPhysicalToWidgetLogicalX(mosaic->rect.right());
            const qreal my2 = globalPhysicalToWidgetLogicalY(mosaic->rect.bottom());
            const QRectF r(QPointF(mx1, my1), QPointF(mx2, my2));
            painter.setBrush(softFill);
            painter.setPen(whiteBack);
            painter.drawRect(r);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(crimsonDash);
            painter.drawRect(r);
        }
    }

    painter.restore();
}

void CaptureOverlayWidget::drawEraserCursor(QPainter& painter) const {
    if (!eraserCursor_.visible || globalSelection_.isEmpty()) {
        return;
    }

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QPointF center = eraserCursor_.centerLocalLogical;
    const qreal radius = std::max<qreal>(2.0, eraserCursor_.diameterLogical * 0.5);

    // Subtle translucent interior + crisp dual-contrast ring legible on pure white & pure black.
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 255, 255, 26));
    painter.drawEllipse(center, radius, radius);

    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(15, 23, 42, 210), 2.4));
    painter.drawEllipse(center, radius, radius);

    painter.setPen(QPen(QColor(255, 255, 255, 240), 1.2));
    painter.drawEllipse(center, radius, radius);

    if (eraserCursor_.diameterLogical >= 14.0) {
        painter.setPen(QPen(QColor(15, 23, 42, 200), 1.0));
        painter.setBrush(QColor(255, 255, 255, 235));
        painter.drawEllipse(center, 1.4, 1.4);
    }

    painter.restore();
}

void CaptureOverlayWidget::paintEvent(QPaintEvent* event) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);

    const QRect dirty = event->rect().intersected(rect());
    drawPhysicalRegion(
        painter, standaloneColorPickerMode_ ? frozenPixmap_ : dimmedPixmap_, dirty);

    const bool isHoverPreview =
        globalSelection_.isEmpty() && globalHoverWindow_.has_value() && !globalHoverWindow_->isEmpty();
    const core::PhysicalRect activeRect = isHoverPreview ? *globalHoverWindow_ : globalSelection_;

    if (!standaloneColorPickerMode_ && !activeRect.isEmpty() && !frozenPixmap_.isNull()) {
        const core::PhysicalRect overlap = activeRect.intersected(monitor_.physicalBounds);
        if (!overlap.isEmpty()) {
            const qreal x1 = globalPhysicalToWidgetLogicalX(overlap.left());
            const qreal y1 = globalPhysicalToWidgetLogicalY(overlap.top());
            const qreal x2 = globalPhysicalToWidgetLogicalX(overlap.right());
            const qreal y2 = globalPhysicalToWidgetLogicalY(overlap.bottom());
            const QRectF localSel(QPointF(x1, y1), QPointF(x2, y2));
            const QRect selDirty = dirty.intersected(localSel.toAlignedRect());

            // Blit crisp un-dimmed frozen base (+ Form B overlay translation + committed/preview
            // annotations for active selections) strictly clipped inside the highlighted region.
            painter.save();
            painter.setClipRect(localSel);
            drawPhysicalRegion(painter, frozenPixmap_, selDirty);
            if (!isHoverPreview) {
                if (overlayTranslationEnabled_ && !overlayTranslationPatches_.empty() &&
                    overlayPatchLayouts_.size() == overlayTranslationPatches_.size() &&
                    !overlaySelectionPhys_.isEmpty() && width() > 0 && height() > 0 &&
                    monitor_.physicalBounds.width > 0 && monitor_.physicalBounds.height > 0) {
                    const double scaleX = static_cast<double>(width()) /
                                          static_cast<double>(monitor_.physicalBounds.width);
                    const double scaleY = static_cast<double>(height()) /
                                          static_cast<double>(monitor_.physicalBounds.height);
                    const QPointF originOffset(
                        globalPhysicalToWidgetLogicalX(overlaySelectionPhys_.x),
                        globalPhysicalToWidgetLogicalY(overlaySelectionPhys_.y));
                    OverlayTranslationRenderer::renderCachedOverlayPatches(
                        painter,
                        originOffset,
                        scaleX,
                        scaleY,
                        overlayTranslationPatches_,
                        overlayPatchLayouts_,
                        selDirty);
                }
                if (!committedPixmap_.isNull()) {
                    drawPhysicalRegion(painter, committedPixmap_, selDirty);
                }
                if (previewItem_.has_value() && width() > 0 && height() > 0 &&
                    monitor_.physicalBounds.width > 0 && monitor_.physicalBounds.height > 0) {
                    const qreal invScaleX = static_cast<qreal>(width()) /
                                            static_cast<qreal>(monitor_.physicalBounds.width);
                    const qreal invScaleY = static_cast<qreal>(height()) /
                                            static_cast<qreal>(monitor_.physicalBounds.height);
                    const QImage* pixelated = nullptr;
                    if (const auto* mosaic =
                            std::get_if<core::MosaicAnnotation>(&(*previewItem_))) {
                        pixelated = mosaicCache_.getOrBuild(
                            frozenImage_, mosaic->blockSizePx, monitor_.physicalBounds.topLeft());
                    }
                    painter.save();
                    painter.scale(invScaleX, invScaleY);
                    AnnotationRenderer::renderItem(
                        painter, *previewItem_, monitor_.physicalBounds.topLeft(), pixelated);
                    painter.restore();
                }
            }
            painter.restore();

            painter.setRenderHint(QPainter::Antialiasing, false);
            painter.setBrush(Qt::NoBrush);
            if (isHoverPreview) {
                // Crisp 2px inset hover border: remains fully visible on maximized/desktop edges
                // and omits internal seams on windows straddling multiple monitors.
                const bool hasLeft = (overlap.left() == activeRect.left());
                const bool hasRight = (overlap.right() == activeRect.right());
                const bool hasTop = (overlap.top() == activeRect.top());
                const bool hasBottom = (overlap.bottom() == activeRect.bottom());

                const qreal bl = hasLeft ? std::max(1.0, x1 + 1.0) : x1;
                const qreal br = hasRight ? std::min(static_cast<qreal>(width()) - 1.0, x2 - 1.0) : x2;
                const qreal bt = hasTop ? std::max(1.0, y1 + 1.0) : y1;
                const qreal bb =
                    hasBottom ? std::min(static_cast<qreal>(height()) - 1.0, y2 - 1.0) : y2;

                QPen hoverPen(QColor(0x38, 0xBD, 0xF8), 2.0, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
                painter.setPen(hoverPen);
                if (hasTop) {
                    painter.drawLine(QPointF(bl, bt), QPointF(br, bt));
                }
                if (hasBottom) {
                    painter.drawLine(QPointF(bl, bb), QPointF(br, bb));
                }
                if (hasLeft) {
                    painter.drawLine(QPointF(bl, bt), QPointF(bl, bb));
                }
                if (hasRight) {
                    painter.drawLine(QPointF(br, bt), QPointF(br, bb));
                }
            } else {
                // Crisp selection border
                QPen borderPen(QColor(0x38, 0xBD, 0xF8), 1.5);
                borderPen.setCosmetic(true);
                painter.setPen(borderPen);
                painter.drawRect(localSel);
            }

            // 8 resize handles (confirmed selection only, hidden during hover & annotation tools)
            if (!isHoverPreview && showHandles_) {
                const int gl = globalSelection_.left();
                const int gr = globalSelection_.right();
                const int gt = globalSelection_.top();
                const int gb = globalSelection_.bottom();
                const int gmX = gl + globalSelection_.width / 2;
                const int gmY = gt + globalSelection_.height / 2;

                const std::array<core::PhysicalPoint, 8> handlePts = {{
                    {gl, gt},
                    {gmX, gt},
                    {gr, gt},
                    {gl, gmY},
                    {gr, gmY},
                    {gl, gb},
                    {gmX, gb},
                    {gr, gb},
                }};

                const QPen handlePen(QColor(0x25, 0x63, 0xEB), 1.5);
                painter.setPen(handlePen);
                painter.setBrush(Qt::white);

                const qreal half = static_cast<qreal>(kHandleSizeLogical) * 0.5;
                for (const auto& pt : handlePts) {
                    const bool onThisMonitor =
                        pt.x >= monitor_.physicalBounds.left() &&
                        pt.x <= monitor_.physicalBounds.right() &&
                        pt.y >= monitor_.physicalBounds.top() &&
                        pt.y <= monitor_.physicalBounds.bottom();
                    if (!onThisMonitor) {
                        continue;
                    }
                    const qreal hx = globalPhysicalToWidgetLogicalX(pt.x);
                    const qreal hy = globalPhysicalToWidgetLogicalY(pt.y);
                    painter.drawRect(
                        QRectF(hx - half, hy - half, kHandleSizeLogical, kHandleSizeLogical));
                }
            }

            // Live physical pixel dimension badge owned by the designated monitor.
            if (showSizeBadge_) {
                const QString labelText = QStringLiteral("%1 × %2")
                                              .arg(activeRect.width)
                                              .arg(activeRect.height);
                const QRect badgeRect = computeSizeBadgeRect(localSel, labelText);

                painter.setRenderHint(QPainter::Antialiasing, true);
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(15, 23, 42, 220));
                painter.drawRoundedRect(badgeRect, 4.0, 4.0);

                QFont badgeFont = font();
                badgeFont.setPointSize(9);
                badgeFont.setBold(true);
                painter.setFont(badgeFont);
                painter.setPen(Qt::white);
                painter.drawText(badgeRect, Qt::AlignCenter, labelText);
            }

            // Overlay-only annotation selection chrome (circular handles / dashed text frame)
            // and Eraser whole-object hover highlights. Never included in Copy/Save/Pin exports.
            if (!isHoverPreview) {
                if (!eraserHoverTargets_.empty()) {
                    painter.save();
                    painter.setClipRect(localSel);
                    for (const auto& target : eraserHoverTargets_) {
                        drawEraserHoverHighlight(painter, target);
                    }
                    painter.restore();
                }

                const std::optional<core::AnnotationItem>& chromeItem =
                    (previewItem_.has_value() && previewShowsChrome_) ? previewItem_
                                                                      : selectedChromeItem_;
                if (chromeItem.has_value()) {
                    drawAnnotationSelectionChrome(painter, *chromeItem);
                }
            }
        }
    }

    // Overlay-only live Eraser circular cursor ring (never exported).
    if (eraserCursor_.visible) {
        drawEraserCursor(painter);
    }

    // Overlay-only theme-independent fixed-light History pill badge (never exported).
    if (!historyBadgeText_.isEmpty()) {
        const QRect pillRect = computeHistoryBadgeRect(historyBadgeText_);
        if (!pillRect.isEmpty()) {
            toolbar_theme::paintRoundedSurface(painter, pillRect, toolbar_theme::kTooltipRadius);
            painter.setRenderHint(QPainter::TextAntialiasing, true);
            painter.setFont(toolbar_theme::uiFont(12, QFont::Medium));
            painter.setPen(toolbar_theme::textPrimary());
            painter.drawText(pillRect, Qt::AlignCenter, historyBadgeText_);
        }
    }

    // Overlay-only transient cursor thickness indicator (never exported).
    if (wheelIndicator_.kind != WheelThicknessIndicator::Kind::None) {
        drawWheelThicknessIndicator(painter);
    }

    // Overlay-only 11x11 pixel magnifier card painted topmost (never exported).
    if (magnifier_.visible) {
        drawMagnifier(painter);
    }

    if (!firstPaintReported_) {
        firstPaintReported_ = true;
        emit firstPaintCompleted();
    }
}

QRect CaptureOverlayWidget::computeMagnifierCardRect(const MagnifierState& state) const {
    if (!state.visible || width() <= 0 || height() <= 0) {
        return {};
    }

    int cardWidth = kMagnifierMinCardWidth;
    if (!state.hintText.isEmpty()) {
        const QFontMetrics hintFm(toolbar_theme::uiFont(10, QFont::Medium));
        cardWidth = std::max(cardWidth, hintFm.horizontalAdvance(state.hintText) + kMagnifierPad * 2 + 4);
    }

    const core::LogicalPoint cursorLocal{
        static_cast<int>(std::lround(globalPhysicalToWidgetLogicalX(state.cursorGlobalPhys.x))),
        static_cast<int>(std::lround(globalPhysicalToWidgetLogicalY(state.cursorGlobalPhys.y))),
    };
    const core::LogicalRect placed = core::computeMagnifierRect(
        cursorLocal, cardWidth, kMagnifierCardHeight, {0, 0, width(), height()});
    return QRect(placed.x, placed.y, placed.width, placed.height);
}

QRect CaptureOverlayWidget::computeMagnifierDirtyRect(const MagnifierState& state) const {
    const QRect card = computeMagnifierCardRect(state);
    if (card.isEmpty()) {
        return {};
    }
    return card.adjusted(
        -kMagnifierDirtyPad, -kMagnifierDirtyPad, kMagnifierDirtyPad, kMagnifierDirtyPad);
}

void CaptureOverlayWidget::drawMagnifier(QPainter& painter) const {
    if (!magnifier_.visible) {
        return;
    }
    const QRect cardRect = computeMagnifierCardRect(magnifier_);
    if (cardRect.isEmpty()) {
        return;
    }

    painter.save();
    toolbar_theme::paintRoundedSurface(painter, cardRect, 8.0);

    const int gridX = cardRect.left() + (cardRect.width() - kMagnifierGridSizePx) / 2;
    const int gridY = cardRect.top() + kMagnifierPad;
    const QRect gridRect(gridX, gridY, kMagnifierGridSizePx, kMagnifierGridSizePx);

    const int imgW = frozenImage_.width();
    const int imgH = frozenImage_.height();
    const bool directRgb32 =
        !frozenImage_.isNull() &&
        (frozenImage_.format() == QImage::Format_RGB32 ||
         frozenImage_.format() == QImage::Format_ARGB32 ||
         frozenImage_.format() == QImage::Format_ARGB32_Premultiplied);
    const int centerLocalX = magnifier_.cursorGlobalPhys.x - monitor_.physicalBounds.x;
    const int centerLocalY = magnifier_.cursorGlobalPhys.y - monitor_.physicalBounds.y;
    const QColor oobColor(0x1E, 0x29, 0x3B);

    // 1. Clipped nearest-neighbor 11x11 physical-pixel grid
    {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(gridRect), 4.0, 4.0);
        painter.setClipPath(clip);
        painter.setRenderHint(QPainter::Antialiasing, false);

        for (int gy = 0; gy < kMagnifierGridCells; ++gy) {
            const int py = centerLocalY + (gy - kMagnifierGridHalf);
            const QRgb* scanLine =
                (directRgb32 && py >= 0 && py < imgH)
                    ? reinterpret_cast<const QRgb*>(frozenImage_.constScanLine(py))
                    : nullptr;
            const int cellY = gridY + gy * kMagnifierCellPx;

            for (int gx = 0; gx < kMagnifierGridCells; ++gx) {
                const int px = centerLocalX + (gx - kMagnifierGridHalf);
                QColor cellColor = oobColor;
                if (px >= 0 && px < imgW && py >= 0 && py < imgH) {
                    const QRgb rgb = (scanLine != nullptr) ? scanLine[px] : frozenImage_.pixel(px, py);
                    cellColor = QColor(qRed(rgb), qGreen(rgb), qBlue(rgb));
                }
                painter.fillRect(
                    gridX + gx * kMagnifierCellPx, cellY, kMagnifierCellPx, kMagnifierCellPx, cellColor);
            }
        }

        // Subtle pixel gridlines
        painter.setPen(QPen(QColor(15, 23, 42, 34), 1.0));
        for (int i = 1; i < kMagnifierGridCells; ++i) {
            const int vx = gridX + i * kMagnifierCellPx;
            const int hy = gridY + i * kMagnifierCellPx;
            painter.drawLine(vx, gridY, vx, gridRect.bottom());
            painter.drawLine(gridX, hy, gridRect.right(), hy);
        }
        painter.restore();

        // Crisp grid outer border
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(toolbar_theme::surfaceBorder(), 1.0));
        painter.drawRoundedRect(QRectF(gridRect).adjusted(0.5, 0.5, -0.5, -0.5), 4.0, 4.0);

        // Dual-contrast center pixel (5, 5) reticle (legible over both white and black)
        const QRectF centerCell(static_cast<qreal>(gridX + kMagnifierGridHalf * kMagnifierCellPx),
                                static_cast<qreal>(gridY + kMagnifierGridHalf * kMagnifierCellPx),
                                static_cast<qreal>(kMagnifierCellPx),
                                static_cast<qreal>(kMagnifierCellPx));
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(0x0F, 0x17, 0x2A, 225), 2.2));
        painter.drawRect(centerCell.adjusted(-0.5, -0.5, 0.5, 0.5));
        painter.setPen(QPen(Qt::white, 1.2));
        painter.drawRect(centerCell.adjusted(0.6, 0.6, -0.6, -0.6));
    }

    // 2. Sampled color swatch + formatted color value
    const core::RgbaColor sampled =
        samplePixelAtGlobalPhysical(magnifier_.cursorGlobalPhys)
            .value_or(core::RgbaColor{0x1E, 0x29, 0x3B, 255U});
    const QColor swatchColor(sampled.r, sampled.g, sampled.b);
    const std::string formatted = core::formatColorForCopy(sampled, magnifier_.copyFormat);
    const QString valueText =
        QString::fromLatin1(formatted.data(), static_cast<qsizetype>(formatted.size()));

    const int contentLeft = cardRect.left() + kMagnifierPad;
    const int contentWidth = cardRect.width() - kMagnifierPad * 2;
    const int valueRowY = gridRect.bottom() + 1 + kMagnifierGridInfoGap;

    const QRect swatchRect(contentLeft, valueRowY + 1, 16, 16);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setBrush(swatchColor);
    const QColor swatchBorder = toolbar_theme::isVeryLightColor(swatchColor)
                                    ? toolbar_theme::swatchBorderLight()
                                    : toolbar_theme::surfaceBorder();
    painter.setPen(QPen(swatchBorder, 1.0));
    painter.drawRoundedRect(QRectF(swatchRect).adjusted(0.5, 0.5, -0.5, -0.5), 4.0, 4.0);

    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setFont(toolbar_theme::uiFont(11, QFont::DemiBold));
    painter.setPen(toolbar_theme::textPrimary());
    const QRect valueTextRect(swatchRect.right() + 7,
                              valueRowY,
                              std::max(1, cardRect.right() - kMagnifierPad - (swatchRect.right() + 7) + 1),
                              kMagnifierValueRowHeight);
    painter.drawText(valueTextRect, Qt::AlignVCenter | Qt::AlignLeft, valueText);

    // 3. Physical pixel coordinates (x, y)
    const int coordRowY = valueRowY + kMagnifierValueRowHeight + kMagnifierRowGap;
    const QRect coordRect(contentLeft, coordRowY, contentWidth, kMagnifierCoordRowHeight);
    painter.setFont(toolbar_theme::uiFont(10, QFont::Medium));
    painter.setPen(toolbar_theme::textMuted());
    const QString coordText = QStringLiteral("(%1, %2)")
                                  .arg(magnifier_.cursorGlobalPhys.x)
                                  .arg(magnifier_.cursorGlobalPhys.y);
    painter.drawText(coordRect, Qt::AlignVCenter | Qt::AlignLeft, coordText);

    // 4. Concise localized mode hint
    const int hintRowY = coordRowY + kMagnifierCoordRowHeight + kMagnifierRowGap;
    const QRect hintRect(contentLeft, hintRowY, contentWidth, kMagnifierHintRowHeight);
    painter.drawText(hintRect, Qt::AlignVCenter | Qt::AlignLeft, magnifier_.hintText);

    painter.restore();
}

void CaptureOverlayWidget::drawWheelThicknessIndicator(QPainter& painter) const {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QPointF center = wheelIndicator_.anchorLocalLogical;
    const QColor accent = wheelIndicator_.accentColor.isValid()
                              ? wheelIndicator_.accentColor
                              : toolbar_theme::checkedBorder();

    if (wheelIndicator_.kind == WheelThicknessIndicator::Kind::StrokeRing) {
        const qreal diameter = std::max<qreal>(1.0, wheelIndicator_.visualExtentLogical);
        const qreal radius = diameter * 0.5;
        if (diameter <= 4.0) {
            // Tiny widths (1-4 px): filled center dot + crisp white outer halo for visibility.
            painter.setPen(QPen(QColor(255, 255, 255, 235), 1.5));
            painter.setBrush(accent);
            painter.drawEllipse(center, std::max<qreal>(1.5, radius), std::max<qreal>(1.5, radius));
        } else {
            // Dual-contrast halo ring so light, dark, and colorful strokes stay legible everywhere.
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(255, 255, 255, 220), 2.8));
            painter.drawEllipse(center, radius, radius);
            painter.setPen(QPen(accent, 1.4));
            painter.drawEllipse(center, radius, radius);
        }
    } else if (wheelIndicator_.kind == WheelThicknessIndicator::Kind::MosaicBlock) {
        const qreal side = std::max<qreal>(4.0, wheelIndicator_.visualExtentLogical);
        const QRectF sq(center.x() - side * 0.5, center.y() - side * 0.5, side, side);
        const qreal half = side * 0.5;
        // Subtle 2x2 mosaic block checker preview
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(15, 23, 42, 85));
        painter.drawRect(QRectF(sq.left(), sq.top(), half, half));
        painter.drawRect(QRectF(sq.left() + half, sq.top() + half, half, half));
        painter.setBrush(QColor(255, 255, 255, 115));
        painter.drawRect(QRectF(sq.left() + half, sq.top(), half, half));
        painter.drawRect(QRectF(sq.left(), sq.top() + half, half, half));

        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(255, 255, 255, 225), 2.2));
        painter.drawRect(sq);
        painter.setPen(QPen(toolbar_theme::checkedBorder(), 1.1));
        painter.drawRect(sq);
    }

    const QRect pillRect = computeWheelIndicatorPillRect(wheelIndicator_);
    if (!pillRect.isEmpty()) {
        toolbar_theme::paintRoundedSurface(painter, pillRect, 7.0);
        painter.setRenderHint(QPainter::TextAntialiasing, true);
        painter.setFont(toolbar_theme::uiFont(11, QFont::DemiBold));
        painter.setPen(toolbar_theme::textPrimary());
        painter.drawText(pillRect, Qt::AlignCenter, wheelIndicator_.labelText);
    }

    painter.restore();
}

void CaptureOverlayWidget::mousePressEvent(QMouseEvent* event) {
    emit pointerPressed(localEventToGlobalPhysical(event->position()),
                        handleHitRadiusPhysical(),
                        event->button());
    event->accept();
}

void CaptureOverlayWidget::mouseMoveEvent(QMouseEvent* event) {
    emit pointerMoved(localEventToGlobalPhysical(event->position()));
    event->accept();
}

void CaptureOverlayWidget::mouseReleaseEvent(QMouseEvent* event) {
    emit pointerReleased(localEventToGlobalPhysical(event->position()), event->button());
    event->accept();
}

void CaptureOverlayWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    emit pointerDoubleClicked(localEventToGlobalPhysical(event->position()), event->button());
    event->accept();
}

void CaptureOverlayWidget::leaveEvent(QEvent* event) {
    if ((QApplication::mouseButtons() & Qt::LeftButton) == 0) {
        clearEraserCursorVisual();
        clearMagnifier();
    }
    emit pointerLeft(this);
    QWidget::leaveEvent(event);
}

void CaptureOverlayWidget::wheelEvent(QWheelEvent* event) {
    if (event == nullptr) {
        return;
    }
    const int deltaY = event->angleDelta().y();
    if (deltaY == 0) {
        event->ignore();
        return;
    }
    bool handled = false;
    const QPointF localPos = event->position();
    emit wheelScrolled(this, localEventToGlobalPhysical(localPos), localPos, deltaY, &handled);
    if (handled) {
        event->accept();
    } else {
        event->ignore();
    }
}

} // namespace aidiediepaste::ui
