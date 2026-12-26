#include "core/ocr/OcrOverlayLayout.h"

#include "core/ocr/OcrTextPostProcessor.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <string_view>

namespace aidiediepaste::core {
namespace {

constexpr double kMinLineHeightRatio = 0.65;
constexpr double kMaxLineHeightRatio = 1.55;
constexpr double kMaxVerticalGapRatio = 0.65;
constexpr double kMaxVerticalOverlapRatio = 0.35;
constexpr double kMinHorizontalOverlapRatio = 0.30;
constexpr int kMinHorizontalMergeGapPx = 24;

[[nodiscard]] std::string_view trimAsciiWs(std::string_view sv) noexcept {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front())) != 0) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back())) != 0) {
        sv.remove_suffix(1);
    }
    return sv;
}

[[nodiscard]] PhysicalRect clampRectToImage(PhysicalRect r, int imgW, int imgH) noexcept {
    if (r.isEmpty() || imgW <= 0 || imgH <= 0) {
        return {};
    }
    const int x1 = std::clamp(r.left(), 0, imgW);
    const int y1 = std::clamp(r.top(), 0, imgH);
    const int x2 = std::clamp(r.right(), 0, imgW);
    const int y2 = std::clamp(r.bottom(), 0, imgH);
    if (x2 <= x1 || y2 <= y1) {
        return {};
    }
    return {x1, y1, x2 - x1, y2 - y1};
}

[[nodiscard]] int horizontalOverlapPx(PhysicalRect a, PhysicalRect b) noexcept {
    return std::min(a.right(), b.right()) - std::max(a.left(), b.left());
}

} // namespace

std::vector<OcrTextLineBox> mergeAdjacentRowBoxes(std::span<const OcrTextLineBox> rowBoxes) {
    std::vector<OcrTextLineBox> valid;
    valid.reserve(rowBoxes.size());
    for (const auto& box : rowBoxes) {
        const std::string_view trimmed = trimAsciiWs(box.text);
        if (!box.bounds.isEmpty() && !trimmed.empty()) {
            valid.push_back(OcrTextLineBox{
                .bounds = box.bounds,
                .text = std::string(trimmed),
            });
        }
    }
    if (valid.empty()) {
        return {};
    }

    std::sort(valid.begin(), valid.end(), [](const OcrTextLineBox& a, const OcrTextLineBox& b) {
        if (a.bounds.left() != b.bounds.left()) {
            return a.bounds.left() < b.bounds.left();
        }
        return a.bounds.top() < b.bounds.top();
    });

    std::vector<OcrTextLineBox> merged;
    merged.reserve(valid.size());

    PhysicalRect groupBounds = valid.front().bounds;
    int prevHeight = std::max(1, valid.front().bounds.height);
    int prevRight = valid.front().bounds.right();
    int heightSum = prevHeight;
    std::vector<std::string> groupSegs;
    std::vector<int> groupGaps;
    groupSegs.push_back(std::move(valid.front().text));

    const auto flushGroup = [&]() {
        if (groupSegs.empty()) {
            return;
        }
        const int avgH = std::max(1, heightSum / static_cast<int>(groupSegs.size()));
        std::string joined = joinOcrLineSegments(groupSegs, groupGaps, avgH);
        if (!joined.empty() && !groupBounds.isEmpty()) {
            merged.push_back(OcrTextLineBox{
                .bounds = groupBounds,
                .text = std::move(joined),
            });
        }
        groupSegs.clear();
        groupGaps.clear();
        heightSum = 0;
    };

    for (std::size_t i = 1U; i < valid.size(); ++i) {
        auto& next = valid[i];
        const int nextH = std::max(1, next.bounds.height);
        const int gapX = next.bounds.left() - prevRight;
        const int maxMergeGap = std::max(
            static_cast<int>(std::lround(2.0 * static_cast<double>(std::min(prevHeight, nextH)))),
            kMinHorizontalMergeGapPx);

        if (gapX <= maxMergeGap) {
            groupGaps.push_back(std::max(0, gapX));
            groupSegs.push_back(std::move(next.text));
            groupBounds = groupBounds.united(next.bounds);
            heightSum += nextH;
            prevHeight = nextH;
            prevRight = std::max(prevRight, next.bounds.right());
        } else {
            flushGroup();
            groupBounds = next.bounds;
            prevHeight = nextH;
            prevRight = next.bounds.right();
            heightSum = nextH;
            groupSegs.push_back(std::move(next.text));
        }
    }
    flushGroup();

    return merged;
}

std::vector<OverlayParagraphBlock> groupOcrLinesForOverlay(
    std::span<const OcrTextLineBox> lines,
    int imageWidth,
    int imageHeight) {
    if (lines.empty() || imageWidth <= 0 || imageHeight <= 0) {
        return {};
    }

    std::vector<OcrTextLineBox> cleaned;
    cleaned.reserve(lines.size());
    for (const auto& line : lines) {
        const PhysicalRect clamped = clampRectToImage(line.bounds, imageWidth, imageHeight);
        const std::string_view trimmed = trimAsciiWs(line.text);
        if (!clamped.isEmpty() && !trimmed.empty()) {
            cleaned.push_back(OcrTextLineBox{
                .bounds = clamped,
                .text = std::string(trimmed),
            });
        }
    }
    if (cleaned.empty()) {
        return {};
    }

    std::sort(cleaned.begin(), cleaned.end(), [](const OcrTextLineBox& a, const OcrTextLineBox& b) {
        if (a.bounds.top() != b.bounds.top()) {
            return a.bounds.top() < b.bounds.top();
        }
        return a.bounds.left() < b.bounds.left();
    });

    struct WorkingParagraph {
        PhysicalRect bounds;
        PhysicalRect lastLineBounds;
        std::vector<std::string> lineTexts;
        int heightSum = 0;
        int lineCount = 0;
    };

    std::vector<WorkingParagraph> paragraphs;
    paragraphs.reserve(cleaned.size());

    for (std::size_t li = 0; li < cleaned.size(); ++li) {
        const auto& line = cleaned[li];
        const int nextH = std::max(1, line.bounds.height);

        std::size_t bestParaIdx = std::numeric_limits<std::size_t>::max();
        int bestGapAbs = std::numeric_limits<int>::max();
        double bestOverlapRatio = -1.0;

        for (std::size_t pi = 0; pi < paragraphs.size(); ++pi) {
            const auto& para = paragraphs[pi];
            const int lastH = std::max(1, para.lastLineBounds.height);
            const int minH = std::min(lastH, nextH);
            const int maxH = std::max(lastH, nextH);

            // 1. Line-height compatibility (keeps headings separate from body text).
            const double hRatio = static_cast<double>(nextH) / static_cast<double>(lastH);
            if (hRatio < kMinLineHeightRatio || hRatio > kMaxLineHeightRatio) {
                continue;
            }

            // 2. Vertical gap compatibility (allows tiny descender touch, separates paragraphs & columns).
            const int gapY = line.bounds.top() - para.lastLineBounds.bottom();
            const int minAllowedGap = -static_cast<int>(std::lround(kMaxVerticalOverlapRatio * minH));
            const int maxAllowedGap = static_cast<int>(std::lround(kMaxVerticalGapRatio * maxH));
            if (gapY < minAllowedGap || gapY > maxAllowedGap) {
                continue;
            }

            // 3. Horizontal column overlap + alignment (never merges across 2 columns).
            const int overlapX = horizontalOverlapPx(para.bounds, line.bounds);
            if (overlapX <= 0) {
                continue;
            }
            const int minW = std::max(1, std::min(para.bounds.width, line.bounds.width));
            const double overlapRatio = static_cast<double>(overlapX) / static_cast<double>(minW);
            if (overlapRatio < kMinHorizontalOverlapRatio) {
                continue;
            }

            const int leftDiff = std::abs(line.bounds.left() - para.bounds.left());
            const int leftTol = std::max(static_cast<int>(std::lround(2.2 * maxH)), 32);
            const bool leftAligned = (leftDiff <= leftTol);

            const int centerDiff2x = std::abs((line.bounds.left() + line.bounds.right()) -
                                              (para.bounds.left() + para.bounds.right()));
            const int centerTol2x = std::max(static_cast<int>(std::lround(3.6 * maxH)), 56);
            const bool centerAligned = (centerDiff2x <= centerTol2x);

            const bool withinSpan = (line.bounds.left() >= para.bounds.left() - maxH) &&
                                    (line.bounds.right() <= para.bounds.right() + maxH);
            if (!leftAligned && !centerAligned && !withinSpan) {
                continue;
            }

            // 4. Non-collision guard: merging must not swallow an unrelated column or intermediate item.
            const PhysicalRect candidateBounds = para.bounds.united(line.bounds);
            bool collides = false;
            for (std::size_t pj = 0; pj < paragraphs.size(); ++pj) {
                if (pj == pi) {
                    continue;
                }
                if (!candidateBounds.intersected(paragraphs[pj].bounds).isEmpty()) {
                    collides = true;
                    break;
                }
            }
            if (!collides) {
                for (std::size_t lk = li + 1U; lk < cleaned.size(); ++lk) {
                    const PhysicalRect otherRect = cleaned[lk].bounds;
                    if (otherRect.top() > candidateBounds.bottom()) {
                        break;
                    }
                    if (!candidateBounds.intersected(otherRect).isEmpty()) {
                        const int otherOverlap = horizontalOverlapPx(para.bounds, otherRect);
                        const int otherMinW =
                            std::max(1, std::min(para.bounds.width, otherRect.width));
                        if (otherOverlap <= 0 ||
                            static_cast<double>(otherOverlap) / static_cast<double>(otherMinW) <
                                kMinHorizontalOverlapRatio) {
                            collides = true;
                            break;
                        }
                    }
                }
            }
            if (collides) {
                continue;
            }

            const int gapAbs = std::abs(gapY);
            if (bestParaIdx == std::numeric_limits<std::size_t>::max() ||
                gapAbs < bestGapAbs ||
                (gapAbs == bestGapAbs && overlapRatio > bestOverlapRatio)) {
                bestParaIdx = pi;
                bestGapAbs = gapAbs;
                bestOverlapRatio = overlapRatio;
            }
        }

        if (bestParaIdx != std::numeric_limits<std::size_t>::max()) {
            auto& para = paragraphs[bestParaIdx];
            para.bounds = para.bounds.united(line.bounds);
            para.lastLineBounds = line.bounds;
            para.lineTexts.push_back(line.text);
            para.heightSum += nextH;
            ++para.lineCount;
        } else {
            WorkingParagraph wp;
            wp.bounds = line.bounds;
            wp.lastLineBounds = line.bounds;
            wp.lineTexts.push_back(line.text);
            wp.heightSum = nextH;
            wp.lineCount = 1;
            paragraphs.push_back(std::move(wp));
        }
    }

    std::vector<OverlayParagraphBlock> blocks;
    blocks.reserve(paragraphs.size());
    for (const auto& para : paragraphs) {
        std::string joined = joinOcrLineSegments(para.lineTexts);
        if (joined.empty() || para.bounds.isEmpty() || para.lineCount <= 0) {
            continue;
        }
        blocks.push_back(OverlayParagraphBlock{
            .bounds = para.bounds,
            .sourceText = std::move(joined),
            .lineCount = para.lineCount,
            .averageLineHeightPx = std::max(1, para.heightSum / para.lineCount),
        });
    }

    if (blocks.size() > kMaxOverlayBlocks) {
        // Keep the most visually prominent blocks when an ultra-dense page exceeds the cap,
        // then restore natural top-to-bottom reading order.
        std::nth_element(blocks.begin(),
                         blocks.begin() + static_cast<std::ptrdiff_t>(kMaxOverlayBlocks),
                         blocks.end(),
                         [](const OverlayParagraphBlock& a, const OverlayParagraphBlock& b) {
                             return a.bounds.area() > b.bounds.area();
                         });
        blocks.resize(kMaxOverlayBlocks);
    }

    std::sort(blocks.begin(),
              blocks.end(),
              [](const OverlayParagraphBlock& a, const OverlayParagraphBlock& b) {
                  if (a.bounds.top() != b.bounds.top()) {
                      return a.bounds.top() < b.bounds.top();
                  }
                  return a.bounds.left() < b.bounds.left();
              });

    return blocks;
}

} // namespace aidiediepaste::core
