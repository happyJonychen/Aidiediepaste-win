#pragma once

#include <QColor>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRect>
#include <QRectF>

#include <algorithm>

namespace aidiediepaste::ui::toolbar_theme {

// Theme-independent fixed-light palette for capture floating UI
// (CaptureActionBar, AnnotationStyleBar, ActionTooltip, CaptureOcrPanel,
// DelayCountdownHud, ScrollCaptureHud).
// Colors harmonize with the Aidiediepaste app icon (Deep Indigo-Plum #282462/#1E1B4B,
// Vibrant Coral-Orange #FF6B4A/#F95738, Warm Gold-Amber #F59E0B) while staying
// crisp and readable regardless of Windows Light/Dark mode.

[[nodiscard]] inline QColor surfaceBg() noexcept { return QColor(0xFF, 0xFF, 0xFF); }
[[nodiscard]] inline QColor surfaceBorder() noexcept { return QColor(0xE3, 0xE5, 0xF0); }
[[nodiscard]] inline QColor surfaceShadowOuter() noexcept { return QColor(0x1E, 0x1B, 0x4B, 14); }
[[nodiscard]] inline QColor surfaceShadowInner() noexcept { return QColor(0x1E, 0x1B, 0x4B, 22); }

// Brand indigo-slate ink derived from AppIcon's #282462/#1E1B4B tile
[[nodiscard]] inline QColor iconDefault() noexcept { return QColor(0x3B, 0x3D, 0x5C); }
[[nodiscard]] inline QColor iconHover() noexcept { return QColor(0x24, 0x20, 0x59); }
[[nodiscard]] inline QColor iconDisabled() noexcept { return QColor(0xC2, 0xC5, 0xD6); }

[[nodiscard]] inline QColor textPrimary() noexcept { return QColor(0x25, 0x23, 0x48); }
[[nodiscard]] inline QColor textMuted() noexcept { return QColor(0x6D, 0x70, 0x8C); }

[[nodiscard]] inline QColor subtleBg() noexcept { return QColor(0xF7, 0xF8, 0xFC); }
[[nodiscard]] inline QColor hoverBg() noexcept { return QColor(0xF3, 0xF4, 0xFA); }
[[nodiscard]] inline QColor pressedBg() noexcept { return QColor(0xE7, 0xE9, 0xF5); }

// Active / checked editing tools & style controls (Brand Indigo accent)
[[nodiscard]] inline QColor checkedBg() noexcept { return QColor(0xEC, 0xEE, 0xFE); }
[[nodiscard]] inline QColor checkedPressedBg() noexcept { return QColor(0xDF, 0xE3, 0xFC); }
[[nodiscard]] inline QColor checkedBorderSoft() noexcept { return QColor(0xCF, 0xD3, 0xF8); }
[[nodiscard]] inline QColor checkedBorder() noexcept { return QColor(0x4C, 0x45, 0xB8); }
[[nodiscard]] inline QColor checkedFg() noexcept { return QColor(0x31, 0x2B, 0x8A); }

// Primary confirm CTA (Copy pill & solid confirm buttons — Brand Coral-Orange from AppIcon)
[[nodiscard]] inline QColor primaryBg() noexcept { return QColor(0xFF, 0xF1, 0xEC); }
[[nodiscard]] inline QColor primaryHoverBg() noexcept { return QColor(0xFF, 0xE3, 0xD9); }
[[nodiscard]] inline QColor primaryPressedBg() noexcept { return QColor(0xFF, 0xD2, 0xC2); }
[[nodiscard]] inline QColor primaryFg() noexcept { return QColor(0xF2, 0x5C, 0x3B); }
[[nodiscard]] inline QColor primaryHoverFg() noexcept { return QColor(0xE0, 0x45, 0x24); }
[[nodiscard]] inline QColor primarySolidBg() noexcept { return QColor(0xF2, 0x5C, 0x3B); }
[[nodiscard]] inline QColor primarySolidHoverBg() noexcept { return QColor(0xE3, 0x46, 0x25); }
[[nodiscard]] inline QColor primarySolidPressedBg() noexcept { return QColor(0xCC, 0x3A, 0x1B); }

// Destructive / Cancel button
[[nodiscard]] inline QColor dangerIdleFg() noexcept { return QColor(0x5A, 0x5D, 0x7A); }
[[nodiscard]] inline QColor dangerHoverBg() noexcept { return QColor(0xFE, 0xEC, 0xEC); }
[[nodiscard]] inline QColor dangerPressedBg() noexcept { return QColor(0xFC, 0xD7, 0xD7); }
[[nodiscard]] inline QColor dangerFg() noexcept { return QColor(0xDC, 0x26, 0x26); }

[[nodiscard]] inline QColor dividerColor() noexcept { return QColor(0xE1, 0xE3, 0xEE); }

[[nodiscard]] inline QColor swatchBorderDefault() noexcept { return QColor(0xD2, 0xD5, 0xE3); }
[[nodiscard]] inline QColor swatchBorderLight() noexcept { return QColor(0x9C, 0xA0, 0xB8); }
[[nodiscard]] inline QColor swatchSelectedRing() noexcept { return QColor(0x3B, 0x34, 0x9E); }

// Geometry & layout metrics (logical DIP pixels)
// Concentric corner geometry: ActionBar outer radius (14.5) = inner button radius (9.5) + pad (5.0).
inline constexpr qreal kSurfaceRadius = 11.0;
inline constexpr qreal kActionBarRadius = 14.5;
inline constexpr qreal kStyleBarRadius = 12.0;
inline constexpr int kButtonSize = 32;
inline constexpr int kPrimaryButtonWidth = 34;
inline constexpr qreal kButtonRadius = 9.5;
inline constexpr qreal kIconViewportSize = 18.0;

inline constexpr int kBarMarginH = 7;
inline constexpr int kBarMarginTop = 6;
inline constexpr int kBarMarginBottom = 7;
inline constexpr int kBarMarginV = 7;
inline constexpr int kBarSpacing = 2;
inline constexpr int kDividerWidth = 1;
inline constexpr int kDividerContainerWidth = 9;
inline constexpr int kDividerHeight = 18;
inline constexpr int kToolbarGap = 8;
inline constexpr int kSubBarGap = 6;
inline constexpr int kScreenMargin = 6;

inline constexpr qreal kTooltipRadius = 8.0;
inline constexpr int kTooltipPaddingH = 10;
inline constexpr int kTooltipPaddingV = 6;
inline constexpr int kTooltipGap = 6;
inline constexpr int kTooltipScreenMargin = 6;
inline constexpr int kTooltipFontPx = 12;

[[nodiscard]] inline bool isVeryLightColor(const QColor& c) noexcept {
    // Rec. 601 perceived luma; catches pure white (#FFFFFF) and near-white swatches.
    const double luma = 0.299 * c.red() + 0.587 * c.green() + 0.114 * c.blue();
    return luma > 220.0;
}

[[nodiscard]] inline QFont uiFont(int pixelSize, QFont::Weight weight = QFont::Normal) {
    QFont font;
    font.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Microsoft YaHei UI")});
    font.setPixelSize(pixelSize);
    font.setWeight(weight);
    return font;
}

inline void paintRoundedSurface(QPainter& painter,
                                const QRect& widgetRect,
                                qreal radius = kSurfaceRadius) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    const bool hasShadowRoom = widgetRect.width() >= 16 && widgetRect.height() >= 16;
    const QRectF frameRect = hasShadowRoom
        ? QRectF(widgetRect).adjusted(2.0, 1.5, -2.0, -2.5)
        : QRectF(widgetRect).adjusted(0.5, 0.5, -0.5, -0.5);

    const qreal maxRadius = std::max<qreal>(0.0, std::min(frameRect.width(), frameRect.height()) * 0.5);
    const qreal clampedRadius = std::min(radius, maxRadius);

    if (hasShadowRoom) {
        QPainterPath outerShadow;
        outerShadow.addRoundedRect(
            frameRect.adjusted(-1.5, -0.5, 1.5, 2.0), clampedRadius + 1.5, clampedRadius + 1.5);
        painter.fillPath(outerShadow, surfaceShadowOuter());

        QPainterPath innerShadow;
        innerShadow.addRoundedRect(
            frameRect.adjusted(-0.7, 0.0, 0.7, 1.1), clampedRadius + 0.7, clampedRadius + 0.7);
        painter.fillPath(innerShadow, surfaceShadowInner());
    }

    QPainterPath path;
    path.addRoundedRect(frameRect, clampedRadius, clampedRadius);

    painter.fillPath(path, surfaceBg());
    painter.setPen(QPen(surfaceBorder(), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(path);
    painter.restore();
}

} // namespace aidiediepaste::ui::toolbar_theme
