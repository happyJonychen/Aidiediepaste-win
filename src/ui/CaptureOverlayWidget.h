#pragma once

#include "core/annotation/AnnotationDocument.h"
#include "core/annotation/AnnotationTypes.h"
#include "core/capture/CaptureSession.h"
#include "core/capture/GeometryTypes.h"
#include "ui/MosaicCache.h"

#include <QColor>
#include <QImage>
#include <QPixmap>
#include <QPointer>
#include <QRect>
#include <QWidget>

#include <cstdint>
#include <optional>

class QScreen;

namespace aidiediepaste::ui {

class InlineTextEditor;

// Borderless topmost overlay bound to one physical monitor (QScreen).
// Caches frozen + pre-dimmed screen pixmaps, lazily caches committed annotations and
// pixelated mosaic images ONLY when this monitor intersects the active selection.
class CaptureOverlayWidget final : public QWidget {
    Q_OBJECT

public:
    CaptureOverlayWidget(core::MonitorDescriptor monitor,
                         const QImage& capturedImage,
                         QScreen* targetScreen,
                         QWidget* parent = nullptr);
    ~CaptureOverlayWidget() override;

    [[nodiscard]] const core::MonitorDescriptor& monitor() const noexcept { return monitor_; }
    [[nodiscard]] int handleHitRadiusPhysical() const noexcept;

    void setSelectionVisual(core::PhysicalRect globalSelection, bool showHandles);
    void setHoverHandle(core::ResizeHandle handle);
    void setToolCursor(core::AnnotationTool tool, bool insideSelection);

    // Non-destructive annotation rendering & minimal dirty-rect preview
    void syncCommittedAnnotations(const core::AnnotationDocument& document);
    void setPreviewAnnotation(std::optional<core::AnnotationItem> previewItem);

    // Inline plain-text editing
    void beginInlineText(core::PhysicalPoint globalClickPos,
                         const QColor& textColor,
                         int fontLogicalPixelSize);
    void updateInlineTextStyle(const QColor& textColor, int fontLogicalPixelSize);
    [[nodiscard]] std::optional<core::TextAnnotation> takeCommittedInlineText();
    void cancelInlineText();
    [[nodiscard]] bool hasInlineTextEditor() const noexcept;
    [[nodiscard]] bool isInlineTextWidget(const QObject* obj) const noexcept;

    void releaseBuffers();

signals:
    void pointerPressed(core::PhysicalPoint fallbackPhysicalPos,
                        int handleRadiusPx,
                        Qt::MouseButton button);
    void pointerMoved(core::PhysicalPoint fallbackPhysicalPos);
    void pointerReleased(core::PhysicalPoint fallbackPhysicalPos, Qt::MouseButton button);
    void pointerDoubleClicked(core::PhysicalPoint fallbackPhysicalPos, Qt::MouseButton button);
    void inlineTextCommitRequested();
    void inlineTextCancelRequested();
    void firstPaintCompleted();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    [[nodiscard]] QRect computeSelectionDirtyRect(core::PhysicalRect globalSelection) const;
    [[nodiscard]] QRect computeAnnotationDirtyRect(
        const std::optional<core::AnnotationItem>& item) const;
    [[nodiscard]] QRect computeSizeBadgeRect(const QRectF& localLogicalSel,
                                             const QString& labelText) const;
    [[nodiscard]] core::PhysicalPoint localEventToGlobalPhysical(const QPointF& localPos) const;
    void drawPhysicalRegion(QPainter& painter,
                            const QPixmap& source,
                            const QRect& dirtyLogical) const;

    core::MonitorDescriptor monitor_;
    QImage frozenImage_; // Untouched physical pixels (used lazily by MosaicCache if Mosaic is drawn)
    QPixmap frozenPixmap_;
    QPixmap dimmedPixmap_;

    // Lazy committed annotation layer + mosaic cache (allocated only if intersecting selection)
    QPixmap committedPixmap_;
    std::uint64_t committedRevision_ = 0;
    MosaicCache mosaicCache_;
    std::optional<core::AnnotationItem> previewItem_;

    QPointer<InlineTextEditor> inlineTextEditor_;

    core::PhysicalRect globalSelection_;
    bool showHandles_ = false;
    bool firstPaintReported_ = false;
};

} // namespace aidiediepaste::ui
