#include "core/capture/ScrollStitcher.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

namespace {

using namespace aidiediepaste::core;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

// Deterministic rich-texture BGRA row generator so every row has distinct horizontal & vertical
// frequency content (mimicking text paragraphs, syntax-highlighted code, and UI cards).
void writeTexturedRow(std::uint8_t* dstRow, int width, int globalY, std::uint32_t seedOffset = 0) {
    const std::uint32_t ySeed = static_cast<std::uint32_t>(globalY) * 2654435761U + seedOffset;
    for (int x = 0; x < width; ++x) {
        std::uint32_t h = ySeed ^ (static_cast<std::uint32_t>(x) * 2246822519U);
        h ^= h >> 13U;
        h *= 3266489917U;
        h ^= h >> 16U;

        // Modulate with crisp pseudo-glyph stripes every 14 rows so text-like contrast exists.
        const bool bandLine = ((globalY % 14) >= 3 && (globalY % 14) <= 10) && ((x % 9) < 6);
        const std::uint8_t base = bandLine ? 40U : 220U;
        const std::uint8_t b = static_cast<std::uint8_t>((base + (h & 0x5FU)) & 0xFFU);
        const std::uint8_t g = static_cast<std::uint8_t>((base + ((h >> 8U) & 0x5FU)) & 0xFFU);
        const std::uint8_t r = static_cast<std::uint8_t>((base + ((h >> 16U) & 0x5FU)) & 0xFFU);

        const std::size_t off = static_cast<std::size_t>(x) * 4U;
        dstRow[off + 0U] = b;
        dstRow[off + 1U] = g;
        dstRow[off + 2U] = r;
        dstRow[off + 3U] = 0xFFU;
    }
}

void writeSolidRow(std::uint8_t* dstRow,
                   int width,
                   std::uint8_t r,
                   std::uint8_t g,
                   std::uint8_t b) {
    for (int x = 0; x < width; ++x) {
        const std::size_t off = static_cast<std::size_t>(x) * 4U;
        dstRow[off + 0U] = b;
        dstRow[off + 1U] = g;
        dstRow[off + 2U] = r;
        dstRow[off + 3U] = 0xFFU;
    }
}

std::vector<std::uint8_t> buildTexturedCanvas(int width, int height, std::uint32_t seedOffset = 0) {
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(width) *
                                  static_cast<std::size_t>(height) * 4U);
    for (int y = 0; y < height; ++y) {
        writeTexturedRow(buf.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 4U,
                         width,
                         y,
                         seedOffset);
    }
    return buf;
}

BgraFrameView sliceView(const std::vector<std::uint8_t>& canvas,
                        int width,
                        int startY,
                        int frameH) {
    return BgraFrameView{
        .data = canvas.data() + static_cast<std::size_t>(startY) * static_cast<std::size_t>(width) * 4U,
        .width = width,
        .height = frameH,
        .strideBytes = width * 4,
    };
}

// 1. Exact 1-px dy recovery across small, medium, and large shifts (dy = 85, 120, 237 on 300px viewport)
bool testExactDyRecoveryIncludingLargeShift() {
    bool ok = true;
    constexpr int kW = 320;
    constexpr int kFrameH = 300;
    constexpr int kCanvasH = 1000;
    const auto canvas = buildTexturedCanvas(kW, kCanvasH, 101U);

    ScrollStitcher stitcher;
    const auto s0 = stitcher.appendFrame(sliceView(canvas, kW, 0, kFrameH));
    ok &= expect(s0.outcome == StitchOutcome::FirstFrame && s0.totalHeightPx == kFrameH,
                 "Frame 0 must initialize stitcher with height 300");

    const std::vector<int> shifts = {85, 120, 237};
    int curY = 0;
    for (const int dy : shifts) {
        curY += dy;
        const auto step = stitcher.appendFrame(sliceView(canvas, kW, curY, kFrameH));
        ok &= expect(step.outcome == StitchOutcome::Stitched,
                     "Scrolled frame must stitch cleanly (including large dy=237 on 300px viewport)");
        ok &= expect(step.shiftDyPx == dy,
                     "Recovered shiftDyPx must match exact ground-truth shift");
        ok &= expect(step.totalHeightPx == curY + kFrameH,
                     "Stitched total height must equal curY + frameHeight");
    }

    const StitchedBgraImage finalImg = stitcher.finalize();
    const int expectedH = curY + kFrameH; // 0 + 85 + 120 + 237 + 300 = 742
    ok &= expect(finalImg.width == kW && finalImg.height == expectedH,
                 "Finalized dimensions must match exact ground truth");
    ok &= expect(std::memcmp(finalImg.bgra.data(),
                             canvas.data(),
                             static_cast<std::size_t>(kW) * static_cast<std::size_t>(expectedH) * 4U) == 0,
                 "Finalized BGRA pixels must be 100% byte-for-byte identical to ground truth");

    return ok;
}

// 2. Sticky header (60px) + sticky footer (50px) + moving right-edge scrollbar (20px)
bool testStickyHeaderFooterAndScrollbarExclusion() {
    bool ok = true;
    constexpr int kW = 360;
    constexpr int kFrameH = 320;
    constexpr int kHeaderH = 60;
    constexpr int kFooterH = 50;
    constexpr int kBodyViewportH = kFrameH - kHeaderH - kFooterH; // 210
    constexpr int kScrollBarW = 20;

    const auto headerBuf = buildTexturedCanvas(kW, kHeaderH, 9001U);
    const auto footerBuf = buildTexturedCanvas(kW, kFooterH, 19001U);
    const auto bodyCanvas = buildTexturedCanvas(kW, 900, 30001U);

    const auto buildCompositeFrame = [&](int bodyOffsetY, int thumbTopY) {
        std::vector<std::uint8_t> frame(
            static_cast<std::size_t>(kW) * static_cast<std::size_t>(kFrameH) * 4U);
        const std::size_t rowBytes = static_cast<std::size_t>(kW) * 4U;

        // Top sticky header
        std::memcpy(frame.data(), headerBuf.data(), rowBytes * static_cast<std::size_t>(kHeaderH));
        // Moving scrolling body
        std::memcpy(frame.data() + rowBytes * static_cast<std::size_t>(kHeaderH),
                    bodyCanvas.data() + rowBytes * static_cast<std::size_t>(bodyOffsetY),
                    rowBytes * static_cast<std::size_t>(kBodyViewportH));
        // Bottom sticky footer
        std::memcpy(frame.data() + rowBytes * static_cast<std::size_t>(kFrameH - kFooterH),
                    footerBuf.data(),
                    rowBytes * static_cast<std::size_t>(kFooterH));

        // Paint moving right-edge vertical scrollbar track + thumb inside right 20 px
        for (int y = 0; y < kFrameH; ++y) {
            std::uint8_t* row = frame.data() + static_cast<std::size_t>(y) * rowBytes;
            const bool inThumb = (y >= thumbTopY && y < thumbTopY + 55);
            for (int x = kW - kScrollBarW; x < kW; ++x) {
                const std::size_t off = static_cast<std::size_t>(x) * 4U;
                row[off + 0U] = inThumb ? 90U : 240U;
                row[off + 1U] = inThumb ? 90U : 240U;
                row[off + 2U] = inThumb ? 90U : 240U;
                row[off + 3U] = 0xFFU;
            }
        }
        return frame;
    };

    ScrollStitcher stitcher;
    const auto f0 = buildCompositeFrame(0, 65);
    ok &= expect(stitcher.appendFrame({f0.data(), kW, kFrameH, kW * 4}).outcome ==
                     StitchOutcome::FirstFrame,
                 "Sticky test frame 0 must succeed");

    // Verify identical body with ONLY scrollbar moving is still classified as Identical!
    const auto f0MovedScrollbar = buildCompositeFrame(0, 140);
    const auto identStep =
        stitcher.appendFrame({f0MovedScrollbar.data(), kW, kFrameH, kW * 4});
    ok &= expect(identStep.outcome == StitchOutcome::Identical && identStep.shiftDyPx == 0,
                 "Moving right-edge scrollbar alone must be classified as Identical");

    const std::vector<int> bodyShifts = {70, 95, 110};
    int bodyY = 0;
    int thumbY = 85;
    for (const int dy : bodyShifts) {
        bodyY += dy;
        thumbY += 35;
        const auto fk = buildCompositeFrame(bodyY, thumbY);
        const auto step = stitcher.appendFrame({fk.data(), kW, kFrameH, kW * 4});
        ok &= expect(step.outcome == StitchOutcome::Stitched,
                     "Sticky header/footer frame must stitch cleanly");
        ok &= expect(step.stickyTopPx == kHeaderH && step.stickyBottomPx == kFooterH,
                     "Exact 60px sticky header and 50px sticky footer must be detected");
        ok &= expect(step.shiftDyPx == dy,
                     "Exact body dy must be recovered despite sticky header, footer, and scrollbar");
    }

    const StitchedBgraImage finalImg = stitcher.finalize();
    const int expectedH = kHeaderH + (bodyY + kBodyViewportH) + kFooterH; // 60 + 485 + 50 = 595
    ok &= expect(finalImg.width == kW && finalImg.height == expectedH,
                 "Final stitched height must equal header + full body + ONE footer");

    // Verify interior columns [4 .. kW - kScrollBarW):
    // - Rows [0..60) match headerBuf
    // - Rows [60..expectedH - 50) match bodyCanvas[0..485) with ZERO duplicated headers/footers
    // - Rows [expectedH - 50 .. expectedH) match footerBuf ONCE at the very bottom
    const int checkBytes = (kW - kScrollBarW - 4) * 4;
    const auto rowRegionMatches = [&](const std::uint8_t* a, const std::uint8_t* b) {
        return std::memcmp(a + 4 * 4, b + 4 * 4, static_cast<std::size_t>(checkBytes)) == 0;
    };

    bool headerOk = true;
    for (int y = 0; y < kHeaderH; ++y) {
        headerOk &= rowRegionMatches(
            finalImg.bgra.data() + static_cast<std::size_t>(y) * kW * 4U,
            headerBuf.data() + static_cast<std::size_t>(y) * kW * 4U);
    }
    ok &= expect(headerOk, "Sticky header must appear intact once at the top");

    bool bodyOk = true;
    const int totalBodyH = bodyY + kBodyViewportH;
    for (int y = 0; y < totalBodyH; ++y) {
        bodyOk &= rowRegionMatches(
            finalImg.bgra.data() + static_cast<std::size_t>(kHeaderH + y) * kW * 4U,
            bodyCanvas.data() + static_cast<std::size_t>(y) * kW * 4U);
    }
    ok &= expect(bodyOk, "Stitched scrolling body must be 100% seamless with zero duplicated headers/footers");

    bool footerOk = true;
    for (int y = 0; y < kFooterH; ++y) {
        footerOk &= rowRegionMatches(
            finalImg.bgra.data() + static_cast<std::size_t>(kHeaderH + totalBodyH + y) * kW * 4U,
            footerBuf.data() + static_cast<std::size_t>(y) * kW * 4U);
    }
    ok &= expect(footerOk, "Sticky footer must appear intact once at the bottom");

    return ok;
}

// 3. Symmetric dynamic sticky-footer shrink safety (Refinement 1):
//    White margin above sticky footer initially expands detected stickyBottom from 50 -> 70 on
//    Frame 1, then scrolls away on Frame 2 (shrinking back to 50) without dropping or duplicating rows.
bool testDynamicStickyFooterShrinkRestoresRows() {
    bool ok = true;
    constexpr int kW = 320;
    constexpr int kFrameH = 300;
    constexpr int kTrueFooterH = 50;
    constexpr int kBodyH = kFrameH - kTrueFooterH; // 250

    const auto footerBuf = buildTexturedCanvas(kW, kTrueFooterH, 555U);
    std::vector<std::uint8_t> bodyCanvas = buildTexturedCanvas(kW, 700, 777U);
    // Make rows [230..250) AND [310..330) identical solid white so when scrolling dy=80 from 0 -> 80,
    // rows [230..250) in frame 0 match rows [230..250) in frame 1 (creating a temporary +20px footer!).
    for (int y = 230; y < 250; ++y) {
        writeSolidRow(bodyCanvas.data() + static_cast<std::size_t>(y) * kW * 4U, kW, 255, 255, 255);
    }
    for (int y = 310; y < 330; ++y) {
        writeSolidRow(bodyCanvas.data() + static_cast<std::size_t>(y) * kW * 4U, kW, 255, 255, 255);
    }

    const auto makeFrame = [&](int bodyStartY) {
        std::vector<std::uint8_t> frame(static_cast<std::size_t>(kW) * kFrameH * 4U);
        const std::size_t rowBytes = static_cast<std::size_t>(kW) * 4U;
        std::memcpy(frame.data(),
                    bodyCanvas.data() + static_cast<std::size_t>(bodyStartY) * rowBytes,
                    static_cast<std::size_t>(kBodyH) * rowBytes);
        std::memcpy(frame.data() + static_cast<std::size_t>(kBodyH) * rowBytes,
                    footerBuf.data(),
                    static_cast<std::size_t>(kTrueFooterH) * rowBytes);
        return frame;
    };

    ScrollStitcher stitcher;
    const auto f0 = makeFrame(0);
    const auto f1 = makeFrame(80);
    const auto f2 = makeFrame(170); // dy=90; body rows [400..420) are textured, so footer shrinks 70 -> 50!

    ok &= expect(stitcher.appendFrame({f0.data(), kW, kFrameH, kW * 4}).outcome ==
                     StitchOutcome::FirstFrame,
                 "Dynamic footer test frame 0");
    const auto s1 = stitcher.appendFrame({f1.data(), kW, kFrameH, kW * 4});
    ok &= expect(s1.outcome == StitchOutcome::Stitched && s1.shiftDyPx == 80 && s1.stickyBottomPx == 70,
                 "Frame 1 must detect temporary 70px bottom unchanged zone and exact dy=80");

    const auto s2 = stitcher.appendFrame({f2.data(), kW, kFrameH, kW * 4});
    ok &= expect(s2.outcome == StitchOutcome::Stitched && s2.shiftDyPx == 90 && s2.stickyBottomPx == 50,
                 "Frame 2 must shrink stickyBottom back to 50px and recover exact dy=90");

    const StitchedBgraImage finalImg = stitcher.finalize();
    const int expectedBodyH = 170 + kBodyH; // 420
    ok &= expect(finalImg.height == expectedBodyH + kTrueFooterH,
                 "Dynamic footer shrink must produce exact total height without dropped or duplicated rows");
    ok &= expect(std::memcmp(finalImg.bgra.data(),
                             bodyCanvas.data(),
                             static_cast<std::size_t>(kW) * static_cast<std::size_t>(expectedBodyH) * 4U) == 0,
                 "Dynamic footer restore must preserve every body pixel byte-for-byte");

    return ok;
}

// 4. Refinement 5: Blank-margin false-zero-SAD regression test.
//    prevFrame ends with a 40px white band AND currFrame starts with a 40px white band,
//    creating a deceptive SAD == 0 overlap at dy = 260 while real textured content shifted by dy = 110.
bool testBlankMarginFalseZeroSadRegression() {
    bool ok = true;
    constexpr int kW = 320;
    constexpr int kFrameH = 300;
    constexpr int kTrueDy = 110;
    constexpr int kBlankBandH = 40;

    std::vector<std::uint8_t> canvas = buildTexturedCanvas(kW, 500, 4242U);
    // Blank 40px white band at y = [110..150) -> becomes top 40px of Frame 1 (currFrame)
    for (int y = kTrueDy; y < kTrueDy + kBlankBandH; ++y) {
        writeSolidRow(canvas.data() + static_cast<std::size_t>(y) * kW * 4U, kW, 255, 255, 255);
    }
    // Blank 40px white band at y = [260..300) -> becomes bottom 40px of Frame 0 (prevFrame)
    for (int y = kFrameH - kBlankBandH; y < kFrameH; ++y) {
        writeSolidRow(canvas.data() + static_cast<std::size_t>(y) * kW * 4U, kW, 255, 255, 255);
    }

    ScrollStitcher stitcher;
    ok &= expect(stitcher.appendFrame(sliceView(canvas, kW, 0, kFrameH)).outcome ==
                     StitchOutcome::FirstFrame,
                 "Blank-margin regression frame 0");
    const auto step = stitcher.appendFrame(sliceView(canvas, kW, kTrueDy, kFrameH));
    ok &= expect(step.outcome == StitchOutcome::Stitched,
                 "Blank-margin regression frame 1 must stitch");
    ok &= expect(step.shiftDyPx == kTrueDy,
                 "Textured-overlap guard must reject blank-only SAD==0 overlap (dy=260) and recover dy=110");

    const StitchedBgraImage finalImg = stitcher.finalize();
    ok &= expect(finalImg.height == kFrameH + kTrueDy,
                 "Blank-margin regression final height must equal 410");
    ok &= expect(std::memcmp(finalImg.bgra.data(),
                             canvas.data(),
                             static_cast<std::size_t>(kW) * static_cast<std::size_t>(finalImg.height) * 4U) == 0,
                 "Blank-margin regression output must match ground truth byte-for-byte");

    return ok;
}

// 5. Identical, NoOverlap, HeightCapReached, Downsampled Preview & reset()
bool testSafetyGuardsPreviewAndReset() {
    bool ok = true;
    constexpr int kW = 240;
    constexpr int kFrameH = 200;

    const auto canvasA = buildTexturedCanvas(kW, 700, 123U);
    const auto unrelatedB = buildTexturedCanvas(kW, kFrameH, 9876543U);

    ScrollStitcherConfig cfg;
    cfg.maxStitchedHeightPx = 340;
    ScrollStitcher stitcher(cfg);

    ok &= expect(stitcher.appendFrame(sliceView(canvasA, kW, 0, kFrameH)).outcome ==
                     StitchOutcome::FirstFrame,
                 "Guard test frame 0");

    // Identical frame
    const auto ident = stitcher.appendFrame(sliceView(canvasA, kW, 0, kFrameH));
    ok &= expect(ident.outcome == StitchOutcome::Identical && ident.shiftDyPx == 0 &&
                     stitcher.totalHeight() == kFrameH,
                 "Identical frame must return Identical without mutating height");

    // Unrelated jumped frame -> NoOverlap without corrupting canvas
    const auto noOvl = stitcher.appendFrame(sliceView(unrelatedB, kW, 0, kFrameH));
    ok &= expect(noOvl.outcome == StitchOutcome::NoOverlap && stitcher.totalHeight() == kFrameH,
                 "Unrelated frame must return NoOverlap without corrupting stitched canvas");

    // Valid stitch dy = 100 -> totalHeight = 300
    const auto okStep = stitcher.appendFrame(sliceView(canvasA, kW, 100, kFrameH));
    ok &= expect(okStep.outcome == StitchOutcome::Stitched && okStep.shiftDyPx == 100 &&
                     stitcher.totalHeight() == 300,
                 "Valid frame after NoOverlap must still stitch cleanly against intact prevFrame");

    // Next shift dy = 100 would exceed maxStitchedHeightPx (340) -> HeightCapReached clamped to 340
    const auto capStep = stitcher.appendFrame(sliceView(canvasA, kW, 200, kFrameH));
    ok &= expect(capStep.outcome == StitchOutcome::HeightCapReached && stitcher.totalHeight() == 340,
                 "Exceeding maxStitchedHeightPx must return HeightCapReached clamped cleanly at cap");

    // Downsampled live preview stays bounded & non-empty
    const auto thumb = stitcher.buildDownsampledPreview(120, 100);
    ok &= expect(!thumb.isEmpty() && thumb.width <= 120 && thumb.height <= 100,
                 "buildDownsampledPreview must produce valid bounded thumbnail");

    // Reset releases everything cleanly
    stitcher.reset();
    ok &= expect(!stitcher.hasFrames() && stitcher.totalHeight() == 0 && stitcher.finalize().isEmpty(),
                 "reset() must clear all frames and buffers cleanly");

    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok &= testExactDyRecoveryIncludingLargeShift();
    ok &= testStickyHeaderFooterAndScrollbarExclusion();
    ok &= testDynamicStickyFooterShrinkRestoresRows();
    ok &= testBlankMarginFalseZeroSadRegression();
    ok &= testSafetyGuardsPreviewAndReset();

    if (!ok) {
        return EXIT_FAILURE;
    }

    std::cout << "All ScrollStitcher tests passed.\n";
    return EXIT_SUCCESS;
}
