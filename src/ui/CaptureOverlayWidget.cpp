#include "ui/CaptureOverlayWidget.h"

#include "ui/AnnotationRenderer.h"
#include "ui/InlineTextEditor.h"

#include <QFont>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QScreen>
#include <QWindow>

#include <algorithm>
#include <array>
#include <cmath>

namespace aidiediepaste::ui {
namespace {

constexpr int kHandleSizeLogical = 8;
constexpr int kHandleHitRadiusLogical = 7;
constexpr int kBadgePaddingX = 8;
constexpr int kBadgePaddingY = 4;
constexpr int kBadgeOffsetY = 6;
constexpr int kDirtyMarginLogical = 18;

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

} // namespace

CaptureOverlayWidget::CaptureOverlayWidget(core::MonitorDescriptor monitor,
                                           const QImage& capturedImage,
                                           QScreen* targetScreen,
                                           QWidget* parent)
    : QWidget(parent),
      monitor_(std::move(monitor)),
      frozenImage_(capturedImage) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAutoFillBackground(false);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::CrossCursor);

    // Keep pixmaps in raw physical coordinates (dpr = 1.0) and map explicitly in paintEvent
    // so fractional DPI (125% / 150% / 175%) stays 1:1 sharp without crop or blur.
    frozenPixmap_ = QPixmap::fromImage(frozenImage_);
    frozenPixmap_.setDevicePixelRatio(1.0);
    dimmedPixmap_ = buildDimmedPixmap(frozenPixmap_);
    dimmedPixmap_.setDevicePixelRatio(1.0);

    const QRect targetGeom(monitor_.logicalBounds.x,
                           monitor_.logicalBounds.y,
                           monitor_.logicalBounds.width,
                           monitor_.logicalBounds.height);
    setGeometry(targetGeom);

    if (targetScreen != nullptr) {
        winId();
        if (QWindow* handle = windowHandle()) {
            handle->setScreen(targetScreen);
        }
        setGeometry(targetScreen->geometry());
    }
}

CaptureOverlayWidget::~CaptureOverlayWidget() {
    releaseBuffers();
}

int CaptureOverlayWidget::handleHitRadiusPhysical() const noexcept {
    const double dpr = std::max(1.0, monitor_.devicePixelRatio);
    return std::max(6, static_cast<int>(std::lround(kHandleHitRadiusLogical * dpr)));
}

void CaptureOverlayWidget::setSelectionVisual(core::PhysicalRect globalSelection,
                                              bool showHandles) {
    if (globalSelection_ == globalSelection && showHandles_ == showHandles) {
        return;
    }

    const QRect oldDirty = computeSelectionDirtyRect(globalSelection_);
    globalSelection_ = globalSelection;
    showHandles_ = showHandles;
    const QRect newDirty = computeSelectionDirtyRect(globalSelection_);

    // Release lazy caches immediately if selection no longer touches this monitor.
    if (globalSelection_.intersected(monitor_.physicalBounds).isEmpty()) {
        committedPixmap_ = QPixmap();
        committedRevision_ = 0;
        mosaicCache_.clear();
    }

    const QRect combined = oldDirty.united(newDirty).intersected(rect());
    if (!combined.isEmpty()) {
        update(combined);
    }
}

void CaptureOverlayWidget::setHoverHandle(core::ResizeHandle handle) {
    const Qt::CursorShape desired = cursorForHandle(handle);
    if (cursor().shape() != desired) {
        setCursor(desired);
    }
}

void CaptureOverlayWidget::setToolCursor(core::AnnotationTool tool, bool insideSelection) {
    Qt::CursorShape desired = Qt::ArrowCursor;
    if (insideSelection) {
        desired = (tool == core::AnnotationTool::Text) ? Qt::IBeamCursor : Qt::CrossCursor;
    } else if (tool == core::AnnotationTool::None) {
        desired = Qt::CrossCursor;
    }
    if (cursor().shape() != desired) {
        setCursor(desired);
    }
}

void CaptureOverlayWidget::syncCommittedAnnotations(const core::AnnotationDocument& document) {
    const core::PhysicalRect overlap = globalSelection_.intersected(monitor_.physicalBounds);

    // Multi-monitor memory hygiene: do not allocate committedLayer_ on monitors outside selection.
    if (document.empty() || overlap.isEmpty()) {
        const bool hadLayer = !committedPixmap_.isNull();
        committedPixmap_ = QPixmap();
        committedRevision_ = document.revision();
        if (document.empty()) {
            mosaicCache_.clear();
        }
        if (hadLayer) {
            const QRect dirty = computeSelectionDirtyRect(globalSelection_).intersected(rect());
            if (!dirty.isEmpty()) {
                update(dirty);
            }
        }
        return;
    }

    if (committedRevision_ == document.revision() && !committedPixmap_.isNull()) {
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
        AnnotationRenderer::renderDocument(
            painter, document, monitor_.physicalBounds.topLeft(), mosaicCache_, frozenImage_);
    }

    committedPixmap_ = QPixmap::fromImage(layer);
    committedPixmap_.setDevicePixelRatio(1.0);
    committedRevision_ = document.revision();

    const QRect dirty = computeSelectionDirtyRect(globalSelection_).intersected(rect());
    if (!dirty.isEmpty()) {
        update(dirty);
    }
}

void CaptureOverlayWidget::setPreviewAnnotation(std::optional<core::AnnotationItem> previewItem) {
    const QRect oldDirty = computeAnnotationDirtyRect(previewItem_);
    previewItem_ = std::move(previewItem);
    const QRect newDirty = computeAnnotationDirtyRect(previewItem_);

    const QRect combined = oldDirty.united(newDirty).intersected(rect());
    if (!combined.isEmpty()) {
        update(combined);
    }
}

void CaptureOverlayWidget::beginInlineText(core::PhysicalPoint globalClickPos,
                                           const QColor& textColor,
                                           int fontLogicalPixelSize) {
    cancelInlineText();

    const core::PhysicalRect overlap = globalSelection_.intersected(monitor_.physicalBounds);
    if (overlap.isEmpty()) {
        return;
    }

    const int clickX =
        static_cast<int>(std::lround(monitor_.globalPhysicalToLocalLogicalX(globalClickPos.x)));
    const int clickY =
        static_cast<int>(std::lround(monitor_.globalPhysicalToLocalLogicalY(globalClickPos.y)));

    const int selX1 =
        static_cast<int>(std::floor(monitor_.globalPhysicalToLocalLogicalX(overlap.left())));
    const int selY1 =
        static_cast<int>(std::floor(monitor_.globalPhysicalToLocalLogicalY(overlap.top())));
    const int selX2 =
        static_cast<int>(std::ceil(monitor_.globalPhysicalToLocalLogicalX(overlap.right())));
    const int selY2 =
        static_cast<int>(std::ceil(monitor_.globalPhysicalToLocalLogicalY(overlap.bottom())));
    const QRect maxBounds(selX1, selY1, std::max(48, selX2 - selX1), std::max(24, selY2 - selY1));

    inlineTextEditor_ = new InlineTextEditor(
        QPoint(clickX, clickY), maxBounds, textColor, fontLogicalPixelSize, this);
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
    inlineTextEditor_->setFocus(Qt::MouseFocusReason);
}

void CaptureOverlayWidget::updateInlineTextStyle(const QColor& textColor,
                                                 int fontLogicalPixelSize) {
    if (inlineTextEditor_) {
        inlineTextEditor_->applyStyle(textColor, fontLogicalPixelSize);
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

    inlineTextEditor_->hide();
    inlineTextEditor_->deleteLater();
    inlineTextEditor_.clear();

    // Restore focus cleanly to overlay after editor closes.
    setFocus(Qt::OtherFocusReason);

    if (text.trimmed().isEmpty()) {
        return std::nullopt;
    }

    const qreal scaleY = height() > 0
        ? static_cast<qreal>(monitor_.physicalBounds.height) / static_cast<qreal>(height())
        : monitor_.devicePixelRatio;
    const int physicalFontPx = std::max(8, static_cast<int>(std::lround(logicalFontPx * scaleY)));

    const core::PhysicalPoint anchorPhys = monitor_.localLogicalToGlobalPhysical(
        static_cast<double>(originLogical.x()), static_cast<double>(originLogical.y()));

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

bool CaptureOverlayWidget::hasInlineTextEditor() const noexcept {
    return !inlineTextEditor_.isNull();
}

bool CaptureOverlayWidget::isInlineTextWidget(const QObject* obj) const noexcept {
    if (!inlineTextEditor_ || obj == nullptr) {
        return false;
    }
    return obj == inlineTextEditor_.data() || obj == inlineTextEditor_->viewport();
}

void CaptureOverlayWidget::releaseBuffers() {
    cancelInlineText();
    previewItem_.reset();
    committedPixmap_ = QPixmap();
    committedRevision_ = 0;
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

QRect CaptureOverlayWidget::computeSelectionDirtyRect(
    core::PhysicalRect globalSelection) const {
    if (globalSelection.isEmpty()) {
        return {};
    }

    const core::PhysicalRect overlap = globalSelection.intersected(monitor_.physicalBounds);
    if (overlap.isEmpty()) {
        return {};
    }

    const qreal x1 = monitor_.globalPhysicalToLocalLogicalX(overlap.left());
    const qreal y1 = monitor_.globalPhysicalToLocalLogicalY(overlap.top());
    const qreal x2 = monitor_.globalPhysicalToLocalLogicalX(overlap.right());
    const qreal y2 = monitor_.globalPhysicalToLocalLogicalY(overlap.bottom());
    const QRectF localSel(QPointF(x1, y1), QPointF(x2, y2));

    QRect dirty = localSel.toAlignedRect().adjusted(
        -kDirtyMarginLogical, -kDirtyMarginLogical, kDirtyMarginLogical, kDirtyMarginLogical);

    const QString labelText =
        QStringLiteral("%1 × %2").arg(globalSelection.width).arg(globalSelection.height);
    const QRect badgeRect = computeSizeBadgeRect(localSel, labelText).adjusted(-4, -4, 4, 4);
    return dirty.united(badgeRect);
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

    const qreal x1 = monitor_.globalPhysicalToLocalLogicalX(overlap.left());
    const qreal y1 = monitor_.globalPhysicalToLocalLogicalY(overlap.top());
    const qreal x2 = monitor_.globalPhysicalToLocalLogicalX(overlap.right());
    const qreal y2 = monitor_.globalPhysicalToLocalLogicalY(overlap.bottom());
    return QRectF(QPointF(x1, y1), QPointF(x2, y2)).toAlignedRect().adjusted(-4, -4, 4, 4);
}

core::PhysicalPoint CaptureOverlayWidget::localEventToGlobalPhysical(
    const QPointF& localPos) const {
    return monitor_.localLogicalToGlobalPhysical(localPos.x(), localPos.y());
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

void CaptureOverlayWidget::paintEvent(QPaintEvent* event) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);

    const QRect dirty = event->rect().intersected(rect());
    drawPhysicalRegion(painter, dimmedPixmap_, dirty);

    if (!globalSelection_.isEmpty() && !frozenPixmap_.isNull()) {
        const core::PhysicalRect overlap =
            globalSelection_.intersected(monitor_.physicalBounds);
        if (!overlap.isEmpty()) {
            const qreal x1 = monitor_.globalPhysicalToLocalLogicalX(overlap.left());
            const qreal y1 = monitor_.globalPhysicalToLocalLogicalY(overlap.top());
            const qreal x2 = monitor_.globalPhysicalToLocalLogicalX(overlap.right());
            const qreal y2 = monitor_.globalPhysicalToLocalLogicalY(overlap.bottom());
            const QRectF localSel(QPointF(x1, y1), QPointF(x2, y2));
            const QRect selDirty = dirty.intersected(localSel.toAlignedRect());

            // Blit crisp un-dimmed frozen base + cached committed annotations + active preview
            // strictly clipped inside the selected region.
            painter.save();
            painter.setClipRect(localSel);
            drawPhysicalRegion(painter, frozenPixmap_, selDirty);
            if (!committedPixmap_.isNull()) {
                drawPhysicalRegion(painter, committedPixmap_, selDirty);
            }
            if (previewItem_.has_value() && width() > 0 && height() > 0 &&
                monitor_.physicalBounds.width > 0 && monitor_.physicalBounds.height > 0) {
                const qreal invScaleX =
                    static_cast<qreal>(width()) / static_cast<qreal>(monitor_.physicalBounds.width);
                const qreal invScaleY = static_cast<qreal>(height()) /
                                        static_cast<qreal>(monitor_.physicalBounds.height);
                const QImage* pixelated = nullptr;
                if (const auto* mosaic = std::get_if<core::MosaicAnnotation>(&(*previewItem_))) {
                    pixelated = mosaicCache_.getOrBuild(
                        frozenImage_, mosaic->blockSizePx, monitor_.physicalBounds.topLeft());
                }
                painter.save();
                painter.scale(invScaleX, invScaleY);
                AnnotationRenderer::renderItem(
                    painter, *previewItem_, monitor_.physicalBounds.topLeft(), pixelated);
                painter.restore();
            }
            painter.restore();

            // Crisp selection border
            painter.setRenderHint(QPainter::Antialiasing, false);
            QPen borderPen(QColor(0x38, 0xBD, 0xF8), 1.5);
            borderPen.setCosmetic(true);
            painter.setPen(borderPen);
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(localSel);

            // 8 resize handles (hidden while an annotation tool is active)
            if (showHandles_) {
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
                    const qreal hx = monitor_.globalPhysicalToLocalLogicalX(pt.x);
                    const qreal hy = monitor_.globalPhysicalToLocalLogicalY(pt.y);
                    painter.drawRect(
                        QRectF(hx - half, hy - half, kHandleSizeLogical, kHandleSizeLogical));
                }
            }

            // Live physical pixel dimension badge on the monitor showing selection's top-left
            const bool ownsTopLeft =
                overlap.left() == globalSelection_.left() &&
                overlap.top() == globalSelection_.top();
            if (ownsTopLeft) {
                const QString labelText = QStringLiteral("%1 × %2")
                                              .arg(globalSelection_.width)
                                              .arg(globalSelection_.height);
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
        }
    }

    if (!firstPaintReported_) {
        firstPaintReported_ = true;
        emit firstPaintCompleted();
    }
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

} // namespace aidiediepaste::ui
