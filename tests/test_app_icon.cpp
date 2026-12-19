#include "ui/AppIcon.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QImage>
#include <QRgb>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

using namespace aidiediepaste::ui;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

std::uint16_t readU16Le(const QByteArray& data, qsizetype offset) {
    const auto b0 = static_cast<std::uint8_t>(data[offset]);
    const auto b1 = static_cast<std::uint8_t>(data[offset + 1]);
    return static_cast<std::uint16_t>(b0 | (static_cast<std::uint16_t>(b1) << 8u));
}

std::uint32_t readU32Le(const QByteArray& data, qsizetype offset) {
    const auto b0 = static_cast<std::uint8_t>(data[offset]);
    const auto b1 = static_cast<std::uint8_t>(data[offset + 1]);
    const auto b2 = static_cast<std::uint8_t>(data[offset + 2]);
    const auto b3 = static_cast<std::uint8_t>(data[offset + 3]);
    return static_cast<std::uint32_t>(b0) |
           (static_cast<std::uint32_t>(b1) << 8u) |
           (static_cast<std::uint32_t>(b2) << 16u) |
           (static_cast<std::uint32_t>(b3) << 24u);
}

std::int32_t readI32Le(const QByteArray& data, qsizetype offset) {
    return static_cast<std::int32_t>(readU32Le(data, offset));
}

bool readFileBytes(const std::filesystem::path& path, QByteArray& out) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        return false;
    }
    const std::streamsize sz = in.tellg();
    if (sz <= 0) {
        return false;
    }
    in.seekg(0, std::ios::beg);
    out.resize(static_cast<qsizetype>(sz));
    return static_cast<bool>(in.read(out.data(), sz));
}

bool writeFileBytes(const std::filesystem::path& path, const QByteArray& bytes) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }
    out.write(bytes.constData(), static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(out);
}

bool imagesMatchExact(const QImage& a, const QImage& b) {
    if (a.size() != b.size() || a.isNull() || b.isNull()) {
        return false;
    }
    const QImage sa = a.convertToFormat(QImage::Format_ARGB32);
    const QImage sb = b.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < sa.height(); ++y) {
        const auto* rowA = reinterpret_cast<const QRgb*>(sa.constScanLine(y));
        const auto* rowB = reinterpret_cast<const QRgb*>(sb.constScanLine(y));
        for (int x = 0; x < sa.width(); ++x) {
            if (rowA[x] != rowB[x]) {
                return false;
            }
        }
    }
    return true;
}

// Cross-CPU-ISA visual parity check for checked-in raster assets rendered on another x64 CPU.
// Compares in premultiplied RGBA so +/-1 LSB SIMD blend rounding (AVX2/AVX-512 vs SSE2/SSE4)
// on low-alpha anti-aliased corners is not amplified by straight-alpha un-premultiplication.
bool imagesMatchCrossIsa(const QImage& actual, const QImage& expected, const char* label, int sz) {
    if (actual.size() != expected.size() || actual.isNull() || expected.isNull()) {
        std::cerr << "FAIL: Image size mismatch for size=" << sz << " in " << label << '\n';
        return false;
    }

    // Outer corners must remain strictly transparent on every CPU ISA.
    const QImage actualStraight = actual.convertToFormat(QImage::Format_ARGB32);
    if (qAlpha(actualStraight.pixel(0, 0)) != 0 ||
        qAlpha(actualStraight.pixel(sz - 1, 0)) != 0 ||
        qAlpha(actualStraight.pixel(0, sz - 1)) != 0 ||
        qAlpha(actualStraight.pixel(sz - 1, sz - 1)) != 0) {
        std::cerr << "FAIL: Non-transparent outer corner for size=" << sz << " in " << label << '\n';
        return false;
    }

    const QImage pa = actual.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const QImage pe = expected.convertToFormat(QImage::Format_ARGB32_Premultiplied);

    int maxDelta = 0;
    int worstX = 0;
    int worstY = 0;
    std::uint64_t totalChannelDiff = 0;
    const std::uint64_t totalChannels =
        static_cast<std::uint64_t>(pa.width()) * static_cast<std::uint64_t>(pa.height()) * 4u;

    for (int y = 0; y < pa.height(); ++y) {
        const auto* rowA = reinterpret_cast<const QRgb*>(pa.constScanLine(y));
        const auto* rowE = reinterpret_cast<const QRgb*>(pe.constScanLine(y));
        for (int x = 0; x < pa.width(); ++x) {
            const QRgb ca = rowA[x];
            const QRgb ce = rowE[x];
            const int dr = std::abs(qRed(ca) - qRed(ce));
            const int dg = std::abs(qGreen(ca) - qGreen(ce));
            const int db = std::abs(qBlue(ca) - qBlue(ce));
            const int da = std::abs(qAlpha(ca) - qAlpha(ce));
            totalChannelDiff += static_cast<std::uint64_t>(dr + dg + db + da);
            const int pixelMax = std::max({dr, dg, db, da});
            if (pixelMax > maxDelta) {
                maxDelta = pixelMax;
                worstX = x;
                worstY = y;
            }
        }
    }

    const double meanDelta =
        static_cast<double>(totalChannelDiff) / static_cast<double>(std::max<std::uint64_t>(1u, totalChannels));

    constexpr int kMaxAllowedPremulChannelDelta = 4;
    constexpr double kMaxAllowedMeanChannelDelta = 0.25;
    if (maxDelta > kMaxAllowedPremulChannelDelta || meanDelta > kMaxAllowedMeanChannelDelta) {
        std::cerr << "FAIL: Visual parity drift for size=" << sz << " in " << label
                  << " (maxPremulDelta=" << maxDelta << " at (" << worstX << "," << worstY
                  << "), meanDelta=" << meanDelta << ")\n";
        return false;
    }

    return true;
}

bool testRenderSanity() {
    bool ok = true;

    ok &= expect(renderAppIconImage(0).isNull(), "renderAppIconImage(0) must return null image");
    ok &= expect(renderAppIconImage(-16).isNull(), "renderAppIconImage(-16) must return null image");

    for (const int sz : kAppIconSizes) {
        const QImage img = renderAppIconImage(sz).convertToFormat(QImage::Format_ARGB32);
        ok &= expect(!img.isNull() && img.width() == sz && img.height() == sz,
                     "Rendered app icon image must match requested dimensions");

        // Transparent corners outside rounded squircle (no white square halo)
        ok &= expect(qAlpha(img.pixel(0, 0)) == 0 &&
                         qAlpha(img.pixel(sz - 1, 0)) == 0 &&
                         qAlpha(img.pixel(0, sz - 1)) == 0 &&
                         qAlpha(img.pixel(sz - 1, sz - 1)) == 0,
                     "Outer corners of squircle icon must remain fully transparent");

        // Opaque deep-indigo squircle interior
        const QRgb tilePx = img.pixel(sz * 20 / 100, sz * 20 / 100);
        ok &= expect(qAlpha(tilePx) == 255 && qBlue(tilePx) > qRed(tilePx) && qRed(tilePx) < 80,
                     "Squircle interior must be opaque deep indigo");

        if (sz >= 32) {
            // Coral-orange Left Ribbon Leg
            const QRgb leftLegPx = img.pixel(sz * 33 / 100, sz * 65 / 100);
            ok &= expect(qAlpha(leftLegPx) == 255 && qRed(leftLegPx) > 200 &&
                             qGreen(leftLegPx) > 70 && qGreen(leftLegPx) < 140 &&
                             qBlue(leftLegPx) < 100,
                         "Left ribbon leg must sample vibrant coral-orange");

            // Warm gold-amber Right Ribbon Leg
            const QRgb rightLegPx = img.pixel(sz * 67 / 100, sz * 65 / 100);
            ok &= expect(qAlpha(rightLegPx) == 255 && qRed(rightLegPx) > 220 &&
                             qGreen(rightLegPx) > 140 && qBlue(rightLegPx) < 60,
                         "Right ribbon leg must sample warm gold-amber");

            // Deep-indigo negative-space center triangle
            const QRgb holePx = img.pixel(sz * 50 / 100, sz * 53 / 100);
            ok &= expect(qAlpha(holePx) == 255 && qBlue(holePx) > qRed(holePx) && qRed(holePx) < 80,
                         "Negative-space center triangle must show deep indigo background");
        }

        if (sz >= 64) {
            // Folded crossbar wedge (warm amber between legs)
            const QRgb crossPx = img.pixel(sz * 56 / 100, sz * 63 / 100);
            ok &= expect(qAlpha(crossPx) == 255 && qRed(crossPx) > 200 &&
                             qGreen(crossPx) > 130 && qBlue(crossPx) < 50,
                         "Lower crossbar wedge must sample warm amber");
        }
    }

    return ok;
}

bool verifyIcoBytes(const QByteArray& ico, const char* label, bool strictExact) {
    bool ok = true;
    if (!expect(ico.size() >= 6, "ICO file must be at least 6 bytes")) {
        return false;
    }

    const std::uint16_t reserved = readU16Le(ico, 0);
    const std::uint16_t type = readU16Le(ico, 2);
    const std::uint16_t count = readU16Le(ico, 4);

    ok &= expect(reserved == 0u, "ICONDIR.idReserved must be 0");
    ok &= expect(type == 1u, "ICONDIR.idType must be 1 (ICO)");
    ok &= expect(count == kAppIconSizes.size(), "ICONDIR.idCount must match kAppIconSizes");
    if (!ok) {
        std::cerr << "  in " << label << '\n';
        return false;
    }

    const qsizetype dirEnd = 6 + static_cast<qsizetype>(count) * 16;
    if (!expect(ico.size() >= dirEnd, "ICO buffer truncated inside ICONDIRENTRY table")) {
        return false;
    }

    for (std::size_t i = 0; i < kAppIconSizes.size(); ++i) {
        const int sz = kAppIconSizes[i];
        const qsizetype entryOff = 6 + static_cast<qsizetype>(i) * 16;

        const auto bWidth = static_cast<std::uint8_t>(ico[entryOff]);
        const auto bHeight = static_cast<std::uint8_t>(ico[entryOff + 1]);
        const std::uint16_t wPlanes = readU16Le(ico, entryOff + 4);
        const std::uint16_t wBitCount = readU16Le(ico, entryOff + 6);
        const std::uint32_t bytesInRes = readU32Le(ico, entryOff + 8);
        const std::uint32_t imgOffset = readU32Le(ico, entryOff + 12);

        const auto expectedDimByte = static_cast<std::uint8_t>(sz >= 256 ? 0 : sz);
        ok &= expect(bWidth == expectedDimByte && bHeight == expectedDimByte,
                     "ICONDIRENTRY bWidth/bHeight must match size (0 for 256)");
        ok &= expect(wPlanes == 1u && wBitCount == 32u,
                     "ICONDIRENTRY planes/bitCount must be 1 / 32");
        ok &= expect(static_cast<std::uint64_t>(imgOffset) + bytesInRes <=
                         static_cast<std::uint64_t>(ico.size()),
                     "ICONDIRENTRY payload range must stay inside ICO buffer");
        if (!ok) {
            std::cerr << "  frame size=" << sz << " in " << label << '\n';
            return false;
        }

        const QByteArray payload =
            ico.mid(static_cast<qsizetype>(imgOffset), static_cast<qsizetype>(bytesInRes));
        const QImage expected = renderAppIconImage(sz).convertToFormat(QImage::Format_ARGB32);

        if (sz <= 48) {
            const std::uint32_t andRowBytes = static_cast<std::uint32_t>(((sz + 31) / 32) * 4);
            const std::uint32_t expectedBytes =
                40u + static_cast<std::uint32_t>(sz * sz * 4) +
                andRowBytes * static_cast<std::uint32_t>(sz);

            ok &= expect(bytesInRes == expectedBytes, "DIB frame byte length must match exact size");
            ok &= expect(readU32Le(payload, 0) == 40u, "BITMAPINFOHEADER biSize must be 40");
            ok &= expect(readI32Le(payload, 4) == sz, "BITMAPINFOHEADER biWidth must match sz");
            ok &= expect(readI32Le(payload, 8) == sz * 2,
                         "BITMAPINFOHEADER biHeight must be sz * 2 (XOR + AND)");
            ok &= expect(readU16Le(payload, 12) == 1u, "BITMAPINFOHEADER biPlanes must be 1");
            ok &= expect(readU16Le(payload, 14) == 32u, "BITMAPINFOHEADER biBitCount must be 32");
            ok &= expect(readU32Le(payload, 16) == 0u,
                         "BITMAPINFOHEADER biCompression must be BI_RGB (0)");
            if (!ok) {
                std::cerr << "  DIB header mismatch for size=" << sz << " in " << label << '\n';
                return false;
            }

            // Decode bottom-up straight BGRA pixels & verify bottom-up DWORD-aligned 1-bpp AND mask
            QImage decodedDib(sz, sz, QImage::Format_ARGB32);
            const qsizetype xorBase = 40;
            const qsizetype andBase = 40 + static_cast<qsizetype>(sz) * sz * 4;
            for (int y = 0; y < sz; ++y) {
                const int dibRow = sz - 1 - y;
                const auto* expRow = reinterpret_cast<const QRgb*>(expected.constScanLine(y));
                auto* decRow = reinterpret_cast<QRgb*>(decodedDib.scanLine(y));
                const qsizetype xorRowOff = xorBase + static_cast<qsizetype>(dibRow) * sz * 4;
                const qsizetype andRowOff =
                    andBase + static_cast<qsizetype>(dibRow) * static_cast<qsizetype>(andRowBytes);

                for (int x = 0; x < sz; ++x) {
                    const qsizetype pxOff = xorRowOff + static_cast<qsizetype>(x) * 4;
                    const auto b = static_cast<std::uint8_t>(payload[pxOff]);
                    const auto g = static_cast<std::uint8_t>(payload[pxOff + 1]);
                    const auto r = static_cast<std::uint8_t>(payload[pxOff + 2]);
                    const auto a = static_cast<std::uint8_t>(payload[pxOff + 3]);
                    const QRgb dibPx = qRgba(r, g, b, a);
                    decRow[x] = dibPx;

                    if (strictExact && dibPx != expRow[x]) {
                        std::cerr << "FAIL: DIB pixel mismatch at (" << x << "," << y
                                  << ") for size=" << sz << " in " << label << '\n';
                        return false;
                    }

                    const auto maskByte =
                        static_cast<std::uint8_t>(payload[andRowOff + (x >> 3)]);
                    const bool maskBit = (maskByte & (0x80u >> (x & 7))) != 0u;
                    const bool expectedMaskBit =
                        strictExact ? (qAlpha(expRow[x]) == 0) : (a == 0u);
                    if (maskBit != expectedMaskBit) {
                        std::cerr << "FAIL: AND mask mismatch at (" << x << "," << y
                                  << ") for size=" << sz << " in " << label << '\n';
                        return false;
                    }
                }
            }

            if (!strictExact && !imagesMatchCrossIsa(decodedDib, expected, label, sz)) {
                return false;
            }
        } else {
            static constexpr unsigned char kPngSig[8] = {
                0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
            ok &= expect(payload.size() > 8 && std::memcmp(payload.constData(), kPngSig, 8) == 0,
                         "Large ICO frame (>= 64 px) must carry a valid PNG signature");
            const QImage decoded = QImage::fromData(payload, "PNG");
            if (strictExact) {
                ok &= expect(imagesMatchExact(decoded, expected),
                             "Decoded PNG ICO frame must match renderAppIconImage() pixel-for-pixel");
            } else {
                ok &= imagesMatchCrossIsa(decoded, expected, label, sz);
            }
            if (!ok) {
                std::cerr << "  PNG frame mismatch for size=" << sz << " in " << label << '\n';
                return false;
            }
        }
    }

    return ok;
}

int regenerateAssets(const std::filesystem::path& icoPath, const std::filesystem::path& pngPath) {
    const QByteArray icoBytes = encodeWindowsIco();
    if (!verifyIcoBytes(icoBytes, "regenerated ICO", true)) {
        return EXIT_FAILURE;
    }
    if (!writeFileBytes(icoPath, icoBytes)) {
        std::cerr << "FAIL: Unable to write ICO to " << icoPath.string() << '\n';
        return EXIT_FAILURE;
    }

    const QImage pngImg = renderAppIconImage(256).convertToFormat(QImage::Format_ARGB32);
    if (pngImg.isNull()) {
        std::cerr << "FAIL: Failed to render 256x256 PNG\n";
        return EXIT_FAILURE;
    }

    std::error_code ec;
    if (pngPath.has_parent_path()) {
        std::filesystem::create_directories(pngPath.parent_path(), ec);
    }
    if (!pngImg.save(QString::fromStdWString(pngPath.wstring()), "PNG")) {
        std::cerr << "FAIL: Unable to save PNG to " << pngPath.string() << '\n';
        return EXIT_FAILURE;
    }

    std::cout << "Regenerated ICO (" << icoBytes.size() << " bytes): " << icoPath.string() << '\n';
    std::cout << "Regenerated 256x256 PNG: " << pngPath.string() << '\n';
    return EXIT_SUCCESS;
}

} // namespace

int main(int argc, char* argv[]) {
    // Safeguard 2: strictly headless QCoreApplication (zero QPixmap / QPA display dependency).
    QCoreApplication app(argc, argv);

    if (argc == 4 && std::string(argv[1]) == "--regenerate") {
        return regenerateAssets(std::filesystem::path(argv[2]), std::filesystem::path(argv[3]));
    }

    bool ok = true;
    ok &= testRenderSanity();

    const QByteArray memIco = encodeWindowsIco();
    ok &= verifyIcoBytes(memIco, "in-memory encodeWindowsIco()", true);

#ifdef AIDIEDIEPASTE_SOURCE_DIR
    const std::filesystem::path repoRoot(AIDIEDIEPASTE_SOURCE_DIR);
    const std::filesystem::path checkedInIco = repoRoot / "resources" / "icons" / "Aidiediepaste.ico";
    QByteArray diskIco;
    if (expect(readFileBytes(checkedInIco, diskIco),
               "Checked-in resources/icons/Aidiediepaste.ico must exist and be readable")) {
        ok &= verifyIcoBytes(diskIco, "checked-in resources/icons/Aidiediepaste.ico", false);
    } else {
        ok = false;
    }

    const std::filesystem::path checkedInPng =
        repoRoot / "docs" / "assets" / "aidiediepaste-icon.png";
    QByteArray diskPng;
    if (expect(readFileBytes(checkedInPng, diskPng),
               "Checked-in docs/assets/aidiediepaste-icon.png must exist and be readable")) {
        const QImage decodedPng = QImage::fromData(diskPng, "PNG");
        const QImage expected256 = renderAppIconImage(256).convertToFormat(QImage::Format_ARGB32);
        ok &= imagesMatchCrossIsa(
            decodedPng, expected256, "checked-in docs/assets/aidiediepaste-icon.png", 256);
    } else {
        ok = false;
    }
#endif

    if (!ok) {
        return EXIT_FAILURE;
    }

    std::cout << "All app icon rendering and ICO/PNG parity tests passed ("
              << kAppIconSizes.size() << " sizes verified).\n";
    return EXIT_SUCCESS;
}
