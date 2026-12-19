#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"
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

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    bool ok = true;
    ok &= testComputeOcrTargetSize();
    ok &= testJoinOcrLines();
    ok &= testAppSettingsOcrLanguagePersistence();

    if (!ok) {
        return EXIT_FAILURE;
    }

    std::cout << "All OCR core and config tests passed.\n";
    return EXIT_SUCCESS;
}
