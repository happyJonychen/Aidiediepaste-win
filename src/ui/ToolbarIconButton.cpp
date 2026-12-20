#include "ui/ToolbarIconButton.h"

#include "ui/CaptureToolbarTheme.h"

#include <QEnterEvent>
#include <QEvent>
#include <QHideEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

namespace aidiediepaste::ui {

ToolbarIconButton::ToolbarIconButton(ToolbarIconKind kind,
                                     const QString& accessibleName,
                                     const QString& hoverTooltip,
                                     ToolbarButtonRole role,
                                     QWidget* parent)
    : QAbstractButton(parent),
      kind_(kind),
      role_(role),
      hoverTooltip_(hoverTooltip) {
    setAccessibleName(accessibleName);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover, true);
    setAutoFillBackground(false);
    setFixedSize(toolbar_theme::kButtonSize, toolbar_theme::kButtonSize);
}

QSize ToolbarIconButton::sizeHint() const {
    return {toolbar_theme::kButtonSize, toolbar_theme::kButtonSize};
}

void ToolbarIconButton::enterEvent(QEnterEvent* event) {
    if (isEnabled() && !hovered_) {
        hovered_ = true;
        update();
    }
    QAbstractButton::enterEvent(event);
}

void ToolbarIconButton::leaveEvent(QEvent* event) {
    if (hovered_) {
        hovered_ = false;
        update();
    }
    QAbstractButton::leaveEvent(event);
}

void ToolbarIconButton::changeEvent(QEvent* event) {
    if (event != nullptr && event->type() == QEvent::EnabledChange) {
        if (!isEnabled()) {
            hovered_ = false;
        }
        update();
    }
    QAbstractButton::changeEvent(event);
}

void ToolbarIconButton::hideEvent(QHideEvent* event) {
    hovered_ = false;
    QAbstractButton::hideEvent(event);
}

void ToolbarIconButton::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const bool enabled = isEnabled();
    const bool checked = isChecked();
    const bool down = isDown();
    const bool hovered = enabled && hovered_;

    QColor bg;
    QColor border;
    QColor fg = toolbar_theme::iconDefault();

    if (!enabled) {
        fg = toolbar_theme::iconDisabled();
    } else if (checked) {
        bg = down ? toolbar_theme::primaryPressedBg() : toolbar_theme::checkedBg();
        border = toolbar_theme::checkedBorder();
        fg = toolbar_theme::checkedFg();
    } else if (role_ == ToolbarButtonRole::Danger) {
        if (down) {
            bg = toolbar_theme::dangerPressedBg();
            fg = toolbar_theme::dangerFg();
        } else if (hovered) {
            bg = toolbar_theme::dangerHoverBg();
            fg = toolbar_theme::dangerFg();
        }
    } else if (role_ == ToolbarButtonRole::PrimaryConfirm) {
        if (down) {
            bg = toolbar_theme::primaryPressedBg();
            fg = toolbar_theme::checkedFg();
        } else if (hovered) {
            bg = toolbar_theme::checkedBg();
            fg = toolbar_theme::checkedFg();
        }
    } else {
        if (down) {
            bg = toolbar_theme::pressedBg();
        } else if (hovered) {
            bg = toolbar_theme::hoverBg();
        }
    }

    const QRectF bgRect = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (bg.isValid()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(bg);
        painter.drawRoundedRect(bgRect, toolbar_theme::kButtonRadius, toolbar_theme::kButtonRadius);
    }
    if (border.isValid()) {
        painter.setPen(QPen(border, 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(bgRect, toolbar_theme::kButtonRadius, toolbar_theme::kButtonRadius);
    }

    const qreal iconSize = toolbar_theme::kIconViewportSize;
    const QRectF iconRect((static_cast<qreal>(width()) - iconSize) * 0.5,
                          (static_cast<qreal>(height()) - iconSize) * 0.5,
                          iconSize,
                          iconSize);
    drawIcon(painter, kind_, iconRect, fg, !enabled);
}

void ToolbarIconButton::drawIcon(QPainter& painter,
                                 ToolbarIconKind kind,
                                 const QRectF& iconRect,
                                 const QColor& fg,
                                 bool disabled) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    const qreal ox = iconRect.left();
    const qreal oy = iconRect.top();
    const qreal s = iconRect.width(); // 16.0 logical px reference grid
    const auto pt = [ox, oy, s](qreal nx, qreal ny) -> QPointF {
        return {ox + nx * (s / 16.0), oy + ny * (s / 16.0)};
    };
    const auto rc = [ox, oy, s](qreal nx, qreal ny, qreal nw, qreal nh) -> QRectF {
        const qreal k = s / 16.0;
        return {ox + nx * k, oy + ny * k, nw * k, nh * k};
    };

    const qreal baseStroke = 1.65 * (s / 16.0);
    QPen pen(fg, baseStroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    switch (kind) {
    case ToolbarIconKind::Box:
        painter.drawRoundedRect(rc(2.0, 3.0, 12.0, 10.0), 1.5, 1.5);
        break;

    case ToolbarIconKind::Arrow:
        painter.drawLine(pt(3.0, 13.0), pt(12.6, 3.4));
        painter.drawLine(pt(7.2, 3.4), pt(12.6, 3.4));
        painter.drawLine(pt(12.6, 8.8), pt(12.6, 3.4));
        break;

    case ToolbarIconKind::Text: {
        QPen textPen(fg, 1.75 * (s / 16.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(textPen);
        // Geometric vector 'T' — sharp and identical across all DPI scales.
        painter.drawLine(pt(3.0, 3.0), pt(13.0, 3.0));
        painter.drawLine(pt(3.0, 3.0), pt(3.0, 4.7));
        painter.drawLine(pt(13.0, 3.0), pt(13.0, 4.7));
        painter.drawLine(pt(8.0, 3.0), pt(8.0, 13.2));
        painter.drawLine(pt(5.8, 13.2), pt(10.2, 13.2));
        break;
    }

    case ToolbarIconKind::Mosaic: {
        painter.setPen(Qt::NoPen);
        const qreal cell = 3.6;
        const qreal step = 4.1;
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                const bool strong = ((r + c) % 2 == 0);
                QColor fill = fg;
                if (disabled) {
                    fill.setAlpha(strong ? 185 : 65);
                } else {
                    fill.setAlpha(strong ? 235 : 70);
                }
                painter.setBrush(fill);
                painter.drawRoundedRect(rc(2.1 + c * step, 2.1 + r * step, cell, cell), 0.5, 0.5);
            }
        }
        break;
    }

    case ToolbarIconKind::Undo: {
        QPainterPath path;
        path.moveTo(pt(3.2, 6.4));
        path.lineTo(pt(9.6, 6.4));
        path.cubicTo(pt(13.4, 6.4), pt(13.4, 12.2), pt(9.4, 12.2));
        path.lineTo(pt(6.2, 12.2));
        painter.drawPath(path);
        painter.drawLine(pt(5.8, 3.6), pt(3.0, 6.4));
        painter.drawLine(pt(5.8, 9.2), pt(3.0, 6.4));
        break;
    }

    case ToolbarIconKind::Redo: {
        QPainterPath path;
        path.moveTo(pt(12.8, 6.4));
        path.lineTo(pt(6.4, 6.4));
        path.cubicTo(pt(2.6, 6.4), pt(2.6, 12.2), pt(6.6, 12.2));
        path.lineTo(pt(9.8, 12.2));
        painter.drawPath(path);
        painter.drawLine(pt(10.2, 3.6), pt(13.0, 6.4));
        painter.drawLine(pt(10.2, 9.2), pt(13.0, 6.4));
        break;
    }

    case ToolbarIconKind::Pin: {
        QPen pinPen(fg, 1.55 * (s / 16.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(pinPen);
        // Tilted 45-degree pushpin
        painter.drawLine(pt(8.2, 2.2), pt(13.8, 7.8));
        painter.drawLine(pt(9.4, 3.4), pt(5.8, 7.0));
        painter.drawLine(pt(12.6, 6.6), pt(9.0, 10.2));
        painter.drawLine(pt(4.5, 5.7), pt(10.3, 11.5));
        painter.drawLine(pt(7.4, 8.6), pt(2.4, 13.6));
        break;
    }

    case ToolbarIconKind::Ocr: {
        QPen ocrPen(fg, 1.45 * (s / 16.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(ocrPen);
        // Four scan-frame corner brackets framing three crisp horizontal text bars
        // (distinct from the Text tool's 'T' and clipboard Copy icon).
        // Top-left bracket
        painter.drawLine(pt(2.2, 5.2), pt(2.2, 2.2));
        painter.drawLine(pt(2.2, 2.2), pt(5.2, 2.2));
        // Top-right bracket
        painter.drawLine(pt(10.8, 2.2), pt(13.8, 2.2));
        painter.drawLine(pt(13.8, 2.2), pt(13.8, 5.2));
        // Bottom-left bracket
        painter.drawLine(pt(2.2, 10.8), pt(2.2, 13.8));
        painter.drawLine(pt(2.2, 13.8), pt(5.2, 13.8));
        // Bottom-right bracket
        painter.drawLine(pt(10.8, 13.8), pt(13.8, 13.8));
        painter.drawLine(pt(13.8, 13.8), pt(13.8, 10.8));

        // Three centered text bars inside the viewfinder
        painter.drawLine(pt(5.0, 5.8), pt(11.0, 5.8));
        painter.drawLine(pt(5.0, 8.0), pt(11.0, 8.0));
        painter.drawLine(pt(5.0, 10.2), pt(9.0, 10.2));
        break;
    }

    case ToolbarIconKind::ScrollCapture: {
        QPen scrollPen(fg, 1.45 * (s / 16.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(scrollPen);
        // Open-bottom scrolling page frame with centered vertical downward scroll arrow & chevron.
        painter.drawLine(pt(3.2, 10.0), pt(3.2, 2.4));
        painter.drawLine(pt(3.2, 2.4), pt(12.8, 2.4));
        painter.drawLine(pt(12.8, 2.4), pt(12.8, 10.0));
        // Vertical scroll shaft + lower chevron extending downward
        painter.drawLine(pt(8.0, 5.0), pt(8.0, 13.6));
        painter.drawLine(pt(5.4, 11.0), pt(8.0, 13.6));
        painter.drawLine(pt(10.6, 11.0), pt(8.0, 13.6));
        // Subtle second chevron above for unmistakable vertical scroll motion
        painter.drawLine(pt(5.9, 7.6), pt(8.0, 9.7));
        painter.drawLine(pt(10.1, 7.6), pt(8.0, 9.7));
        break;
    }

    case ToolbarIconKind::Save: {
        QPen savePen(fg, 1.45 * (s / 16.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(savePen);
        // Classic floppy disk silhouette with chamfered top-right corner
        QPainterPath body;
        body.moveTo(pt(2.5, 2.5));
        body.lineTo(pt(10.8, 2.5));
        body.lineTo(pt(13.5, 5.2));
        body.lineTo(pt(13.5, 13.5));
        body.lineTo(pt(2.5, 13.5));
        body.closeSubpath();
        painter.drawPath(body);

        // Top metal shutter
        painter.drawRect(rc(5.0, 2.5, 4.6, 3.5));
        // Bottom label area
        painter.drawRect(rc(4.6, 8.9, 6.8, 4.6));
        break;
    }

    case ToolbarIconKind::CopyAsFile: {
        QPen filePen(fg, 1.40 * (s / 16.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(filePen);
        painter.setBrush(Qt::NoBrush);
        // Folded-corner document/image-file silhouette (distinct from floppy Save & clipboard Copy)
        QPainterPath page;
        page.moveTo(pt(3.0, 2.0));
        page.lineTo(pt(9.8, 2.0));
        page.lineTo(pt(13.0, 5.2));
        page.lineTo(pt(13.0, 14.0));
        page.lineTo(pt(3.0, 14.0));
        page.closeSubpath();
        painter.drawPath(page);

        // Folded top-right corner crease
        painter.drawLine(pt(9.8, 2.0), pt(9.8, 5.2));
        painter.drawLine(pt(9.8, 5.2), pt(13.0, 5.2));

        // Minimalist image glyph (mountain peaks + sun dot) inside page
        painter.drawLine(pt(4.8, 12.0), pt(7.2, 9.2));
        painter.drawLine(pt(7.2, 9.2), pt(9.0, 11.0));
        painter.drawLine(pt(9.0, 11.0), pt(10.2, 9.8));
        painter.drawLine(pt(10.2, 9.8), pt(11.4, 12.0));

        painter.setPen(Qt::NoPen);
        painter.setBrush(fg);
        painter.drawEllipse(pt(6.2, 7.2), 0.95 * (s / 16.0), 0.95 * (s / 16.0));
        break;
    }

    case ToolbarIconKind::Cancel: {
        QPen crossPen(fg, 1.8 * (s / 16.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(crossPen);
        painter.drawLine(pt(3.8, 3.8), pt(12.2, 12.2));
        painter.drawLine(pt(12.2, 3.8), pt(3.8, 12.2));
        break;
    }

    case ToolbarIconKind::Copy: {
        QPen copyPen(fg, 1.45 * (s / 16.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(copyPen);
        // Clipboard top clip
        painter.drawRoundedRect(rc(5.5, 1.8, 5.0, 2.7), 0.9, 0.9);

        // Clipboard board outline starting/ending cleanly at clip edges (no overlapping strokes)
        QPainterPath board;
        board.moveTo(pt(5.5, 3.4));
        board.lineTo(pt(3.8, 3.4));
        board.quadTo(pt(2.8, 3.4), pt(2.8, 4.4));
        board.lineTo(pt(2.8, 13.0));
        board.quadTo(pt(2.8, 14.0), pt(3.8, 14.0));
        board.lineTo(pt(12.2, 14.0));
        board.quadTo(pt(13.2, 14.0), pt(13.2, 13.0));
        board.lineTo(pt(13.2, 4.4));
        board.quadTo(pt(13.2, 3.4), pt(12.2, 3.4));
        board.lineTo(pt(10.5, 3.4));
        painter.drawPath(board);

        // Crisp document lines inside clipboard
        painter.drawLine(pt(5.5, 7.8), pt(10.5, 7.8));
        painter.drawLine(pt(5.5, 10.7), pt(9.2, 10.7));
        break;
    }
    }

    painter.restore();
}

} // namespace aidiediepaste::ui
