#pragma once

#include "core/capture/GeometryTypes.h"

#include <QImage>

#include <unordered_map>

namespace aidiediepaste::ui {

// Lazily computes and caches block-averaged pixelated offscreen images keyed by blockSizePx.
// Uses Euclidean floor division aligned to global physical coordinates so negative monitor
// origins never produce a double-wide seam across x=0 or y=0.
class MosaicCache {
public:
    [[nodiscard]] const QImage* getOrBuild(const QImage& baseImage,
                                           int blockSizePx,
                                           core::PhysicalPoint surfaceOriginPhys);
    void clear() noexcept;
    [[nodiscard]] bool empty() const noexcept { return cache_.empty(); }

private:
    [[nodiscard]] static QImage buildPixelatedImage(const QImage& baseImage,
                                                    int blockSizePx,
                                                    core::PhysicalPoint surfaceOriginPhys);

    std::unordered_map<int, QImage> cache_;
};

} // namespace aidiediepaste::ui
