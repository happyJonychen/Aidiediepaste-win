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
    const int btnWidth = (role_ == ToolbarButtonRole::PrimaryConfirm)
        ? toolbar_theme::kPrimaryButtonWidth
        : toolbar_theme::kButtonSize;
    setFixedSize(btnWidth, toolbar_theme::kButtonSize);
}

QSize ToolbarIconButton::sizeHint() const {
    const int btnWidth = (role_ == ToolbarButtonRole::PrimaryConfirm)
        ? toolbar_theme::kPrimaryButtonWidth
        : toolbar_theme::kButtonSize;
    return {btnWidth, toolbar_theme::kButtonSize};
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
        bg = down ? toolbar_theme::checkedPressedBg() : toolbar_theme::checkedBg();
        border = toolbar_theme::checkedBorderSoft();
        fg = toolbar_theme::checkedFg();
    } else if (role_ == ToolbarButtonRole::Danger) {
        if (down) {
            bg = toolbar_theme::dangerPressedBg();
            fg = toolbar_theme::dangerFg();
        } else if (hovered) {
            bg = toolbar_theme::dangerHoverBg();
            fg = toolbar_theme::dangerFg();
        } else {
            fg = toolbar_theme::dangerIdleFg();
        }
    } else if (role_ == ToolbarButtonRole::PrimaryConfirm) {
        if (down) {
            bg = toolbar_theme::primaryPressedBg();
            fg = toolbar_theme::primaryHoverFg();
        } else if (hovered) {
            bg = toolbar_theme::primaryHoverBg();
            fg = toolbar_theme::primaryHoverFg();
        } else {
            // Persistent soft coral-peach pill highlight matching the AppIcon brand accent.
            bg = toolbar_theme::primaryBg();
            fg = toolbar_theme::primaryFg();
        }
    } else {
        if (down) {
            bg = toolbar_theme::pressedBg();
            fg = toolbar_theme::iconHover();
        } else if (hovered) {
            bg = toolbar_theme::hoverBg();
            fg = toolbar_theme::iconHover();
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
                                 bool /*disabled*/) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    const qreal ox = iconRect.left();
    const qreal oy = iconRect.top();
    const qreal s = iconRect.width();
    const qreal k = s / 16.0; // Normalized 16x16 logical design grid scaled cleanly to viewport
    const auto pt = [ox, oy, k](qreal nx, qreal ny) -> QPointF {
        return {ox + nx * k, oy + ny * k};
    };
    const auto rc = [ox, oy, k](qreal nx, qreal ny, qreal nw, qreal nh) -> QRectF {
        return {ox + nx * k, oy + ny * k, nw * k, nh * k};
    };

    const qreal baseStroke = 1.48 * k;
    QPen pen(fg, baseStroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    switch (kind) {
    case ToolbarIconKind::Box:
        painter.drawRoundedRect(rc(2.2, 2.8, 11.6, 10.4), 2.1 * k, 2.1 * k);
        break;

    case ToolbarIconKind::Arrow: {
        painter.drawLine(pt(3.8, 12.2), pt(12.0, 4.0));
        QPainterPath head;
        head.moveTo(pt(7.0, 4.0));
        head.lineTo(pt(12.0, 4.0));
        head.lineTo(pt(12.0, 9.0));
        painter.drawPath(head);
        break;
    }

    case ToolbarIconKind::Brush: {
        // Crisp diagonal pen/brush silhouette with fine tip at bottom-left and ferrule divider.
        QPainterPath penBody;
        penBody.moveTo(pt(11.1, 2.7));
        penBody.lineTo(pt(13.3, 4.9));
        penBody.lineTo(pt(6.3, 11.9));
        penBody.lineTo(pt(3.1, 12.9));
        penBody.lineTo(pt(4.1, 9.7));
        penBody.closeSubpath();
        painter.drawPath(penBody);

        painter.drawLine(pt(9.4, 4.4), pt(11.6, 6.6));
        break;
    }

    case ToolbarIconKind::Text: {
        QPainterPath topBar;
        topBar.moveTo(pt(3.4, 4.7));
        topBar.lineTo(pt(3.4, 3.0));
        topBar.lineTo(pt(12.6, 3.0));
        topBar.lineTo(pt(12.6, 4.7));
        painter.drawPath(topBar);
        painter.drawLine(pt(8.0, 3.0), pt(8.0, 13.0));
        painter.drawLine(pt(5.8, 13.0), pt(10.2, 13.0));
        break;
    }

    case ToolbarIconKind::Mosaic: {
        // Refined monoline 2x2 rounded grid matching the unified stroke language.
        painter.drawRoundedRect(rc(2.4, 2.4, 11.2, 11.2), 2.2 * k, 2.2 * k);
        painter.drawLine(pt(8.0, 2.5), pt(8.0, 13.5));
        painter.drawLine(pt(2.5, 8.0), pt(13.5, 8.0));
        break;
    }

    case ToolbarIconKind::Eraser: {
        // Crisp 45-degree tilted monoline eraser block with sleeve divider and erasing baseline.
        QPainterPath block;
        block.moveTo(pt(8.8, 3.3));
        block.lineTo(pt(13.4, 7.9));
        block.lineTo(pt(8.5, 12.8));
        block.lineTo(pt(5.9, 12.8));
        block.lineTo(pt(2.6, 9.5));
        block.closeSubpath();
        painter.drawPath(block);

        painter.drawLine(pt(5.6, 6.5), pt(10.2, 11.1));
        painter.drawLine(pt(5.9, 12.8), pt(13.2, 12.8));
        break;
    }

    case ToolbarIconKind::Undo: {
        QPainterPath shaft;
        shaft.moveTo(pt(3.4, 6.2));
        shaft.lineTo(pt(9.4, 6.2));
        shaft.cubicTo(pt(13.4, 6.2), pt(13.4, 12.2), pt(9.4, 12.2));
        shaft.lineTo(pt(7.2, 12.2));
        painter.drawPath(shaft);

        QPainterPath head;
        head.moveTo(pt(6.0, 3.6));
        head.lineTo(pt(3.2, 6.2));
        head.lineTo(pt(6.0, 8.8));
        painter.drawPath(head);
        break;
    }

    case ToolbarIconKind::Redo: {
        QPainterPath shaft;
        shaft.moveTo(pt(12.6, 6.2));
        shaft.lineTo(pt(6.6, 6.2));
        shaft.cubicTo(pt(2.6, 6.2), pt(2.6, 12.2), pt(6.6, 12.2));
        shaft.lineTo(pt(8.8, 12.2));
        painter.drawPath(shaft);

        QPainterPath head;
        head.moveTo(pt(10.0, 3.6));
        head.lineTo(pt(12.8, 6.2));
        head.lineTo(pt(10.0, 8.8));
        painter.drawPath(head);
        break;
    }

    case ToolbarIconKind::ScrollCapture: {
        // Crisp vertical double-headed scroll arrow
        painter.drawLine(pt(8.0, 2.8), pt(8.0, 13.2));

        QPainterPath topHead;
        topHead.moveTo(pt(5.2, 5.4));
        topHead.lineTo(pt(8.0, 2.6));
        topHead.lineTo(pt(10.8, 5.4));
        painter.drawPath(topHead);

        QPainterPath bottomHead;
        bottomHead.moveTo(pt(5.2, 10.6));
        bottomHead.lineTo(pt(8.0, 13.4));
        bottomHead.lineTo(pt(10.8, 10.6));
        painter.drawPath(bottomHead);
        break;
    }

    case ToolbarIconKind::Pin: {
        // Upright sculptural pushpin outline
        QPainterPath body;
        body.moveTo(pt(5.2, 2.5));
        body.lineTo(pt(10.8, 2.5));
        body.lineTo(pt(10.0, 4.2));
        body.lineTo(pt(10.0, 6.9));
        body.lineTo(pt(12.1, 9.4));
        body.lineTo(pt(12.1, 10.3));
        body.lineTo(pt(3.9, 10.3));
        body.lineTo(pt(3.9, 9.4));
        body.lineTo(pt(6.0, 6.9));
        body.lineTo(pt(6.0, 4.2));
        body.closeSubpath();
        painter.drawPath(body);

        // Pin needle
        painter.drawLine(pt(8.0, 10.3), pt(8.0, 13.8));
        break;
    }

    case ToolbarIconKind::Ocr: {
        // Smooth rounded four-corner viewfinder brackets + three centered text bars
        QPainterPath tl;
        tl.moveTo(pt(2.4, 5.4));
        tl.lineTo(pt(2.4, 3.8));
        tl.quadTo(pt(2.4, 2.4), pt(3.8, 2.4));
        tl.lineTo(pt(5.4, 2.4));
        painter.drawPath(tl);

        QPainterPath tr;
        tr.moveTo(pt(10.6, 2.4));
        tr.lineTo(pt(12.2, 2.4));
        tr.quadTo(pt(13.6, 2.4), pt(13.6, 3.8));
        tr.lineTo(pt(13.6, 5.4));
        painter.drawPath(tr);

        QPainterPath bl;
        bl.moveTo(pt(2.4, 10.6));
        bl.lineTo(pt(2.4, 12.2));
        bl.quadTo(pt(2.4, 13.6), pt(3.8, 13.6));
        bl.lineTo(pt(5.4, 13.6));
        painter.drawPath(bl);

        QPainterPath br;
        br.moveTo(pt(10.6, 13.6));
        br.lineTo(pt(12.2, 13.6));
        br.quadTo(pt(13.6, 13.6), pt(13.6, 12.2));
        br.lineTo(pt(13.6, 10.6));
        painter.drawPath(br);

        painter.drawLine(pt(6.0, 5.8), pt(10.0, 5.8));
        painter.drawLine(pt(5.0, 8.0), pt(11.0, 8.0));
        painter.drawLine(pt(6.0, 10.2), pt(10.0, 10.2));
        break;
    }

    case ToolbarIconKind::Save: {
        // Rounded floppy disk with chamfered top-right corner
        QPainterPath body;
        body.moveTo(pt(2.5, 3.9));
        body.quadTo(pt(2.5, 2.5), pt(3.9, 2.5));
        body.lineTo(pt(10.5, 2.5));
        body.lineTo(pt(13.5, 5.5));
        body.lineTo(pt(13.5, 12.1));
        body.quadTo(pt(13.5, 13.5), pt(12.1, 13.5));
        body.lineTo(pt(3.9, 13.5));
        body.quadTo(pt(2.5, 13.5), pt(2.5, 12.1));
        body.closeSubpath();
        painter.drawPath(body);

        // Top shutter pocket
        QPainterPath shutter;
        shutter.moveTo(pt(5.2, 2.5));
        shutter.lineTo(pt(5.2, 5.3));
        shutter.quadTo(pt(5.2, 5.9), pt(5.8, 5.9));
        shutter.lineTo(pt(9.3, 5.9));
        shutter.quadTo(pt(9.9, 5.9), pt(9.9, 5.3));
        shutter.lineTo(pt(9.9, 2.5));
        painter.drawPath(shutter);

        // Bottom label pocket
        QPainterPath label;
        label.moveTo(pt(4.8, 13.5));
        label.lineTo(pt(4.8, 9.6));
        label.quadTo(pt(4.8, 9.0), pt(5.4, 9.0));
        label.lineTo(pt(10.6, 9.0));
        label.quadTo(pt(11.2, 9.0), pt(11.2, 9.6));
        label.lineTo(pt(11.2, 13.5));
        painter.drawPath(label);
        break;
    }

    case ToolbarIconKind::CopyAsFile: {
        // Rounded image-file document with folded top-right corner
        QPainterPath page;
        page.moveTo(pt(3.0, 3.6));
        page.quadTo(pt(3.0, 2.2), pt(4.4, 2.2));
        page.lineTo(pt(9.4, 2.2));
        page.lineTo(pt(13.0, 5.8));
        page.lineTo(pt(13.0, 12.4));
        page.quadTo(pt(13.0, 13.8), pt(11.6, 13.8));
        page.lineTo(pt(4.4, 13.8));
        page.quadTo(pt(3.0, 13.8), pt(3.0, 12.4));
        page.closeSubpath();
        painter.drawPath(page);

        QPainterPath fold;
        fold.moveTo(pt(9.2, 2.3));
        fold.lineTo(pt(9.2, 5.1));
        fold.quadTo(pt(9.2, 5.8), pt(9.9, 5.8));
        fold.lineTo(pt(12.9, 5.8));
        painter.drawPath(fold);

        // Minimalist landscape glyph (sun dot + twin mountain peaks)
        QPainterPath peaks;
        peaks.moveTo(pt(4.7, 12.1));
        peaks.lineTo(pt(7.0, 9.7));
        peaks.lineTo(pt(8.7, 11.2));
        peaks.lineTo(pt(10.1, 9.9));
        peaks.lineTo(pt(11.4, 12.1));
        painter.drawPath(peaks);

        painter.setPen(Qt::NoPen);
        painter.setBrush(fg);
        painter.drawEllipse(pt(5.9, 7.2), 0.88 * k, 0.88 * k);
        break;
    }

    case ToolbarIconKind::Cancel: {
        painter.drawLine(pt(4.5, 4.5), pt(11.5, 11.5));
        painter.drawLine(pt(11.5, 4.5), pt(4.5, 11.5));
        break;
    }

    case ToolbarIconKind::Copy: {
        // Overlapping dual rounded squares (modern Copy icon highlighted in Coral-Orange)
        painter.drawRoundedRect(rc(5.8, 5.8, 7.8, 7.8), 1.9 * k, 1.9 * k);

        QPainterPath backCard;
        backCard.moveTo(pt(5.8, 10.2));
        backCard.lineTo(pt(4.2, 10.2));
        backCard.quadTo(pt(2.4, 10.2), pt(2.4, 8.4));
        backCard.lineTo(pt(2.4, 4.2));
        backCard.quadTo(pt(2.4, 2.4), pt(4.2, 2.4));
        backCard.lineTo(pt(8.4, 2.4));
        backCard.quadTo(pt(10.2, 2.4), pt(10.2, 4.2));
        backCard.lineTo(pt(10.2, 5.8));
        painter.drawPath(backCard);
        break;
    }
    }

    painter.restore();
}

} // namespace aidiediepaste::ui
