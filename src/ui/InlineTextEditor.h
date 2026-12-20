#pragma once

#include "core/annotation/AnnotationTypes.h"

#include <QColor>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QWidget>

class QPlainTextEdit;

namespace aidiediepaste::ui {

// Frameless resizable, auto-expanding inline plain-text box hosted directly on CaptureOverlayWidget.
// Wraps an internal QPlainTextEdit inside a crisp #2563EB chrome frame with draggable handles so
// long/multiline text wraps cleanly and expands vertically with zero silent scroll-off while
// preserving CJK IME composition (never auto-commits on focusOutEvent).
class InlineTextEditor final : public QWidget {
    Q_OBJECT

public:
    InlineTextEditor(const QPoint& topLeftLogical,
                     const QRect& selectionBoundsLogical,
                     const QRect& monitorBoundsLogical,
                     const QColor& textColor,
                     int fontLogicalPixelSize,
                     core::TextFormatStyle textFormat,
                     QWidget* parent,
                     const QString& initialText = QString(),
                     int initialWrapWidthLogical = 0);

    void applyStyle(const QColor& textColor,
                    int fontLogicalPixelSize,
                    core::TextFormatStyle textFormat);

    void focusEditor(Qt::FocusReason reason = Qt::OtherFocusReason);

    [[nodiscard]] QString toPlainText() const;
    [[nodiscard]] QColor textColor() const noexcept { return textColor_; }
    [[nodiscard]] int fontLogicalPixelSize() const noexcept { return fontLogicalPixelSize_; }
    [[nodiscard]] core::TextFormatStyle textFormat() const noexcept { return textFormat_; }
    [[nodiscard]] QPoint textOriginInParent() const;
    // Returns logical wrap width (> 0) if user resized horizontally or text soft-wrapped;
    // returns 0 for unwrapped labels so later font-size increases stay single-line cleanly.
    [[nodiscard]] int effectiveWrapWidthLogical() const noexcept;
    [[nodiscard]] bool hasEditorFocus() const noexcept;
    [[nodiscard]] QWidget* inputWidget() const noexcept;

signals:
    void commitRequested();
    void cancelRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    enum class DragHandle {
        None,
        MoveBorder,
        TopLeft,
        Top,
        TopRight,
        Left,
        Right,
        BottomLeft,
        Bottom,
        BottomRight,
    };

    [[nodiscard]] QRect frameRect() const noexcept;
    [[nodiscard]] QPoint viewportOffsetInSelf() const;
    [[nodiscard]] DragHandle hitTestHandle(const QPoint& localPos) const noexcept;
    void updateHoverCursor(DragHandle handle);
    void alignToTextOrigin();
    void updateAutoSize();
    void pinScrollbarsIfNoOverflow();

    QPlainTextEdit* textEdit_ = nullptr;
    QPoint desiredTextOriginLogical_;
    QRect selectionBoundsLogical_;
    QRect monitorBoundsLogical_;
    QColor textColor_;
    int fontLogicalPixelSize_ = core::kDefaultAnnotationFontSizePx;
    core::TextFormatStyle textFormat_{};

    int explicitWrapWidthLogical_ = 0; // 0 = auto-width; > 0 = user-dragged or restored wrap width
    int minBoxHeightLogical_ = 0;      // Optional user-dragged vertical minimum height
    int currentInnerWidthLogical_ = core::kMinTextWrapWidthLogicalPx;
    bool hasSoftWrapped_ = false;
    bool overflowScrollingEnabled_ = false;
    bool alignedOnShow_ = false;
    bool updatingAutoSize_ = false;

    DragHandle activeDragHandle_ = DragHandle::None;
    QPoint dragStartParentPos_;
    QRect dragStartOuterGeometry_;
    int dragStartInnerWidth_ = core::kMinTextWrapWidthLogicalPx;
    int dragStartInnerHeight_ = 24;
};

} // namespace aidiediepaste::ui
