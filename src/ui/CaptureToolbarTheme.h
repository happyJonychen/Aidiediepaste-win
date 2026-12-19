#pragma once

#include <QColor>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRect>
#include <QRectF>

namespace aidiediepaste::ui::toolbar_theme {

// Theme-independent fixed-light palette for capture floating UI
// (CaptureActionBar, AnnotationStyleBar, ActionTooltip).
// Never read QPalette or qApp->palette() in these widgets so Windows Light Mode
// and Dark Mode (including live OS theme toggles) render identically.

[[nodiscard]] inline QColor surfaceBg() noexcept { return QColor(0xFF, 0xFF, 0xFF); }
[[nodiscard]] inline QColor surfaceBorder() noexcept { return QColor(0xD0, 0xD5, 0xDD); }

[[nodiscard]] inline QColor iconDefault() noexcept { return QColor(0x18, 0x18, 0x1B); }
[[nodiscard]] inline QColor iconDisabled() noexcept { return QColor(0xB4, 0xBC, 0xC8); }

[[nodiscard]] inline QColor textPrimary() noexcept { return QColor(0x18, 0x18, 0x1B); }
[[nodiscard]] inline QColor textMuted() noexcept { return QColor(0x64, 0x74, 0x8B); }

[[nodiscard]] inline QColor hoverBg() noexcept { return QColor(0xED, 0xF1, 0xF7); }
[[nodiscard]] inline QColor pressedBg() noexcept { return QColor(0xE2, 0xE8, 0xF0); }

[[nodiscard]] inline QColor checkedBg() noexcept { return QColor(0xDB, 0xEA, 0xFE); }
[[nodiscard]] inline QColor checkedBorder() noexcept { return QColor(0x25, 0x63, 0xEB); }
[[nodiscard]] inline QColor checkedFg() noexcept { return QColor(0x1D, 0x4E, 0xD8); }
[[nodiscard]] inline QColor primaryPressedBg() noexcept { return QColor(0xBF, 0xDB, 0xFE); }

[[nodiscard]] inline QColor dangerHoverBg() noexcept { return QColor(0xFE, 0xE2, 0xE2); }
[[nodiscard]] inline QColor dangerPressedBg() noexcept { return QColor(0xFE, 0xCA, 0xCA); }
[[nodiscard]] inline QColor dangerFg() noexcept { return QColor(0xDC, 0x26, 0x26); }

[[nodiscard]] inline QColor dividerColor() noexcept { return QColor(0xE2, 0xE8, 0xF0); }

[[nodiscard]] inline QColor swatchBorderDefault() noexcept { return QColor(0xCB, 0xD5, 0xE1); }
[[nodiscard]] inline QColor swatchBorderLight() noexcept { return QColor(0x94, 0xA3, 0xB8); }
[[nodiscard]] inline QColor swatchSelectedRing() noexcept { return QColor(0x25, 0x63, 0xEB); }

// Geometry & layout metrics (logical DIP pixels)
inline constexpr qreal kSurfaceRadius = 7.0;
inline constexpr int kButtonSize = 30;
inline constexpr qreal kButtonRadius = 5.0;
inline constexpr qreal kIconViewportSize = 16.0;

inline constexpr int kBarMarginH = 6;
inline constexpr int kBarMarginV = 5;
inline constexpr int kBarSpacing = 3;
inline constexpr int kDividerWidth = 1;
inline constexpr int kDividerHeight = 18;
inline constexpr int kToolbarGap = 8;
inline constexpr int kSubBarGap = 6;
inline constexpr int kScreenMargin = 6;

inline constexpr qreal kTooltipRadius = 6.0;
inline constexpr int kTooltipPaddingH = 8;
inline constexpr int kTooltipPaddingV = 5;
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

    const QRectF frameRect = QRectF(widgetRect).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath path;
    path.addRoundedRect(frameRect, radius, radius);

    painter.fillPath(path, surfaceBg());
    painter.setPen(QPen(surfaceBorder(), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(path);
    painter.restore();
}

} // namespace aidiediepaste::ui::toolbar_theme
