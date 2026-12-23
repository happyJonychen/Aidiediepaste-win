#pragma once

#include "core/annotation/AnnotationDocument.h"
#include "core/annotation/AnnotationEditing.h"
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

#include <cstddef>
#include <cstdint>
#include <optional>

class QScreen;
class QShowEvent;

namespace aidiediepaste::platform {
class IPinWindowHelper;
}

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
                         platform::IPinWindowHelper* windowHelper = nullptr,
                         QWidget* parent = nullptr);
    ~CaptureOverlayWidget() override;

    // Enforces exact Win32 physical monitor bounds and topmost/tool-window styles
    // (verifying via GetWindowRect and retrying once if a DPI transition shifted the HWND).
    void enforceExactPhysicalBounds();

    [[nodiscard]] const core::MonitorDescriptor& monitor() const noexcept { return monitor_; }
    [[nodiscard]] int handleHitRadiusPhysical() const noexcept;
    [[nodiscard]] int physicalFontSizeToLogical(int physicalFontPx) const noexcept;
    [[nodiscard]] int physicalWidthToLogical(int physicalWidthPx) const noexcept;

    void setSelectionVisual(core::PhysicalRect globalSelection,
                            bool showHandles,
                            std::optional<core::PhysicalRect> globalHoverWindow = std::nullopt,
                            bool showSizeBadge = false);
    void setCapturedImage(const QImage& capturedImage);
    void setHistoryBadgeText(const QString& text);
    void setHoverHandle(core::ResizeHandle handle);
    void setAnnotationEditCursor(core::AnnotationHandle handle);
    void setToolCursor(core::AnnotationTool tool, bool insideSelection);

    // Non-destructive annotation rendering, hidden-index drag cache, & overlay-only selection chrome
    void syncCommittedAnnotations(const core::AnnotationDocument& document,
                                  std::optional<std::size_t> hiddenIndex = std::nullopt);
    void setPreviewAnnotation(std::optional<core::AnnotationItem> previewItem,
                              bool showSelectionChrome = false);
    void setSelectedAnnotationChrome(std::optional<core::AnnotationItem> selectedItem);

    // Inline plain-text editing
    void beginInlineText(core::PhysicalPoint globalClickPos,
                         const QColor& textColor,
                         int fontLogicalPixelSize,
                         core::TextFormatStyle textFormat = {},
                         const QString& initialText = QString(),
                         int initialWrapWidthLogical = 0);
    void updateInlineTextStyle(const QColor& textColor,
                               int fontLogicalPixelSize,
                               core::TextFormatStyle textFormat);
    void focusInlineTextEditor();
    [[nodiscard]] std::optional<core::TextAnnotation> takeCommittedInlineText();
    void cancelInlineText();
    [[nodiscard]] bool hasInlineTextEditor() const noexcept;
    [[nodiscard]] bool inlineTextHasFocus() const noexcept;
    [[nodiscard]] bool isInlineTextWidget(const QObject* obj) const noexcept;
    [[nodiscard]] InlineTextEditor* inlineTextEditor() const noexcept;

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
    void showEvent(QShowEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    [[nodiscard]] double globalPhysicalToWidgetLogicalX(int globalPhysicalX) const noexcept;
    [[nodiscard]] double globalPhysicalToWidgetLogicalY(int globalPhysicalY) const noexcept;
    [[nodiscard]] QRect computeSelectionDirtyRect(core::PhysicalRect globalSelection,
                                                  bool includeBadge) const;
    [[nodiscard]] QRect computeAnnotationDirtyRect(
        const std::optional<core::AnnotationItem>& item) const;
    [[nodiscard]] QRect computeSizeBadgeRect(const QRectF& localLogicalSel,
                                             const QString& labelText) const;
    [[nodiscard]] QRect computeHistoryBadgeRect(const QString& text) const;
    [[nodiscard]] core::PhysicalPoint localEventToGlobalPhysical(const QPointF& localPos) const;
    void drawPhysicalRegion(QPainter& painter,
                            const QPixmap& source,
                            const QRect& dirtyLogical) const;
    void drawAnnotationSelectionChrome(QPainter& painter, const core::AnnotationItem& item) const;

    core::MonitorDescriptor monitor_;
    platform::IPinWindowHelper* windowHelper_ = nullptr;
    bool applyingPhysicalGeometry_ = false;
    QImage frozenImage_; // Untouched physical pixels (used lazily by MosaicCache if Mosaic is drawn)
    QPixmap frozenPixmap_;
    QPixmap dimmedPixmap_;

    // Lazy committed annotation layer + mosaic cache (allocated only if intersecting selection)
    QPixmap committedPixmap_;
    std::uint64_t committedRevision_ = 0;
    std::optional<std::size_t> committedHiddenIndex_;
    MosaicCache mosaicCache_;
    std::optional<core::AnnotationItem> previewItem_;
    bool previewShowsChrome_ = false;
    std::optional<core::AnnotationItem> selectedChromeItem_;

    QPointer<InlineTextEditor> inlineTextEditor_;

    core::PhysicalRect globalSelection_;
    std::optional<core::PhysicalRect> globalHoverWindow_;
    bool showHandles_ = false;
    bool showSizeBadge_ = false;
    QString historyBadgeText_;
    bool firstPaintReported_ = false;
};

} // namespace aidiediepaste::ui
