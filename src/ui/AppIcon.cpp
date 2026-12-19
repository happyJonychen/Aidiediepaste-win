#include "ui/AppIcon.h"

#include <QBuffer>
#include <QColor>
#include <QIODevice>
#include <QLinearGradient>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QPointF>
#include <QPolygonF>
#include <QRgb>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace aidiediepaste::ui {
namespace {

void appendU16Le(QByteArray& out, std::uint16_t v) {
    out.append(static_cast<char>(v & 0xFFu));
    out.append(static_cast<char>((v >> 8u) & 0xFFu));
}

void appendU32Le(QByteArray& out, std::uint32_t v) {
    out.append(static_cast<char>(v & 0xFFu));
    out.append(static_cast<char>((v >> 8u) & 0xFFu));
    out.append(static_cast<char>((v >> 16u) & 0xFFu));
    out.append(static_cast<char>((v >> 24u) & 0xFFu));
}

void appendI32Le(QByteArray& out, std::int32_t v) {
    appendU32Le(out, static_cast<std::uint32_t>(v));
}

QByteArray encodeDib32Frame(const QImage& straightArgb32) {
    const int w = straightArgb32.width();
    const int h = straightArgb32.height();
    const std::uint32_t andRowBytes = static_cast<std::uint32_t>(((w + 31) / 32) * 4);
    const std::uint32_t xorBytes = static_cast<std::uint32_t>(w) * static_cast<std::uint32_t>(h) * 4u;
    const std::uint32_t andBytes = andRowBytes * static_cast<std::uint32_t>(h);

    QByteArray dib;
    dib.reserve(static_cast<qsizetype>(40u + xorBytes + andBytes));

    // BITMAPINFOHEADER (40 bytes)
    appendU32Le(dib, 40u);                  // biSize
    appendI32Le(dib, w);                    // biWidth
    appendI32Le(dib, h * 2);                // biHeight (XOR + AND mask combined height)
    appendU16Le(dib, 1u);                   // biPlanes
    appendU16Le(dib, 32u);                  // biBitCount (32-bit BGRA)
    appendU32Le(dib, 0u);                   // biCompression = BI_RGB
    appendU32Le(dib, xorBytes + andBytes);  // biSizeImage
    appendI32Le(dib, 0);                    // biXPelsPerMeter
    appendI32Le(dib, 0);                    // biYPelsPerMeter
    appendU32Le(dib, 0u);                   // biClrUsed
    appendU32Le(dib, 0u);                   // biClrImportant

    // XOR bitmap: bottom-up straight-alpha BGRA rows
    for (int y = h - 1; y >= 0; --y) {
        const auto* scanline = reinterpret_cast<const QRgb*>(straightArgb32.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            const QRgb px = scanline[x];
            dib.append(static_cast<char>(qBlue(px)));
            dib.append(static_cast<char>(qGreen(px)));
            dib.append(static_cast<char>(qRed(px)));
            dib.append(static_cast<char>(qAlpha(px)));
        }
    }

    // AND mask: bottom-up DWORD-aligned 1-bpp rows (bit = 1 where alpha == 0, 0 otherwise)
    std::vector<std::uint8_t> maskRow(andRowBytes, 0u);
    for (int y = h - 1; y >= 0; --y) {
        std::fill(maskRow.begin(), maskRow.end(), static_cast<std::uint8_t>(0u));
        const auto* scanline = reinterpret_cast<const QRgb*>(straightArgb32.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (qAlpha(scanline[x]) == 0) {
                const std::size_t byteIndex = static_cast<std::size_t>(x >> 3);
                const std::uint8_t bitMask = static_cast<std::uint8_t>(0x80u >> (x & 7));
                maskRow[byteIndex] |= bitMask;
            }
        }
        dib.append(reinterpret_cast<const char*>(maskRow.data()),
                   static_cast<qsizetype>(maskRow.size()));
    }

    return dib;
}

QByteArray encodePngFrame(const QImage& straightArgb32) {
    QByteArray pngBytes;
    QBuffer buffer(&pngBytes);
    if (!buffer.open(QIODevice::WriteOnly)) {
        return {};
    }
    if (!straightArgb32.save(&buffer, "PNG")) {
        return {};
    }
    return pngBytes;
}

} // namespace

void paintAppIcon(QPainter& painter, const QRectF& targetRect, bool compactVariant) {
    if (targetRect.width() <= 0.0 || targetRect.height() <= 0.0) {
        return;
    }

    const qreal side = std::min(targetRect.width(), targetRect.height());
    const qreal ox = targetRect.left() + (targetRect.width() - side) * 0.5;
    const qreal oy = targetRect.top() + (targetRect.height() - side) * 0.5;
    const qreal scale = side / 100.0;

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    // 1. Rounded Squircle Tile (deep indigo-plum gradient with subtle rim for Dark Mode separation)
    const qreal tileMargin = compactVariant ? 2.0 : 4.0;
    const qreal tileSpan = 100.0 - 2.0 * tileMargin;
    const qreal tileRadius = 22.0 * scale;
    const QRectF tileRect(
        ox + tileMargin * scale, oy + tileMargin * scale, tileSpan * scale, tileSpan * scale);

    QLinearGradient bgGrad(
        tileRect.center().x(), tileRect.top(), tileRect.center().x(), tileRect.bottom());
    bgGrad.setColorAt(0.0, QColor(0x28, 0x24, 0x62));
    bgGrad.setColorAt(1.0, QColor(0x1E, 0x1B, 0x4B));

    painter.setPen(Qt::NoPen);
    painter.setBrush(bgGrad);
    painter.drawRoundedRect(tileRect, tileRadius, tileRadius);

    const qreal rimWidth = std::max(1.0, side * 0.012);
    const QRectF rimRect =
        tileRect.adjusted(rimWidth * 0.5, rimWidth * 0.5, -rimWidth * 0.5, -rimWidth * 0.5);
    const qreal rimRadius = std::max(1.0, tileRadius - rimWidth * 0.5);
    painter.setPen(QPen(QColor(255, 255, 255, 28), rimWidth));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(rimRect, rimRadius, rimRadius);

    // 2. Origami Folded Ribbon Monogram "A"
    // Scale gently in compact <= 24 px tray sizes so the letter remains crisp and bold.
    const qreal ribbonScale = compactVariant ? 1.08 : 1.0;
    const auto pt = [ox, oy, scale, ribbonScale](qreal nx, qreal ny) -> QPointF {
        const qreal sx = 50.0 + (nx - 50.0) * ribbonScale;
        const qreal sy = 50.0 + (ny - 50.0) * ribbonScale;
        return {ox + sx * scale, oy + sy * scale};
    };

    painter.setPen(Qt::NoPen);

    // Layer 1: Lower Folded Crossbar Wedge (#E8960E -> #F59E0B), tucked subtly under both legs
    // so horizontal top (y = 59) and diagonal bottom (43.17, 59 -> 64, 77) meet with zero AA seams.
    QPolygonF crossbar;
    crossbar << pt(43.0, 59.0) << pt(57.8, 59.0) << pt(65.0, 77.0) << pt(64.0, 77.0);
    QLinearGradient crossGrad(pt(43.0, 59.0), pt(64.0, 77.0));
    crossGrad.setColorAt(0.0, QColor(0xE8, 0x96, 0x0E));
    crossGrad.setColorAt(1.0, QColor(0xF5, 0x9E, 0x0B));
    painter.setBrush(crossGrad);
    painter.drawPolygon(crossbar);

    // Layer 2: Right Ribbon Leg (Warm Gold-Amber #FBBF24 -> #F59E0B), tucked inside the coral
    // diagonal seam without duplicating the top edge (prevents gold AA fringe along y = 23).
    QPolygonF rightLeg;
    rightLeg << pt(57.5, 23.0)
             << pt(79.0, 77.0)
             << pt(64.0, 77.0)
             << pt(49.68, 41.0)
             << pt(57.1, 23.3);
    QLinearGradient rightGrad(pt(57.5, 23.0), pt(79.0, 77.0));
    rightGrad.setColorAt(0.0, QColor(0xFB, 0xBF, 0x24));
    rightGrad.setColorAt(1.0, QColor(0xF5, 0x9E, 0x0B));
    painter.setBrush(rightGrad);
    painter.drawPolygon(rightLeg);

    // Layer 3: Inner Apex Fold Shadow (Deep Amber #D9820B), tucked right beneath the coral ridge
    // while preserving the razor-sharp inner cutout apex at exactly (50.0, 41.84).
    QPolygonF foldShadow;
    foldShadow << pt(57.2, 23.2) << pt(54.8, 41.84) << pt(50.0, 41.84) << pt(49.7, 41.4);
    painter.setBrush(QColor(0xD9, 0x82, 0x0B));
    painter.drawPolygon(foldShadow);

    // Layer 4: Left Ribbon Leg (Coral-Orange #FF6B4A -> #F95738) painted on top for crisp edges.
    QPolygonF leftLeg;
    leftLeg << pt(42.5, 23.0) << pt(57.5, 23.0) << pt(36.0, 77.0) << pt(21.0, 77.0);
    QLinearGradient leftGrad(pt(42.5, 23.0), pt(21.0, 77.0));
    leftGrad.setColorAt(0.0, QColor(0xFF, 0x6B, 0x4A));
    leftGrad.setColorAt(1.0, QColor(0xF9, 0x57, 0x38));
    painter.setBrush(leftGrad);
    painter.drawPolygon(leftLeg);

    painter.restore();
}

QImage renderAppIconImage(int pixelSize) {
    if (pixelSize <= 0) {
        return {};
    }

    QImage image(pixelSize, pixelSize, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);

    QPainter painter(&image);
    paintAppIcon(painter, QRectF(0.0, 0.0, pixelSize, pixelSize), pixelSize <= 24);
    painter.end();
    return image;
}

QIcon createAppIcon() {
    QIcon icon;
    for (const int sz : kAppIconSizes) {
        const QImage img = renderAppIconImage(sz);
        if (!img.isNull()) {
            icon.addPixmap(QPixmap::fromImage(img));
        }
    }
    return icon;
}

QByteArray encodeWindowsIco(std::span<const int> sizes) {
    struct EncodedFrame {
        int size = 0;
        QByteArray payload;
    };

    std::vector<EncodedFrame> frames;
    frames.reserve(sizes.size());

    for (const int sz : sizes) {
        if (sz <= 0 || sz > 256) {
            continue;
        }
        // Safeguard 1: convert to straight non-premultiplied BGRA (Format_ARGB32) before encoding
        // so Windows Shell does not double-premultiply rounded corners into dark halos.
        const QImage straight = renderAppIconImage(sz).convertToFormat(QImage::Format_ARGB32);
        if (straight.isNull()) {
            return {};
        }

        QByteArray payload = (sz <= 48) ? encodeDib32Frame(straight) : encodePngFrame(straight);
        if (payload.isEmpty()) {
            return {};
        }
        frames.push_back({sz, std::move(payload)});
    }

    if (frames.empty()) {
        return {};
    }

    std::uint32_t dataOffset =
        6u + static_cast<std::uint32_t>(frames.size()) * 16u;

    QByteArray ico;
    ico.reserve(static_cast<qsizetype>(dataOffset) + 32768);

    // ICONDIR header (6 bytes)
    appendU16Le(ico, 0u);                                    // idReserved
    appendU16Le(ico, 1u);                                    // idType = 1 (ICO)
    appendU16Le(ico, static_cast<std::uint16_t>(frames.size()));

    // ICONDIRENTRY table (16 bytes per frame)
    for (const auto& frame : frames) {
        // Per Win32 ICO spec, 256 px is encoded as 0 in bWidth / bHeight.
        const auto dimByte = static_cast<char>(frame.size >= 256 ? 0 : frame.size);
        ico.append(dimByte);                                              // bWidth
        ico.append(dimByte);                                              // bHeight
        ico.append(static_cast<char>(0));                                 // bColorCount
        ico.append(static_cast<char>(0));                                 // bReserved
        appendU16Le(ico, 1u);                                             // wPlanes
        appendU16Le(ico, 32u);                                            // wBitCount
        appendU32Le(ico, static_cast<std::uint32_t>(frame.payload.size()));
        appendU32Le(ico, dataOffset);
        dataOffset += static_cast<std::uint32_t>(frame.payload.size());
    }

    // Frame payloads
    for (const auto& frame : frames) {
        ico.append(frame.payload);
    }

    return ico;
}

} // namespace aidiediepaste::ui
