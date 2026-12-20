#include "core/ocr/DbNetPostProcessor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace aidiediepaste::core {
namespace {

[[nodiscard]] int roundUpTo32(int value) noexcept {
    if (value <= 32) {
        return 32;
    }
    return ((value + 31) / 32) * 32;
}

} // namespace

DbNetInputSpec computeDetInputDimensions(int srcW, int srcH, int maxSideLen) noexcept {
    if (srcW <= 0 || srcH <= 0) {
        return {};
    }

    const int safeMaxSide = std::max(32, maxSideLen);
    const int maxSide = std::max(srcW, srcH);
    const float scale = (maxSide > safeMaxSide)
        ? (static_cast<float>(safeMaxSide) / static_cast<float>(maxSide))
        : 1.0f;

    const int scaledW = std::max(1, static_cast<int>(std::lround(static_cast<double>(srcW) * scale)));
    const int scaledH = std::max(1, static_cast<int>(std::lround(static_cast<double>(srcH) * scale)));

    return DbNetInputSpec{
        .scaledWidth = scaledW,
        .scaledHeight = scaledH,
        .paddedWidth = roundUpTo32(scaledW),
        .paddedHeight = roundUpTo32(scaledH),
        .scale = scale,
    };
}

std::vector<DetectedTextBox> extractDbNetTextBoxes(std::span<const float> probMap,
                                                   int mapW,
                                                   int mapH,
                                                   int validMapW,
                                                   int validMapH,
                                                   int origW,
                                                   int origH,
                                                   const DbNetParams& params) {
    std::vector<DetectedTextBox> results;
    if (mapW <= 0 || mapH <= 0 || origW <= 0 || origH <= 0) {
        return results;
    }

    const std::size_t expectedSize =
        static_cast<std::size_t>(mapW) * static_cast<std::size_t>(mapH);
    if (probMap.size() < expectedSize) {
        return results;
    }

    const int scanW = std::clamp(validMapW, 1, mapW);
    const int scanH = std::clamp(validMapH, 1, mapH);
    const float invScaleX = static_cast<float>(origW) / static_cast<float>(scanW);
    const float invScaleY = static_cast<float>(origH) / static_cast<float>(scanH);
    const int maxCands = std::max(1, params.maxCandidates);
    const int minSide = std::max(1, params.minBoxSidePx);

    std::vector<std::uint8_t> visited(
        static_cast<std::size_t>(scanW) * static_cast<std::size_t>(scanH), 0);
    std::vector<int> bfsQueue;
    bfsQueue.reserve(512);

    constexpr std::array<int, 8> kDx = {-1, 0, 1, -1, 1, -1, 0, 1};
    constexpr std::array<int, 8> kDy = {-1, -1, -1, 0, 0, 1, 1, 1};

    for (int y = 0; y < scanH; ++y) {
        const std::size_t rowMapOffset = static_cast<std::size_t>(y) * static_cast<std::size_t>(mapW);
        const std::size_t rowVisitOffset =
            static_cast<std::size_t>(y) * static_cast<std::size_t>(scanW);
        for (int x = 0; x < scanW; ++x) {
            if (visited[rowVisitOffset + static_cast<std::size_t>(x)] != 0) {
                continue;
            }
            if (probMap[rowMapOffset + static_cast<std::size_t>(x)] < params.binarizeThreshold) {
                continue;
            }

            visited[rowVisitOffset + static_cast<std::size_t>(x)] = 1;
            bfsQueue.clear();
            bfsQueue.push_back(y * scanW + x);

            int minX = x;
            int maxX = x;
            int minY = y;
            int maxY = y;

            std::size_t head = 0;
            while (head < bfsQueue.size()) {
                const int packed = bfsQueue[head++];
                const int cy = packed / scanW;
                const int cx = packed - cy * scanW;

                minX = std::min(minX, cx);
                maxX = std::max(maxX, cx);
                minY = std::min(minY, cy);
                maxY = std::max(maxY, cy);

                for (std::size_t d = 0; d < 8; ++d) {
                    const int nx = cx + kDx[d];
                    const int ny = cy + kDy[d];
                    if (nx < 0 || nx >= scanW || ny < 0 || ny >= scanH) {
                        continue;
                    }
                    const std::size_t nVisitIdx =
                        static_cast<std::size_t>(ny) * static_cast<std::size_t>(scanW) +
                        static_cast<std::size_t>(nx);
                    if (visited[nVisitIdx] != 0) {
                        continue;
                    }
                    const std::size_t nMapIdx =
                        static_cast<std::size_t>(ny) * static_cast<std::size_t>(mapW) +
                        static_cast<std::size_t>(nx);
                    if (probMap[nMapIdx] < params.binarizeThreshold) {
                        continue;
                    }
                    visited[nVisitIdx] = 1;
                    bfsQueue.push_back(ny * scanW + nx);
                }
            }

            const int bw = maxX - minX + 1;
            const int bh = maxY - minY + 1;
            if (bw < 2 || bh < 2 || std::max(bw, bh) < minSide) {
                continue;
            }

            // Compute box_score_fast: mean probability inside the tight component bounding box.
            double scoreSum = 0.0;
            for (int py = minY; py <= maxY; ++py) {
                const std::size_t pRow =
                    static_cast<std::size_t>(py) * static_cast<std::size_t>(mapW);
                for (int px = minX; px <= maxX; ++px) {
                    scoreSum += static_cast<double>(probMap[pRow + static_cast<std::size_t>(px)]);
                }
            }
            const float boxScore =
                static_cast<float>(scoreSum / static_cast<double>(bw * bh));
            if (boxScore < params.boxScoreThreshold) {
                continue;
            }

            // DBNet unclip expansion: d = (area * unclipRatio) / perimeter.
            // Empirically verified against ch_PP-OCRv4_det/rec: using the tight box area bw * bh
            // with unclipRatio = 1.60 preserves the top/bottom quiet margin expected by PP-OCRv4 rec.
            const float area = static_cast<float>(bw) * static_cast<float>(bh);
            const float perimeter = 2.0f * (static_cast<float>(bw) + static_cast<float>(bh));
            const float dist =
                (perimeter > 0.0f) ? ((area * params.unclipRatio) / perimeter) : 0.0f;

            const float expMinX = static_cast<float>(minX) - dist;
            const float expMinY = static_cast<float>(minY) - dist;
            const float expMaxX = static_cast<float>(maxX + 1) + dist;
            const float expMaxY = static_cast<float>(maxY + 1) + dist;

            const int origX0 =
                std::clamp(static_cast<int>(std::floor(expMinX * invScaleX)), 0, origW);
            const int origY0 =
                std::clamp(static_cast<int>(std::floor(expMinY * invScaleY)), 0, origH);
            const int origX1 =
                std::clamp(static_cast<int>(std::ceil(expMaxX * invScaleX)), 0, origW);
            const int origY1 =
                std::clamp(static_cast<int>(std::ceil(expMaxY * invScaleY)), 0, origH);

            if (origX1 - origX0 < 2 || origY1 - origY0 < 2) {
                continue;
            }

            results.push_back(DetectedTextBox{
                .x = origX0,
                .y = origY0,
                .width = origX1 - origX0,
                .height = origY1 - origY0,
                .score = boxScore,
            });
            if (static_cast<int>(results.size()) >= maxCands) {
                return results;
            }
        }
    }

    return results;
}

std::vector<std::vector<DetectedTextBox>> groupAndSortTextBoxes(
    std::vector<DetectedTextBox> boxes) {
    boxes.erase(std::remove_if(boxes.begin(),
                               boxes.end(),
                               [](const DetectedTextBox& b) { return b.isEmpty(); }),
                boxes.end());

    std::sort(boxes.begin(), boxes.end(), [](const DetectedTextBox& a, const DetectedTextBox& b) {
        if (a.centerY() != b.centerY()) {
            return a.centerY() < b.centerY();
        }
        return a.x < b.x;
    });

    struct LineBucket {
        std::vector<DetectedTextBox> items;
        float centerYSum = 0.0f;
        float heightSum = 0.0f;

        [[nodiscard]] float avgCenterY() const noexcept {
            return centerYSum / static_cast<float>(items.size());
        }
        [[nodiscard]] float avgHeight() const noexcept {
            return heightSum / static_cast<float>(items.size());
        }
    };

    std::vector<LineBucket> buckets;
    for (const auto& box : boxes) {
        std::size_t bestIdx = buckets.size();
        float bestDiff = std::numeric_limits<float>::max();

        for (std::size_t i = 0; i < buckets.size(); ++i) {
            const float diff = std::abs(box.centerY() - buckets[i].avgCenterY());
            const float minH =
                std::min(static_cast<float>(box.height), buckets[i].avgHeight());
            if (diff <= 0.5f * minH && diff < bestDiff) {
                bestDiff = diff;
                bestIdx = i;
            }
        }

        if (bestIdx == buckets.size()) {
            LineBucket bucket;
            bucket.centerYSum = box.centerY();
            bucket.heightSum = static_cast<float>(box.height);
            bucket.items.push_back(box);
            buckets.push_back(std::move(bucket));
        } else {
            buckets[bestIdx].centerYSum += box.centerY();
            buckets[bestIdx].heightSum += static_cast<float>(box.height);
            buckets[bestIdx].items.push_back(box);
        }
    }

    std::sort(buckets.begin(), buckets.end(), [](const LineBucket& a, const LineBucket& b) {
        return a.avgCenterY() < b.avgCenterY();
    });

    std::vector<std::vector<DetectedTextBox>> lines;
    lines.reserve(buckets.size());
    for (auto& bucket : buckets) {
        std::sort(bucket.items.begin(),
                  bucket.items.end(),
                  [](const DetectedTextBox& a, const DetectedTextBox& b) {
                      if (a.x != b.x) {
                          return a.x < b.x;
                      }
                      return a.y < b.y;
                  });
        lines.push_back(std::move(bucket.items));
    }

    return lines;
}

} // namespace aidiediepaste::core
