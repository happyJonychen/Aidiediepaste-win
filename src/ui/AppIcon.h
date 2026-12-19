#pragma once

#include <QByteArray>
#include <QIcon>
#include <QImage>
#include <QRectF>

#include <array>
#include <span>

class QPainter;

namespace aidiediepaste::ui {

// Standard Windows shell + HiDPI tray icon dimensions (100%..200% DPI + Explorer extra-large).
inline constexpr std::array<int, 8> kAppIconSizes = {16, 20, 24, 32, 48, 64, 128, 256};

// Paints the Scheme 5 geometric origami ribbon monogram "A" inside targetRect using pure QPainter.
// When compactVariant is true (used for <= 24 px tray sizes), expands the tile and ribbon slightly
// so the 16x16..24x24 silhouette stays bold and immediately legible on Light and Dark taskbars.
void paintAppIcon(QPainter& painter, const QRectF& targetRect, bool compactVariant = false);

// Renders a single transparent-background square RGBA image (Format_ARGB32_Premultiplied).
// Pure QImage/QPainter — works headlessly under QCoreApplication with zero QPA platform plugin.
[[nodiscard]] QImage renderAppIconImage(int pixelSize);

// Builds the runtime multi-resolution QIcon (16..256 px) directly via QPainter
// (zero Qt6Svg.dll and zero imageformats/qico.dll runtime plugin dependencies).
[[nodiscard]] QIcon createAppIcon();

// Encodes a standard Windows multi-resolution .ico file directly from renderAppIconImage():
// - Sizes <= 48 px: uncompressed 32-bit straight-alpha BGRA DIB + DWORD-aligned 1-bpp AND mask.
// - Sizes >= 64 px: lossless RGBA PNG payloads (bWidth/bHeight written as 0 for 256 px).
[[nodiscard]] QByteArray encodeWindowsIco(std::span<const int> sizes = kAppIconSizes);

} // namespace aidiediepaste::ui
