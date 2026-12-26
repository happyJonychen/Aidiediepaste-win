#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"
#include "core/ocr/CtcDecoder.h"
#include "core/ocr/DbNetPostProcessor.h"
#include "core/ocr/OcrOverlayLayout.h"
#include "core/ocr/OcrTextPostProcessor.h"

#include <QCoreApplication>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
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

bool expectEq(const std::string& actual, const std::string& expected, const char* message) {
    if (actual != expected) {
        std::cerr << "FAIL: " << message << "\n  actual:   [" << actual << "]\n  expected: ["
                  << expected << "]\n";
        return false;
    }
    return true;
}

bool testComputeOcrTargetSize() {
    bool ok = true;

    // 1. Non-positive inputs rejected
    ok &= expect(computeOcrTargetSize(0, 100, 2600) == OcrTargetDimensions{0, 0, false},
                 "Zero width must return empty target size");
    ok &= expect(computeOcrTargetSize(100, 0, 2600) == OcrTargetDimensions{0, 0, false},
                 "Zero height must return empty target size");
    ok &= expect(computeOcrTargetSize(-10, 50, 2600) == OcrTargetDimensions{0, 0, false},
                 "Negative width must return empty target size");
    ok &= expect(computeOcrTargetSize(100, 100, 0) == OcrTargetDimensions{0, 0, false},
                 "Zero maxDimension must return empty target size");

    // 2. Oversized 4K / ultrawide downscale (aspect-ratio preserving, <= maxDimension)
    const auto fourK = computeOcrTargetSize(3840, 2160, 2600);
    ok &= expect(fourK.scaled && fourK.width == 2600 && fourK.height == 1463,
                 "3840x2160 @ 2600 must scale down proportionally to 2600x1463");

    const auto ultrawide = computeOcrTargetSize(5120, 1440, 2600);
    ok &= expect(ultrawide.scaled && ultrawide.width == 2600 && ultrawide.height == 731,
                 "5120x1440 @ 2600 must scale down proportionally to 2600x731");

    const auto tallPortrait = computeOcrTargetSize(1440, 3840, 2600);
    ok &= expect(tallPortrait.scaled && tallPortrait.width == 975 && tallPortrait.height == 2600,
                 "1440x3840 @ 2600 must scale down proportionally to 975x2600");

    // 3. Small-crop 2x readability upscale when min(w,h) < 64 and 2x fits within maxDimension
    const auto tinyStrip = computeOcrTargetSize(120, 24, 2600);
    ok &= expect(tinyStrip == OcrTargetDimensions{240, 48, true},
                 "120x24 small strip must upscale 2x to 240x48");

    const auto tinyVertical = computeOcrTargetSize(32, 180, 2600);
    ok &= expect(tinyVertical == OcrTargetDimensions{64, 360, true},
                 "32x180 narrow vertical strip must upscale 2x to 64x360");

    // 4. Wide thin strip where 2x would exceed maxDimension stays unscaled 1:1
    const auto wideThin = computeOcrTargetSize(2000, 40, 2600);
    ok &= expect(wideThin == OcrTargetDimensions{2000, 40, false},
                 "2000x40 strip must NOT upscale past maxDimension 2600");

    // 5. Normal dimensions unchanged (1:1)
    const auto normal = computeOcrTargetSize(800, 400, 2600);
    ok &= expect(normal == OcrTargetDimensions{800, 400, false},
                 "800x400 normal crop must remain unscaled 1:1");

    const auto exactMax = computeOcrTargetSize(2600, 1200, 2600);
    ok &= expect(exactMax == OcrTargetDimensions{2600, 1200, false},
                 "2600x1200 at exact maxDimension must remain unscaled 1:1");

    const auto exactThreshold = computeOcrTargetSize(300, 64, 2600);
    ok &= expect(exactThreshold == OcrTargetDimensions{300, 64, false},
                 "min dim == 64 must remain unscaled 1:1");

    return ok;
}

bool testJoinOcrLines() {
    bool ok = true;

    // 1. Pure Chinese characters joined with zero spaces
    {
        const std::vector<std::vector<std::string>> lines = {
            {"中", "文", "识", "别"},
        };
        ok &= expectEq(joinOcrLines(lines), "中文识别", "Pure Chinese words join without spaces");
    }

    // 2. Chinese + fullwidth punctuation
    {
        const std::vector<std::vector<std::string>> lines = {
            {"你", "好", "，", "世", "界", "！"},
        };
        ok &= expectEq(joinOcrLines(lines), "你好，世界！", "Chinese + fullwidth punctuation");
    }

    // 3. Pure English words + punctuation
    {
        const std::vector<std::vector<std::string>> lines = {
            {"Hello", ",", "World", "!"},
        };
        ok &= expectEq(joinOcrLines(lines), "Hello, World!", "English words with clinging punct");
    }

    // 4. Mixed CJK + English + numbers
    {
        const std::vector<std::vector<std::string>> lines = {
            {"支", "持", "Windows", "11", "离", "线"},
        };
        ok &= expectEq(
            joinOcrLines(lines), "支持 Windows 11 离线", "Mixed CJK + English + numbers");
    }

    // 5. Fullwidth & ASCII brackets and colons
    {
        const std::vector<std::vector<std::string>> lines = {
            {"版", "本", "：", "2026", "（", "测", "试", "）"},
            {"【", "Windows", "】", "《", "标", "题", "》"},
            {"Code", "(", "x", ",", "y", ")"},
        };
        ok &= expectEq(joinOcrLines(lines),
                       "版本：2026（测试）\n【Windows】《标题》\nCode (x, y)",
                       "Brackets, quotes, and fullwidth colons");
    }

    // 6. Multiline joining, whitespace trimming, and empty-line filtering
    {
        const std::vector<std::vector<std::string>> lines = {
            {"   "},
            {"  Line", "1  "},
            {},
            {"第", "二", "行"},
            {"", "  "},
        };
        ok &= expectEq(joinOcrLines(lines), "Line 1\n第二行", "Empty lines skipped & trimmed");
    }

    // 7. Empty input returns empty string
    {
        const std::vector<std::vector<std::string>> emptyLines;
        ok &= expectEq(joinOcrLines(emptyLines), "", "Empty input returns empty string");
    }

    return ok;
}

bool testAppSettingsOcrLanguagePersistence() {
    const auto uniqueSuffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto tempRoot =
        std::filesystem::temp_directory_path() / ("aidiediepaste_p3_ocr_" + uniqueSuffix);

    bool ok = true;
    try {
        std::filesystem::create_directories(tempRoot);
        const auto exeDir = tempRoot / "app";
        const auto fallbackRoot = tempRoot / "fallback";
        std::filesystem::create_directories(exeDir);

        const auto loc = resolveConfigLocation(exeDir, fallbackRoot);

        // 1. Default is "auto" persisted under [Ocr]/language
        {
            AppSettings settings(loc);
            ok &= expectEq(settings.ocrLanguageTag(), "auto", "Fresh OCR language defaults to auto");
        }
        {
            std::ifstream in(loc.settingsFile, std::ios::binary);
            std::ostringstream ss;
            ss << in.rdbuf();
            const std::string iniText = ss.str();
            ok &= expect(iniText.find("[Ocr]") != std::string::npos,
                         "settings.ini must contain [Ocr] section");
            ok &= expect(iniText.find("language=auto") != std::string::npos,
                         "settings.ini must persist default [Ocr]/language=auto");
        }

        // 2. Round-trip zh-Hans-CN -> en-US -> empty fallback to auto
        {
            AppSettings s(loc);
            s.setOcrLanguageTag("zh-Hans-CN");
        }
        {
            AppSettings reloaded(loc);
            ok &= expectEq(reloaded.ocrLanguageTag(), "zh-Hans-CN", "Reloaded zh-Hans-CN");
            reloaded.setOcrLanguageTag("  en-US  ");
        }
        {
            AppSettings reloaded(loc);
            ok &= expectEq(reloaded.ocrLanguageTag(), "en-US", "Reloaded trimmed en-US");
            reloaded.setOcrLanguageTag("");
        }
        {
            AppSettings reloaded(loc);
            ok &= expectEq(reloaded.ocrLanguageTag(), "auto", "Empty OCR tag resets cleanly to auto");
        }
    } catch (const std::exception& ex) {
        std::cerr << "Exception during testAppSettingsOcrLanguagePersistence: " << ex.what() << '\n';
        ok = false;
    }

    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
    return ok;
}

bool testDbNetPostProcessor() {
    bool ok = true;

    // 1. computeDetInputDimensions: multiples of 32 + maxSideLen cap + invalid rejection
    {
        ok &= expect(!computeDetInputDimensions(0, 100).isValid(), "Zero width invalid");
        ok &= expect(!computeDetInputDimensions(100, -5).isValid(), "Negative height invalid");

        const auto small = computeDetInputDimensions(100, 20, 1280);
        ok &= expect(small.isValid() && small.scaledWidth == 100 && small.scaledHeight == 20 &&
                         small.paddedWidth == 128 && small.paddedHeight == 32,
                     "100x20 pads up to 128x32 without aspect distortion");

        const auto large = computeDetInputDimensions(2560, 1280, 1280);
        ok &= expect(large.isValid() && large.scaledWidth == 1280 && large.scaledHeight == 640 &&
                         large.paddedWidth == 1280 && large.paddedHeight == 640,
                     "2560x1280 caps proportionally at 1280x640");
    }

    // 2. extractDbNetTextBoxes: 3 text blobs + 1px noise + low-score blob + padding-zone ignored
    {
        constexpr int kMapW = 128;
        constexpr int kMapH = 96;
        constexpr int kValidW = 100;
        constexpr int kValidH = 80;
        std::vector<float> prob(static_cast<std::size_t>(kMapW * kMapH), 0.0f);

        const auto fillBlob = [&](int x0, int y0, int x1, int y1, float val) {
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    prob[static_cast<std::size_t>(y * kMapW + x)] = val;
                }
            }
        };

        // Line 2 (lower Y)
        fillBlob(10, 50, 70, 58, 0.85f);
        // Line 1 right box
        fillBlob(55, 14, 90, 22, 0.90f);
        // Line 1 left box (same visual line as Line 1 right box)
        fillBlob(8, 12, 42, 20, 0.88f);
        // 1px noise speck (must be filtered)
        fillBlob(2, 2, 2, 2, 0.95f);
        // Low-confidence blob below boxScoreThreshold 0.50 (must be filtered)
        fillBlob(10, 32, 30, 38, 0.35f);
        // Blob strictly inside right padding zone [100..127] (must be ignored)
        fillBlob(105, 10, 120, 20, 0.95f);

        const auto boxes = extractDbNetTextBoxes(prob, kMapW, kMapH, kValidW, kValidH, 200, 160);
        ok &= expect(boxes.size() == 3U, "Must extract exactly 3 valid text boxes (filtering noise/low-score/padding)");
        for (const auto& b : boxes) {
            ok &= expect(b.left() >= 0 && b.top() >= 0 && b.right() <= 200 && b.bottom() <= 160,
                         "Unclipped boxes must clamp strictly inside [0, origW] x [0, origH]");
        }

        // Reading-order grouping: Line 1 (left then right), then Line 2
        const auto lines = groupAndSortTextBoxes(boxes);
        ok &= expect(lines.size() == 2U, "Boxes must group into 2 visual lines");
        if (lines.size() == 2U) {
            ok &= expect(lines[0].size() == 2U, "Line 1 must contain 2 boxes");
            ok &= expect(lines[1].size() == 1U, "Line 2 must contain 1 box");
            if (lines[0].size() == 2U) {
                ok &= expect(lines[0][0].left() < lines[0][1].left(),
                             "Line 1 boxes must sort left-to-right");
            }
            ok &= expect(lines[0][0].centerY() < lines[1][0].centerY(),
                         "Lines must sort top-to-bottom");
        }
    }

    // 3. joinOcrLineSegments: smart CJK/ASCII spacing + wide column gap
    {
        const std::vector<std::string> cjkTight = {"中文", "测试"};
        const std::vector<int> smallGap = {4};
        ok &= expectEq(joinOcrLineSegments(cjkTight, smallGap, 24),
                       "中文测试",
                       "Adjacent CJK segments with small gap join without space");

        const std::vector<int> wideGap = {48};
        ok &= expectEq(joinOcrLineSegments(cjkTight, wideGap, 24),
                       "中文 测试",
                       "CJK segments separated by wide column gap insert space");

        const std::vector<std::string> asciiSegs = {"Hello", "World"};
        ok &= expectEq(joinOcrLineSegments(asciiSegs, smallGap, 24),
                       "Hello World",
                       "ASCII segments join with single space");
    }

    return ok;
}

bool testCtcDecoder() {
    bool ok = true;

    // 1. Dictionary parsing (LF, CRLF, UTF-8 Chinese + ASCII)
    {
        const auto dict = parseCharacterDictionary("H\r\ne\nl\r\no\n中\n文\n");
        ok &= expect(dict.size() == 6U, "Dictionary must parse 6 entries across LF/CRLF");
        if (dict.size() == 6U) {
            ok &= expectEq(dict[0], "H", "Entry 0 = H");
            ok &= expectEq(dict[4], "中", "Entry 4 = 中");
            ok &= expectEq(dict[5], "文", "Entry 5 = 文");
        }
    }

    // 2. Greedy CTC decoding: blank skipping, consecutive duplicate collapsing, repeated char
    //    across blank ("Hello"), and trailing space token at index N + 1
    {
        const std::vector<std::string> dict = {"H", "e", "l", "o", "中", "文"};
        // Classes: 0=blank, 1=H, 2=e, 3=l, 4=o, 5=中, 6=文, 7=space (N + 2 = 8)
        constexpr int kNumClasses = 8;
        // Sequence: [H, H, blank, e, l, l, blank, l, o, space, 中, 文, blank]
        const std::vector<int> seq = {1, 1, 0, 2, 3, 3, 0, 3, 4, 7, 5, 6, 0};
        const int steps = static_cast<int>(seq.size());
        std::vector<float> probs(static_cast<std::size_t>(steps * kNumClasses), 0.01f);
        for (int t = 0; t < steps; ++t) {
            probs[static_cast<std::size_t>(t * kNumClasses + seq[static_cast<std::size_t>(t)])] =
                0.92f;
        }

        const auto res = decodeCtcGreedy(probs, steps, kNumClasses, dict, 0.50f);
        ok &= expectEq(res.text, "Hello 中文", "CTC greedy decode with blank, duplicates, and space");
        ok &= expect(res.meanScore > 0.90f && res.tokenCount == 8,
                     "CTC mean score and emitted token count accurate");
    }

    // 3. Low-confidence rejection + raw logit softmax safety
    {
        const std::vector<std::string> dict = {"A", "B"};
        constexpr int kNumClasses = 4;
        // Raw logits where class 1 slightly edges out others (softmax prob ~ 0.35 < 0.50)
        const std::vector<float> lowLogits = {
            0.0f, 0.3f, 0.0f, 0.0f,
        };
        const auto lowRes = decodeCtcGreedy(lowLogits, 1, kNumClasses, dict, 0.50f);
        ok &= expect(lowRes.text.empty() && lowRes.meanScore < 0.50f,
                     "Low-confidence raw logits suppressed below minMeanScore");

        // Strong raw logits (softmax prob > 0.99)
        const std::vector<float> highLogits = {
            -5.0f, 6.0f, -5.0f, -5.0f,
            -5.0f, -5.0f, 6.0f, -5.0f,
        };
        const auto highRes = decodeCtcGreedy(highLogits, 2, kNumClasses, dict, 0.50f);
        ok &= expectEq(highRes.text, "AB", "High-confidence raw logits decode cleanly");
        ok &= expect(highRes.meanScore > 0.99f, "Softmax probability on strong logits > 0.99");
    }

    return ok;
}

bool testOcrOverlayLayoutGrouping() {
    bool ok = true;

    // 1. mergeAdjacentRowBoxes: tight words merge; wide 2-column / button gap stays separate
    {
        const std::vector<OcrTextLineBox> row = {
            {.bounds = {10, 20, 50, 18}, .text = "Hello"},
            {.bounds = {68, 20, 52, 18}, .text = "World"},     // gap 8 <= max(36, 24) -> merge
            {.bounds = {220, 20, 60, 18}, .text = "Cancel"},   // gap 100 > 36 -> stay separate
        };
        const auto merged = mergeAdjacentRowBoxes(row);
        ok &= expect(merged.size() == 2U,
                     "mergeAdjacentRowBoxes must merge tight words and split wide column gap");
        if (merged.size() == 2U) {
            ok &= expectEq(merged[0].text, "Hello World", "Merged English tokens insert single space");
            ok &= expect(merged[0].bounds == PhysicalRect{10, 20, 110, 18},
                         "Merged box bounds must unite adjacent tokens cleanly");
            ok &= expectEq(merged[1].text, "Cancel", "Second column button must stay separate");
            ok &= expect(merged[1].bounds == PhysicalRect{220, 20, 60, 18},
                         "Separate button bounds must remain untouched");
        }

        const std::vector<OcrTextLineBox> cjkRow = {
            {.bounds = {10, 10, 40, 20}, .text = "覆盖"},
            {.bounds = {54, 10, 40, 20}, .text = "翻译"},
        };
        const auto mergedCjk = mergeAdjacentRowBoxes(cjkRow);
        ok &= expect(mergedCjk.size() == 1U && mergedCjk[0].text == "覆盖翻译",
                     "Adjacent CJK row boxes must join without spurious spaces");
    }

    // 2. groupOcrLinesForOverlay: paragraph merge (EN + CJK) & heading/body separation
    {
        const std::vector<OcrTextLineBox> lines = {
            // Heading (height 38) directly above 2-line body (height 18) -> heading stays separate
            {.bounds = {20, 10, 220, 38}, .text = "Release Notes"},
            {.bounds = {20, 54, 300, 18}, .text = "First sentence of the"},
            {.bounds = {20, 78, 260, 18}, .text = "paragraph body text."},
            // Separate CJK paragraph further down (vertical gap 50 > 0.65 * 18)
            {.bounds = {20, 146, 240, 20}, .text = "这是一段中文段落"},
            {.bounds = {20, 172, 200, 20}, .text = "第二行无缝衔接。"},
        };
        const auto blocks = groupOcrLinesForOverlay(lines, 600, 300);
        ok &= expect(blocks.size() == 3U,
                     "Must separate heading from body and separate paragraphs across vertical gaps");
        if (blocks.size() == 3U) {
            ok &= expectEq(blocks[0].sourceText, "Release Notes", "Block 0 must be heading alone");
            ok &= expect(blocks[0].lineCount == 1, "Heading block lineCount must be 1");
            ok &= expectEq(blocks[1].sourceText,
                           "First sentence of the paragraph body text.",
                           "Body paragraph lines must merge with space");
            ok &= expect(blocks[1].lineCount == 2, "English body paragraph lineCount must be 2");
            ok &= expectEq(blocks[2].sourceText,
                           "这是一段中文段落第二行无缝衔接。",
                           "CJK paragraph lines must merge without spurious spaces");
            ok &= expect(blocks[2].lineCount == 2, "CJK paragraph lineCount must be 2");
        }
    }

    // 3. Two-column layout: left and right columns never merge across column gutter
    {
        const std::vector<OcrTextLineBox> twoCol = {
            {.bounds = {20, 20, 180, 18}, .text = "Left line one"},
            {.bounds = {260, 20, 180, 18}, .text = "Right line one"},
            {.bounds = {20, 44, 170, 18}, .text = "Left line two"},
            {.bounds = {260, 44, 175, 18}, .text = "Right line two"},
        };
        const auto blocks = groupOcrLinesForOverlay(twoCol, 500, 200);
        ok &= expect(blocks.size() == 2U,
                     "Two-column layout must produce 2 independent column paragraph blocks");
        if (blocks.size() == 2U) {
            ok &= expect(blocks[0].sourceText.find("Left") != std::string::npos &&
                             blocks[0].sourceText.find("Right") == std::string::npos,
                         "Left column block must never absorb right column text");
            ok &= expect(blocks[1].sourceText.find("Right") != std::string::npos &&
                             blocks[1].sourceText.find("Left") == std::string::npos,
                         "Right column block must never absorb left column text");
        }
    }

    // 4. Out-of-bounds clamping & kMaxOverlayBlocks (60) cap
    {
        std::vector<OcrTextLineBox> many;
        many.reserve(80);
        for (int i = 0; i < 80; ++i) {
            many.push_back(OcrTextLineBox{
                .bounds = {-5, i * 40, 120, 16},
                .text = "Row " + std::to_string(i),
            });
        }
        const auto blocks = groupOcrLinesForOverlay(many, 400, 3500);
        ok &= expect(blocks.size() == kMaxOverlayBlocks,
                     "groupOcrLinesForOverlay must cap output strictly at kMaxOverlayBlocks (60)");
        for (const auto& b : blocks) {
            ok &= expect(b.bounds.left() >= 0 && b.bounds.top() >= 0 &&
                             b.bounds.right() <= 400 && b.bounds.bottom() <= 3500,
                         "All grouped overlay blocks must clamp inside [0..imgW) x [0..imgH)");
        }
    }

    return ok;
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    bool ok = true;
    ok &= testComputeOcrTargetSize();
    ok &= testJoinOcrLines();
    ok &= testAppSettingsOcrLanguagePersistence();
    ok &= testDbNetPostProcessor();
    ok &= testCtcDecoder();
    ok &= testOcrOverlayLayoutGrouping();

    if (!ok) {
        return EXIT_FAILURE;
    }

    std::cout << "All OCR core, DBNet, CTC, and config tests passed.\n";
    return EXIT_SUCCESS;
}
