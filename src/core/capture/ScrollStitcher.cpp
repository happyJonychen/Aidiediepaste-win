#include "core/capture/ScrollStitcher.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <utility>

namespace aidiediepaste::core {
namespace {

constexpr int kRowSignatureSamples = 64;

struct ActiveXRange {
    int begin = 0;
    int end = 0;
};

[[nodiscard]] ActiveXRange computeActiveXRange(int width) noexcept {
    if (width >= 80) {
        const int xBegin = 4;
        // Standard Windows scrollbars span ~17 px (100% DPI) to ~34 px (200% DPI).
        const int rightMargin = std::clamp(width / 16, 22, 36);
        const int xEnd = std::max(xBegin + 16, width - rightMargin);
        return {xBegin, std::min(width, xEnd)};
    }
    return {0, width};
}

[[nodiscard]] inline const std::uint8_t* tightRowPtr(const std::vector<std::uint8_t>& buf,
                                                     int width,
                                                     int y) noexcept {
    return buf.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 4U;
}

[[nodiscard]] inline const std::uint8_t* viewRowPtr(const BgraFrameView& view, int y) noexcept {
    return view.data + static_cast<std::size_t>(y) * static_cast<std::size_t>(view.strideBytes);
}

void copyFrameTightOpaque(const BgraFrameView& frame, std::vector<std::uint8_t>& dst) {
    const std::size_t rowBytes = static_cast<std::size_t>(frame.width) * 4U;
    dst.resize(rowBytes * static_cast<std::size_t>(frame.height));
    for (int y = 0; y < frame.height; ++y) {
        const std::uint8_t* srcRow = viewRowPtr(frame, y);
        std::uint8_t* dstRow = dst.data() + static_cast<std::size_t>(y) * rowBytes;
        std::memcpy(dstRow, srcRow, rowBytes);
        for (int x = 0; x < frame.width; ++x) {
            dstRow[static_cast<std::size_t>(x) * 4U + 3U] = 0xFFU;
        }
    }
}

void appendTightRowsOpaque(std::vector<std::uint8_t>& dst,
                           const std::uint8_t* srcBase,
                           int width,
                           int startRow,
                           int rowCount) {
    if (rowCount <= 0 || width <= 0) {
        return;
    }
    const std::size_t rowBytes = static_cast<std::size_t>(width) * 4U;
    const std::size_t oldSize = dst.size();
    const std::size_t addBytes = rowBytes * static_cast<std::size_t>(rowCount);
    dst.resize(oldSize + addBytes);
    std::memcpy(dst.data() + oldSize,
                srcBase + static_cast<std::size_t>(startRow) * rowBytes,
                addBytes);
}

[[nodiscard]] float computeRowMeanAbsDiff(const std::uint8_t* rowA,
                                          const std::uint8_t* rowB,
                                          ActiveXRange xr,
                                          int stepX) noexcept {
    const int safeStep = std::max(1, stepX);
    std::uint64_t sum = 0;
    std::uint64_t count = 0;
    for (int x = xr.begin; x < xr.end; x += safeStep) {
        const std::size_t off = static_cast<std::size_t>(x) * 4U;
        sum += static_cast<std::uint64_t>(std::abs(static_cast<int>(rowA[off + 0U]) -
                                                   static_cast<int>(rowB[off + 0U])));
        sum += static_cast<std::uint64_t>(std::abs(static_cast<int>(rowA[off + 1U]) -
                                                   static_cast<int>(rowB[off + 1U])));
        sum += static_cast<std::uint64_t>(std::abs(static_cast<int>(rowA[off + 2U]) -
                                                   static_cast<int>(rowB[off + 2U])));
        ++count;
    }
    if (count == 0) {
        return 0.0f;
    }
    return static_cast<float>(static_cast<double>(sum) / static_cast<double>(count * 3U));
}

[[nodiscard]] bool areFramesIdentical(const std::vector<std::uint8_t>& prevTight,
                                      const std::vector<std::uint8_t>& currTight,
                                      int width,
                                      int height,
                                      ActiveXRange xr,
                                      float meanDiffThresh,
                                      float changedRatioThresh) noexcept {
    std::uint64_t totalDiff = 0;
    std::uint64_t changedPixels = 0;
    std::uint64_t sampleCount = 0;

    for (int y = 0; y < height; y += 2) {
        const std::uint8_t* rA = tightRowPtr(prevTight, width, y);
        const std::uint8_t* rB = tightRowPtr(currTight, width, y);
        for (int x = xr.begin; x < xr.end; x += 4) {
            const std::size_t off = static_cast<std::size_t>(x) * 4U;
            const int db = std::abs(static_cast<int>(rA[off + 0U]) - static_cast<int>(rB[off + 0U]));
            const int dg = std::abs(static_cast<int>(rA[off + 1U]) - static_cast<int>(rB[off + 1U]));
            const int dr = std::abs(static_cast<int>(rA[off + 2U]) - static_cast<int>(rB[off + 2U]));
            const int pixDiff = db + dg + dr;
            totalDiff += static_cast<std::uint64_t>(pixDiff);
            if (pixDiff > 9) {
                ++changedPixels;
            }
            ++sampleCount;
        }
    }

    if (sampleCount == 0) {
        return true;
    }

    const float meanDiff =
        static_cast<float>(static_cast<double>(totalDiff) / static_cast<double>(sampleCount * 3U));
    const float changedRatio =
        static_cast<float>(static_cast<double>(changedPixels) / static_cast<double>(sampleCount));
    return meanDiff < meanDiffThresh && changedRatio < changedRatioThresh;
}

struct FrameRowSignatures {
    // 64 sampled BGR triples per row (width * 3 bytes = 192 bytes per row)
    std::vector<std::uint8_t> sigBgr;
    // Per-row texture energy (mean per-channel horizontal + vertical gradient)
    std::vector<float> rowEnergy;
    int height = 0;

    [[nodiscard]] const std::uint8_t* rowSig(int y) const noexcept {
        return sigBgr.data() +
               static_cast<std::size_t>(y) * static_cast<std::size_t>(kRowSignatureSamples) * 3U;
    }
};

[[nodiscard]] FrameRowSignatures buildRowSignatures(const std::vector<std::uint8_t>& tightBgra,
                                                    int width,
                                                    int height,
                                                    ActiveXRange xr) {
    FrameRowSignatures out;
    out.height = height;
    out.sigBgr.resize(static_cast<std::size_t>(height) *
                      static_cast<std::size_t>(kRowSignatureSamples) * 3U);
    out.rowEnergy.resize(static_cast<std::size_t>(height), 0.0f);

    const int spanW = std::max(1, xr.end - xr.begin);
    std::array<int, kRowSignatureSamples> sampleXs{};
    for (int i = 0; i < kRowSignatureSamples; ++i) {
        const int offset = (spanW > 1)
            ? static_cast<int>((static_cast<std::int64_t>(i) * (spanW - 1)) /
                               (kRowSignatureSamples - 1))
            : 0;
        sampleXs[static_cast<std::size_t>(i)] = xr.begin + offset;
    }

    for (int y = 0; y < height; ++y) {
        const std::uint8_t* row = tightRowPtr(tightBgra, width, y);
        std::uint8_t* dst = out.sigBgr.data() +
                            static_cast<std::size_t>(y) *
                                static_cast<std::size_t>(kRowSignatureSamples) * 3U;

        std::uint64_t horizGrad = 0;
        for (int i = 0; i < kRowSignatureSamples; ++i) {
            const std::size_t off =
                static_cast<std::size_t>(sampleXs[static_cast<std::size_t>(i)]) * 4U;
            const std::uint8_t b = row[off + 0U];
            const std::uint8_t g = row[off + 1U];
            const std::uint8_t r = row[off + 2U];
            dst[static_cast<std::size_t>(i) * 3U + 0U] = b;
            dst[static_cast<std::size_t>(i) * 3U + 1U] = g;
            dst[static_cast<std::size_t>(i) * 3U + 2U] = r;

            if (i > 0) {
                const std::size_t p = static_cast<std::size_t>(i - 1) * 3U;
                horizGrad += static_cast<std::uint64_t>(std::abs(static_cast<int>(b) - dst[p + 0U]));
                horizGrad += static_cast<std::uint64_t>(std::abs(static_cast<int>(g) - dst[p + 1U]));
                horizGrad += static_cast<std::uint64_t>(std::abs(static_cast<int>(r) - dst[p + 2U]));
            }
        }

        const float hMean = static_cast<float>(static_cast<double>(horizGrad) /
                                               static_cast<double>((kRowSignatureSamples - 1) * 3));
        out.rowEnergy[static_cast<std::size_t>(y)] = hMean;
    }

    // Add vertical gradient contribution so purely horizontal stripes / dividers also register energy.
    for (int y = 1; y < height; ++y) {
        const std::uint8_t* cur = out.rowSig(y);
        const std::uint8_t* prv = out.rowSig(y - 1);
        std::uint64_t vGrad = 0;
        for (int i = 0; i < kRowSignatureSamples * 3; ++i) {
            vGrad += static_cast<std::uint64_t>(
                std::abs(static_cast<int>(cur[i]) - static_cast<int>(prv[i])));
        }
        const float vMean =
            static_cast<float>(static_cast<double>(vGrad) /
                               static_cast<double>(kRowSignatureSamples * 3));
        out.rowEnergy[static_cast<std::size_t>(y)] =
            0.5f * (out.rowEnergy[static_cast<std::size_t>(y)] + vMean);
    }

    return out;
}

[[nodiscard]] float signatureRowSad(const std::uint8_t* sigA,
                                    const std::uint8_t* sigB) noexcept {
    std::uint32_t sum = 0;
    for (int i = 0; i < kRowSignatureSamples * 3; ++i) {
        sum += static_cast<std::uint32_t>(
            std::abs(static_cast<int>(sigA[i]) - static_cast<int>(sigB[i])));
    }
    return static_cast<float>(sum) / static_cast<float>(kRowSignatureSamples * 3);
}

struct OverlapEval {
    float sad = std::numeric_limits<float>::max();
    float meanEnergy = 0.0f;
};

// Evaluates candidate shift `dy` directly on the surviving overlap
// prev[scrollTop + dy .. scrollBottom) vs curr[scrollTop .. scrollBottom - dy)
// using compact 64-sample horizontal signatures across up to 40 evenly-spaced rows.
[[nodiscard]] OverlapEval evaluateSignatureOverlap(const FrameRowSignatures& prevSig,
                                                   const FrameRowSignatures& currSig,
                                                   int scrollTop,
                                                   int scrollBottom,
                                                   int dy) noexcept {
    const int overlapH = (scrollBottom - scrollTop) - dy;
    if (overlapH <= 0) {
        return {};
    }

    constexpr int kMaxSampleRows = 28;
    const int samples = std::min(overlapH, kMaxSampleRows);
    double sadSum = 0.0;
    double energySum = 0.0;

    for (int i = 0; i < samples; ++i) {
        const int relY = (samples > 1)
            ? static_cast<int>((static_cast<std::int64_t>(i) * (overlapH - 1)) / (samples - 1))
            : 0;
        const int prevY = scrollTop + dy + relY;
        const int currY = scrollTop + relY;

        sadSum += static_cast<double>(signatureRowSad(prevSig.rowSig(prevY), currSig.rowSig(currY)));
        energySum += 0.5 * static_cast<double>(prevSig.rowEnergy[static_cast<std::size_t>(prevY)] +
                                               currSig.rowEnergy[static_cast<std::size_t>(currY)]);
    }

    return OverlapEval{
        .sad = static_cast<float>(sadSum / static_cast<double>(samples)),
        .meanEnergy = static_cast<float>(energySum / static_cast<double>(samples)),
    };
}

// Evaluates candidate shift `dy` on full BGRA pixels across `[xBegin, xEnd)` over up to `maxRows`
// rows spanning the full surviving overlap [scrollTop + dy, scrollBottom).
[[nodiscard]] OverlapEval evaluateFullPixelOverlap(const std::vector<std::uint8_t>& prevTight,
                                                   const std::vector<std::uint8_t>& currTight,
                                                   const FrameRowSignatures& prevSig,
                                                   const FrameRowSignatures& currSig,
                                                   int width,
                                                   ActiveXRange xr,
                                                   int scrollTop,
                                                   int scrollBottom,
                                                   int dy,
                                                   int maxRows,
                                                   int stepX) noexcept {
    const int overlapH = (scrollBottom - scrollTop) - dy;
    if (overlapH <= 0) {
        return {};
    }

    const int samples = std::min(overlapH, std::max(1, maxRows));
    double sadSum = 0.0;
    double energySum = 0.0;

    for (int i = 0; i < samples; ++i) {
        const int relY = (samples > 1)
            ? static_cast<int>((static_cast<std::int64_t>(i) * (overlapH - 1)) / (samples - 1))
            : 0;
        const int prevY = scrollTop + dy + relY;
        const int currY = scrollTop + relY;

        sadSum += static_cast<double>(computeRowMeanAbsDiff(
            tightRowPtr(prevTight, width, prevY),
            tightRowPtr(currTight, width, currY),
            xr,
            stepX));
        energySum += 0.5 * static_cast<double>(prevSig.rowEnergy[static_cast<std::size_t>(prevY)] +
                                               currSig.rowEnergy[static_cast<std::size_t>(currY)]);
    }

    return OverlapEval{
        .sad = static_cast<float>(sadSum / static_cast<double>(samples)),
        .meanEnergy = static_cast<float>(energySum / static_cast<double>(samples)),
    };
}

} // namespace

ScrollStitcher::ScrollStitcher(ScrollStitcherConfig config) noexcept
    : config_(config) {}

void ScrollStitcher::reset() noexcept {
    width_ = 0;
    frameHeight_ = 0;
    stitchedBodyHeight_ = 0;
    activeStickyBottomPx_ = 0;
    stitchedFrameCount_ = 0;

    stitchedBody_.clear();
    stitchedBody_.shrink_to_fit();
    pendingFooter_.clear();
    pendingFooter_.shrink_to_fit();
    prevFrame_.clear();
    prevFrame_.shrink_to_fit();
}

StitchStepResult ScrollStitcher::appendFrame(BgraFrameView frame) {
    if (!frame.isValid()) {
        return {.outcome = StitchOutcome::InvalidInput};
    }

    // Frame 0: seed stitched body with full first frame; no sticky footer trimmed yet.
    if (stitchedFrameCount_ == 0) {
        if (frame.height > config_.maxStitchedHeightPx) {
            return {.outcome = StitchOutcome::HeightCapReached};
        }
        width_ = frame.width;
        frameHeight_ = frame.height;
        copyFrameTightOpaque(frame, prevFrame_);
        stitchedBody_ = prevFrame_;
        stitchedBodyHeight_ = frameHeight_;
        activeStickyBottomPx_ = 0;
        pendingFooter_.clear();
        stitchedFrameCount_ = 1;

        return StitchStepResult{
            .outcome = StitchOutcome::FirstFrame,
            .shiftDyPx = 0,
            .totalHeightPx = totalHeight(),
            .stickyTopPx = 0,
            .stickyBottomPx = 0,
        };
    }

    if (frame.width != width_ || frame.height != frameHeight_) {
        return {
            .outcome = StitchOutcome::InvalidInput,
            .totalHeightPx = totalHeight(),
        };
    }

    std::vector<std::uint8_t> currFrame;
    copyFrameTightOpaque(frame, currFrame);

    const ActiveXRange xr = computeActiveXRange(width_);

    // 1. Fast identical-frame rejection (ignoring moving scrollbar margin).
    if (areFramesIdentical(prevFrame_,
                           currFrame,
                           width_,
                           frameHeight_,
                           xr,
                           config_.identicalMeanDiffThreshold,
                           config_.identicalChangedRatioThreshold)) {
        return StitchStepResult{
            .outcome = StitchOutcome::Identical,
            .shiftDyPx = 0,
            .totalHeightPx = totalHeight(),
            .stickyTopPx = 0,
            .stickyBottomPx = activeStickyBottomPx_,
        };
    }

    // 2. Sticky top header & sticky bottom footer detection (ignoring scrollbar margin).
    const int maxStickyTop = (frameHeight_ * 45) / 100;
    const int maxStickyBottom = (frameHeight_ * 35) / 100;

    int stickyTop = 0;
    while (stickyTop < maxStickyTop) {
        const float diff = computeRowMeanAbsDiff(tightRowPtr(prevFrame_, width_, stickyTop),
                                                 tightRowPtr(currFrame, width_, stickyTop),
                                                 xr,
                                                 2);
        if (diff > config_.stickyRowMeanDiffThreshold) {
            break;
        }
        ++stickyTop;
    }

    int stickyBottom = 0;
    while (stickyBottom < maxStickyBottom) {
        const int y = frameHeight_ - 1 - stickyBottom;
        if (y <= stickyTop) {
            break;
        }
        const float diff = computeRowMeanAbsDiff(tightRowPtr(prevFrame_, width_, y),
                                                 tightRowPtr(currFrame, width_, y),
                                                 xr,
                                                 2);
        if (diff > config_.stickyRowMeanDiffThreshold) {
            break;
        }
        ++stickyBottom;
    }

    int scrollTop = stickyTop;
    int scrollBottom = frameHeight_ - stickyBottom;
    const int minInteriorH = std::max(32, frameHeight_ / 4);
    if (scrollBottom - scrollTop < minInteriorH) {
        stickyTop = 0;
        stickyBottom = 0;
        scrollTop = 0;
        scrollBottom = frameHeight_;
    }

    const int scrollH = scrollBottom - scrollTop;
    if (scrollH < 8) {
        return {
            .outcome = StitchOutcome::NoOverlap,
            .totalHeightPx = totalHeight(),
            .stickyTopPx = stickyTop,
            .stickyBottomPx = stickyBottom,
        };
    }

    // 3. Direct surviving-overlap coarse search using 64-sample horizontal signatures
    //    across dy in [1, scrollH - minOverlap] with textured-overlap gating.
    const int minOverlap = std::min(scrollH - 1, std::clamp(scrollH / 8, 24, 48));
    const int maxDy = scrollH - minOverlap;
    if (maxDy < 1) {
        return {
            .outcome = StitchOutcome::NoOverlap,
            .totalHeightPx = totalHeight(),
            .stickyTopPx = stickyTop,
            .stickyBottomPx = stickyBottom,
        };
    }

    const FrameRowSignatures prevSig = buildRowSignatures(prevFrame_, width_, frameHeight_, xr);
    const FrameRowSignatures currSig = buildRowSignatures(currFrame, width_, frameHeight_, xr);

    struct Candidate {
        int dy = 0;
        float sad = std::numeric_limits<float>::max();
        float energy = 0.0f;
    };

    std::vector<Candidate> coarseEvaluated;
    coarseEvaluated.reserve(static_cast<std::size_t>(maxDy));

    // Evaluate every 1-px shift dy in [1, maxDy] using compact 64-sample horizontal row signatures
    // so crisp 1-px text / unblurred patterns never suffer even/odd step aliasing.
    for (int dy = 1; dy <= maxDy; ++dy) {
        const OverlapEval ev = evaluateSignatureOverlap(prevSig, currSig, scrollTop, scrollBottom, dy);
        // Textured-overlap guard: reject flat all-blank overlaps (e.g. white bottom margin
        // falsely matching white top margin with SAD == 0 over a real textured shift).
        if (ev.meanEnergy >= config_.minOverlapTextureEnergy) {
            coarseEvaluated.push_back(Candidate{.dy = dy, .sad = ev.sad, .energy = ev.meanEnergy});
        }
    }

    if (coarseEvaluated.empty()) {
        return StitchStepResult{
            .outcome = StitchOutcome::NoOverlap,
            .shiftDyPx = 0,
            .totalHeightPx = totalHeight(),
            .stickyTopPx = stickyTop,
            .stickyBottomPx = stickyBottom,
        };
    }

    std::sort(coarseEvaluated.begin(),
              coarseEvaluated.end(),
              [](const Candidate& a, const Candidate& b) {
                  if (a.sad != b.sad) {
                      return a.sad < b.sad;
                  }
                  return a.dy < b.dy;
              });

    // Keep top 5 distinct local minima (separated by >= 6 px in dy) so repeating horizontal
    // patterns or dividers are disambiguated cleanly during fine full-pixel validation.
    constexpr std::size_t kMaxDistinctCandidates = 5;
    std::vector<int> topCoarseDys;
    topCoarseDys.reserve(kMaxDistinctCandidates);
    for (const auto& c : coarseEvaluated) {
        bool tooClose = false;
        for (const int existingDy : topCoarseDys) {
            if (std::abs(c.dy - existingDy) < 6) {
                tooClose = true;
                break;
            }
        }
        if (!tooClose) {
            topCoarseDys.push_back(c.dy);
            if (topCoarseDys.size() >= kMaxDistinctCandidates) {
                break;
            }
        }
    }

    // 4. Fine 1-px refinement on full pixels + wide overlap validation (up to 128 rows).
    int bestDy = -1;
    float bestWideSad = std::numeric_limits<float>::max();

    for (const int coarseDy : topCoarseDys) {
        const int lo = std::max(1, coarseDy - 3);
        const int hi = std::min(maxDy, coarseDy + 3);

        int localBestDy = -1;
        float localBestSad = std::numeric_limits<float>::max();

        for (int dy = lo; dy <= hi; ++dy) {
            const OverlapEval ev = evaluateFullPixelOverlap(
                prevFrame_, currFrame, prevSig, currSig, width_, xr, scrollTop, scrollBottom, dy, 48, 2);
            if (ev.meanEnergy < config_.minOverlapTextureEnergy) {
                continue;
            }
            if (ev.sad < localBestSad) {
                localBestSad = ev.sad;
                localBestDy = dy;
            }
        }

        if (localBestDy < 1) {
            continue;
        }

        const OverlapEval wideEv = evaluateFullPixelOverlap(
            prevFrame_, currFrame, prevSig, currSig, width_, xr, scrollTop, scrollBottom, localBestDy, 128, 2);
        if (wideEv.meanEnergy < config_.minOverlapTextureEnergy) {
            continue;
        }
        if (wideEv.sad < bestWideSad) {
            bestWideSad = wideEv.sad;
            bestDy = localBestDy;
        }
    }

    if (bestDy < 1 || bestWideSad > config_.maxMatchSadPerChannel) {
        return StitchStepResult{
            .outcome = StitchOutcome::NoOverlap,
            .shiftDyPx = 0,
            .totalHeightPx = totalHeight(),
            .stickyTopPx = stickyTop,
            .stickyBottomPx = stickyBottom,
        };
    }

    // 5. Symmetric sticky-footer body adjustment (applies uniformly on every frame k >= 1):
    //    Invariant: stitchedBody_ ends at prevFrame_ row (frameHeight_ - activeStickyBottomPx_),
    //    and pendingFooter_ holds prevFrame_ rows [frameHeight_ - activeStickyBottomPx_, frameHeight_).
    int adjustedBodyHeight = stitchedBodyHeight_;
    if (stickyBottom > activeStickyBottomPx_) {
        const int trimRows = std::min(stickyBottom - activeStickyBottomPx_, adjustedBodyHeight);
        adjustedBodyHeight -= trimRows;
    } else if (stickyBottom < activeStickyBottomPx_) {
        const int restoreRows = std::min(activeStickyBottomPx_ - stickyBottom, activeStickyBottomPx_);
        adjustedBodyHeight += restoreRows;
    }

    // Enforce maxStitchedHeightPx cap before mutating buffers.
    const int projectedTotalHeight = adjustedBodyHeight + bestDy + stickyBottom;
    int appendDy = bestDy;
    bool hitCap = false;
    if (projectedTotalHeight > config_.maxStitchedHeightPx) {
        const int allowedNewRows =
            std::max(0, config_.maxStitchedHeightPx - adjustedBodyHeight - stickyBottom);
        if (allowedNewRows <= 0) {
            return StitchStepResult{
                .outcome = StitchOutcome::HeightCapReached,
                .shiftDyPx = 0,
                .totalHeightPx = totalHeight(),
                .stickyTopPx = stickyTop,
                .stickyBottomPx = activeStickyBottomPx_,
            };
        }
        appendDy = allowedNewRows;
        hitCap = true;
    }

    const std::size_t rowBytes = static_cast<std::size_t>(width_) * 4U;
    if (stickyBottom > activeStickyBottomPx_) {
        const int trimRows = std::min(stickyBottom - activeStickyBottomPx_, stitchedBodyHeight_);
        stitchedBodyHeight_ -= trimRows;
        stitchedBody_.resize(static_cast<std::size_t>(stitchedBodyHeight_) * rowBytes);
    } else if (stickyBottom < activeStickyBottomPx_) {
        const int restoreRows = std::min(activeStickyBottomPx_ - stickyBottom, activeStickyBottomPx_);
        if (restoreRows > 0 &&
            pendingFooter_.size() >= static_cast<std::size_t>(restoreRows) * rowBytes) {
            appendTightRowsOpaque(stitchedBody_, pendingFooter_.data(), width_, 0, restoreRows);
            stitchedBodyHeight_ += restoreRows;
        }
    }

    // Append newly revealed `appendDy` rows from currFrame[scrollBottom - bestDy .. scrollBottom - bestDy + appendDy).
    const int appendStartRow = scrollBottom - bestDy;
    appendTightRowsOpaque(stitchedBody_, currFrame.data(), width_, appendStartRow, appendDy);
    stitchedBodyHeight_ += appendDy;

    // Update pendingFooter_ to latest frame's sticky bottom suffix [scrollBottom .. frameHeight_).
    activeStickyBottomPx_ = stickyBottom;
    pendingFooter_.clear();
    if (activeStickyBottomPx_ > 0) {
        appendTightRowsOpaque(
            pendingFooter_, currFrame.data(), width_, scrollBottom, activeStickyBottomPx_);
    }

    prevFrame_ = std::move(currFrame);
    ++stitchedFrameCount_;

    return StitchStepResult{
        .outcome = hitCap ? StitchOutcome::HeightCapReached : StitchOutcome::Stitched,
        .shiftDyPx = appendDy,
        .totalHeightPx = totalHeight(),
        .stickyTopPx = stickyTop,
        .stickyBottomPx = activeStickyBottomPx_,
    };
}

StitchedBgraImage ScrollStitcher::finalize() const {
    const int finalH = totalHeight();
    if (width_ <= 0 || finalH <= 0) {
        return {};
    }

    StitchedBgraImage out;
    out.width = width_;
    out.height = finalH;

    const std::size_t rowBytes = static_cast<std::size_t>(width_) * 4U;
    const std::size_t bodyBytes = static_cast<std::size_t>(stitchedBodyHeight_) * rowBytes;
    const std::size_t footerBytes = static_cast<std::size_t>(activeStickyBottomPx_) * rowBytes;
    out.bgra.resize(bodyBytes + footerBytes);

    if (bodyBytes > 0) {
        std::memcpy(out.bgra.data(), stitchedBody_.data(), bodyBytes);
    }
    if (footerBytes > 0) {
        std::memcpy(out.bgra.data() + bodyBytes, pendingFooter_.data(), footerBytes);
    }
    return out;
}

StitchedBgraImage ScrollStitcher::buildDownsampledPreview(int maxThumbWidth,
                                                          int maxThumbHeight) const {
    const int srcH = totalHeight();
    if (width_ <= 0 || srcH <= 0 || maxThumbWidth <= 0 || maxThumbHeight <= 0) {
        return {};
    }

    const double scaleX = static_cast<double>(maxThumbWidth) / static_cast<double>(width_);
    const double scaleY = static_cast<double>(maxThumbHeight) / static_cast<double>(srcH);
    const double scale = std::min({1.0, scaleX, scaleY});

    const int dstW = std::max(1, static_cast<int>(std::lround(static_cast<double>(width_) * scale)));
    const int dstH = std::max(1, static_cast<int>(std::lround(static_cast<double>(srcH) * scale)));

    StitchedBgraImage thumb;
    thumb.width = dstW;
    thumb.height = dstH;
    thumb.bgra.resize(static_cast<std::size_t>(dstW) * static_cast<std::size_t>(dstH) * 4U);

    for (int dy = 0; dy < dstH; ++dy) {
        const int srcY = std::clamp(
            static_cast<int>((static_cast<std::int64_t>(dy) * srcH) / dstH), 0, srcH - 1);
        const std::uint8_t* srcRow = (srcY < stitchedBodyHeight_)
            ? tightRowPtr(stitchedBody_, width_, srcY)
            : tightRowPtr(pendingFooter_, width_, srcY - stitchedBodyHeight_);
        std::uint8_t* dstRow =
            thumb.bgra.data() + static_cast<std::size_t>(dy) * static_cast<std::size_t>(dstW) * 4U;

        for (int dx = 0; dx < dstW; ++dx) {
            const int srcX = std::clamp(
                static_cast<int>((static_cast<std::int64_t>(dx) * width_) / dstW), 0, width_ - 1);
            std::memcpy(dstRow + static_cast<std::size_t>(dx) * 4U,
                        srcRow + static_cast<std::size_t>(srcX) * 4U,
                        4U);
        }
    }

    return thumb;
}

} // namespace aidiediepaste::core
