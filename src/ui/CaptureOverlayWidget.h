#pragma once

#include "core/annotation/AnnotationDocument.h"
#include "core/annotation/AnnotationEditing.h"
#include "core/annotation/AnnotationTypes.h"
#include "core/annotation/ColorUtils.h"
#include "core/capture/CaptureSession.h"
#include "core/capture/GeometryTypes.h"
#include "ui/MosaicCache.h"
#include "ui/OverlayTranslationRenderer.h"

#include <QColor>
#include <QImage>
#include <QPixmap>
#include <QPointF>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

class QScreen;
class QShowEvent;
class QWheelEvent;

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
    [[nodiscard]] QPointF globalPhysicalToLocalLogicalPoint(
        core::PhysicalPoint globalPhys) const noexcept;

    void setSelectionVisual(core::PhysicalRect globalSelection,
                            bool showHandles,
                            std::optional<core::PhysicalRect> globalHoverWindow = std::nullopt,
                            bool showSizeBadge = false);
    void setCapturedImage(const QImage& capturedImage);
    void setHistoryBadgeText(const QString& text);
    void setHoverHandle(core::ResizeHandle handle);
    void setAnnotationEditCursor(core::AnnotationHandle handle);
    void setToolCursor(core::AnnotationTool tool, bool insideSelection);

    // Non-destructive annotation rendering, hidden-index drag cache, & overlay-only selection chrome.
    // Optional dirtyGlobalPhys updates only the touched physical rectangle in-place on
    // committedPixmap_ (+4 px AA padding) for 60-120+ FPS live eraser responsiveness on 4K displays.
    void syncCommittedAnnotations(
        const core::AnnotationDocument& document,
        std::optional<std::size_t> hiddenIndex = std::nullopt,
        std::optional<core::PhysicalRect> dirtyGlobalPhys = std::nullopt);
    void setPreviewAnnotation(std::optional<core::AnnotationItem> previewItem,
                              bool showSelectionChrome = false);
    // Incremental live freehand Brush append: updates preview in place and invalidates only
    // the 0-indexed [n-3, n-2, n-1] Bezier tail dirty rect for 120+ FPS 4K responsiveness.
    void appendPreviewBrushPoint(core::PhysicalPoint pt);
    void setSelectedAnnotationChrome(std::optional<core::AnnotationItem> selectedItem);

    // Overlay-only live Eraser cursor ring & whole-object hover highlights (never exported).
    void setEraserCursorVisual(bool visible, QPointF centerLocalLogical, qreal diameterLogical);
    void clearEraserCursorVisual();
    void setEraserHoverTargets(std::vector<core::AnnotationItem> targets);
    void clearEraserHoverTargets();

    // Non-destructive Form B in-image overlay translation patches rendered beneath annotations.
    void setOverlayTranslationPatches(core::PhysicalRect selectionPhys,
                                      std::vector<OverlayTranslatedPatch> patches,
                                      bool enabled);
    void setOverlayTranslationEnabled(bool enabled);
    void clearOverlayTranslation();

    // Lightweight overlay-only transient cursor thickness indicator (auto-hides after ~700 ms).
    struct WheelThicknessIndicator {
        enum class Kind {
            None,
            StrokeRing,
            MosaicBlock,
            TextSize,
            EraserSize,
        };
        Kind kind = Kind::None;
        QPointF anchorLocalLogical;
        qreal visualExtentLogical = 0.0; // Exact logical diameter (ring) or side (block)
        QColor accentColor;
        QString labelText;
    };
    void showWheelThicknessIndicator(const WheelThicknessIndicator& indicator);
    void clearWheelThicknessIndicator();

    // Shared overlay-only 11x11 physical-pixel magnifier (never exported).
    struct MagnifierState {
        bool visible = false;
        core::PhysicalPoint cursorGlobalPhys{};
        core::ColorCopyFormat copyFormat = core::ColorCopyFormat::Hex;
        QString hintText;

        [[nodiscard]] bool operator==(const MagnifierState&) const = default;
    };
    void setMagnifierState(const MagnifierState& state);
    void clearMagnifier();
    [[nodiscard]] bool hasMagnifier() const noexcept { return magnifier_.visible; }
    void setStandaloneColorPickerMode(bool enabled);
    [[nodiscard]] std::optional<core::RgbaColor> samplePixelAtGlobalPhysical(
        core::PhysicalPoint globalPhys) const noexcept;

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
    void setInlineTextMouseTransparent(bool transparent);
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
    void pointerLeft(CaptureOverlayWidget* sourceOverlay);
    void wheelScrolled(CaptureOverlayWidget* sourceOverlay,
                       core::PhysicalPoint fallbackPhysicalPos,
                       QPointF localLogicalPos,
                       int angleDeltaY,
                       bool* handled);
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
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    struct EraserCursorVisual {
        bool visible = false;
        QPointF centerLocalLogical;
        qreal diameterLogical = static_cast<qreal>(core::kDefaultEraserDiameterPx);
    };

    [[nodiscard]] double globalPhysicalToWidgetLogicalX(int globalPhysicalX) const noexcept;
    [[nodiscard]] double globalPhysicalToWidgetLogicalY(int globalPhysicalY) const noexcept;
    [[nodiscard]] QRect physicalRectToWidgetLogicalDirty(core::PhysicalRect globalPhys,
                                                         int logicalPad = 4) const;
    [[nodiscard]] QRect computeSelectionDirtyRect(core::PhysicalRect globalSelection,
                                                  bool includeBadge) const;
    [[nodiscard]] QRect computeAnnotationDirtyRect(
        const std::optional<core::AnnotationItem>& item) const;
    [[nodiscard]] QRect computeEraserCursorDirtyRect(const EraserCursorVisual& visual) const;
    [[nodiscard]] QRect computeSizeBadgeRect(const QRectF& localLogicalSel,
                                             const QString& labelText) const;
    [[nodiscard]] QRect computeHistoryBadgeRect(const QString& text) const;
    [[nodiscard]] QRect computeWheelIndicatorPillRect(
        const WheelThicknessIndicator& indicator) const;
    [[nodiscard]] QRect computeWheelIndicatorDirtyRect(
        const WheelThicknessIndicator& indicator) const;
    [[nodiscard]] QRect computeMagnifierCardRect(const MagnifierState& state) const;
    [[nodiscard]] QRect computeMagnifierDirtyRect(const MagnifierState& state) const;
    [[nodiscard]] core::PhysicalPoint localEventToGlobalPhysical(const QPointF& localPos) const;
    void drawPhysicalRegion(QPainter& painter,
                            const QPixmap& source,
                            const QRect& dirtyLogical) const;
    void drawAnnotationSelectionChrome(QPainter& painter, const core::AnnotationItem& item) const;
    void drawEraserHoverHighlight(QPainter& painter, const core::AnnotationItem& item) const;
    void drawEraserCursor(QPainter& painter) const;
    void drawWheelThicknessIndicator(QPainter& painter) const;
    void drawMagnifier(QPainter& painter) const;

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
    EraserCursorVisual eraserCursor_;
    std::vector<core::AnnotationItem> eraserHoverTargets_;

    core::PhysicalRect overlaySelectionPhys_;
    std::vector<OverlayTranslatedPatch> overlayTranslationPatches_;
    std::vector<OverlayTranslationRenderer::PatchLayout> overlayPatchLayouts_;
    bool overlayTranslationEnabled_ = false;

    QPointer<InlineTextEditor> inlineTextEditor_;

    core::PhysicalRect globalSelection_;
    std::optional<core::PhysicalRect> globalHoverWindow_;
    bool showHandles_ = false;
    bool showSizeBadge_ = false;
    QString historyBadgeText_;
    WheelThicknessIndicator wheelIndicator_;
    QTimer wheelIndicatorTimer_;
    MagnifierState magnifier_;
    bool standaloneColorPickerMode_ = false;
    bool firstPaintReported_ = false;
};

} // namespace aidiediepaste::ui
