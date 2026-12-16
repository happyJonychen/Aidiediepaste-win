#include "ui/MosaicCache.h"

#include "core/annotation/AnnotationTypes.h"

#include <algorithm>
#include <cstdint>

namespace aidiediepaste::ui {

const QImage* MosaicCache::getOrBuild(const QImage& baseImage,
                                      int blockSizePx,
                                      core::PhysicalPoint surfaceOriginPhys) {
    if (baseImage.isNull() || baseImage.width() <= 0 || baseImage.height() <= 0) {
        return nullptr;
    }

    const int block = std::clamp(blockSizePx, 4, 64);
    const auto it = cache_.find(block);
    if (it != cache_.end()) {
        return &it->second;
    }

    QImage pixelated = buildPixelatedImage(baseImage, block, surfaceOriginPhys);
    if (pixelated.isNull()) {
        return nullptr;
    }

    auto [insertedIt, inserted] = cache_.emplace(block, std::move(pixelated));
    (void)inserted;
    return &insertedIt->second;
}

void MosaicCache::clear() noexcept {
    cache_.clear();
}

QImage MosaicCache::buildPixelatedImage(const QImage& baseImage,
                                        int blockSizePx,
                                        core::PhysicalPoint surfaceOriginPhys) {
    const QImage src =
        (baseImage.format() == QImage::Format_RGB32 ||
         baseImage.format() == QImage::Format_ARGB32 ||
         baseImage.format() == QImage::Format_ARGB32_Premultiplied)
            ? baseImage
            : baseImage.convertToFormat(QImage::Format_ARGB32);

    const int w = src.width();
    const int h = src.height();
    const bool forceOpaque = (src.format() == QImage::Format_RGB32);

    QImage out(w, h, QImage::Format_ARGB32);
    if (out.isNull()) {
        return {};
    }

    const int ox = surfaceOriginPhys.x;
    const int oy = surfaceOriginPhys.y;
    const int bxStart = core::floorDiv(ox, blockSizePx);
    const int bxEnd = core::floorDiv(ox + w - 1, blockSizePx);
    const int byStart = core::floorDiv(oy, blockSizePx);
    const int byEnd = core::floorDiv(oy + h - 1, blockSizePx);

    for (int by = byStart; by <= byEnd; ++by) {
        const int globalY1 = by * blockSizePx;
        const int globalY2 = globalY1 + blockSizePx;
        const int ly1 = std::max(0, globalY1 - oy);
        const int ly2 = std::min(h, globalY2 - oy);
        if (ly2 <= ly1) {
            continue;
        }

        for (int bx = bxStart; bx <= bxEnd; ++bx) {
            const int globalX1 = bx * blockSizePx;
            const int globalX2 = globalX1 + blockSizePx;
            const int lx1 = std::max(0, globalX1 - ox);
            const int lx2 = std::min(w, globalX2 - ox);
            if (lx2 <= lx1) {
                continue;
            }

            std::uint64_t sumR = 0;
            std::uint64_t sumG = 0;
            std::uint64_t sumB = 0;
            std::uint64_t sumA = 0;
            std::uint64_t count = 0;

            for (int y = ly1; y < ly2; ++y) {
                const auto* row = reinterpret_cast<const std::uint32_t*>(src.constScanLine(y));
                for (int x = lx1; x < lx2; ++x) {
                    const std::uint32_t px = row[x];
                    const std::uint32_t a = forceOpaque ? 255u : ((px >> 24u) & 0xFFu);
                    sumA += a;
                    sumR += (px >> 16u) & 0xFFu;
                    sumG += (px >> 8u) & 0xFFu;
                    sumB += px & 0xFFu;
                    ++count;
                }
            }

            if (count == 0) {
                continue;
            }

            const std::uint32_t avgA = forceOpaque ? 255u : static_cast<std::uint32_t>(sumA / count);
            const std::uint32_t avgR = static_cast<std::uint32_t>(sumR / count);
            const std::uint32_t avgG = static_cast<std::uint32_t>(sumG / count);
            const std::uint32_t avgB = static_cast<std::uint32_t>(sumB / count);
            const std::uint32_t fillPixel =
                (avgA << 24u) | (avgR << 16u) | (avgG << 8u) | avgB;

            for (int y = ly1; y < ly2; ++y) {
                auto* dstRow = reinterpret_cast<std::uint32_t*>(out.scanLine(y));
                for (int x = lx1; x < lx2; ++x) {
                    dstRow[x] = fillPixel;
                }
            }
        }
    }

    return out;
}

} // namespace aidiediepaste::ui
