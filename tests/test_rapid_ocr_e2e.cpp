#include "platform/windows/HybridOcrService.h"
#include "platform/windows/RapidOcrService.h"

#include <QColor>
#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QString>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <iostream>
#include <string>
#include <string_view>

namespace {

using namespace aidiediepaste::platform;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

OcrResultData runSync(IOcrService& svc,
                      const QImage& img,
                      std::uint64_t gen,
                      const std::string& lang = "auto") {
    std::promise<OcrResultData> promise;
    auto future = promise.get_future();

    OcrRequest req;
    req.requestGeneration = gen;
    req.image = img;
    req.languageTag = lang;

    svc.recognizeAsync(std::move(req),
                       [&promise](std::uint64_t /*g*/, OcrResultData res) mutable {
                           promise.set_value(std::move(res));
                       });

    if (future.wait_for(std::chrono::seconds(30)) != std::future_status::ready) {
        OcrResultData timeoutRes;
        timeoutRes.errorKind = OcrErrorKind::Timeout;
        timeoutRes.detail = "E2E test timed out waiting for RapidOcrService";
        return timeoutRes;
    }
    return future.get();
}

QImage renderLines(int width,
                   int height,
                   const QColor& bg,
                   const QColor& fg,
                   int pixelSize,
                   const std::vector<QString>& lines,
                   int startY,
                   int lineStep) {
    QImage img(width, height, QImage::Format_ARGB32);
    img.fill(bg);

    QPainter painter(&img);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    QFont font;
    font.setFamilies({QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Segoe UI")});
    font.setPixelSize(pixelSize);
    painter.setFont(font);
    painter.setPen(fg);

    int y = startY;
    for (const QString& line : lines) {
        painter.drawText(24, y, line);
        y += lineStep;
    }
    return img;
}

bool containsSubstring(std::string_view haystack, std::string_view needle) noexcept {
    return haystack.find(needle) != std::string_view::npos;
}

} // namespace

int main(int argc, char* argv[]) {
    // Safeguard 1: QGuiApplication is required so QPainter::drawText() has QPlatformFontDatabase.
    QGuiApplication app(argc, argv);

    bool ok = true;

    // 1. Missing asset directory -> graceful unavailable report (zero crashes)
    {
        const auto missingDir =
            std::filesystem::temp_directory_path() / "aidiediepaste_nonexistent_ocr_assets_dir";
        RapidOcrService missingRapid(missingDir);
        ok &= expect(!missingRapid.isRapidOcrAvailable(),
                     "RapidOcrService must report unavailable when assets dir does not exist");
        missingRapid.shutdown();

        HybridOcrService missingHybrid(missingDir);
        ok &= expect(!missingHybrid.isRapidOcrAvailable(),
                     "HybridOcrService must report RapidOCR unavailable when assets are absent");
        missingHybrid.shutdown();
    }

    const std::filesystem::path cacheDir(AIDIEDIEPASTE_OCR_CACHE_DIR);
    RapidOcrService rapid(cacheDir);
    if (!rapid.isRapidOcrAvailable()) {
        std::cout << "SKIP: RapidOCR models/DLL not staged under '" << cacheDir.string()
                  << "'; skipping real-model E2E inference checks.\n";
        return ok ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    std::uint64_t gen = 1;

    // 2. Light-background bilingual Chinese + English + digits
    {
        const QImage lightImg = renderLines(
            680,
            130,
            QColor(0xFF, 0xFF, 0xFF),
            QColor(0x18, 0x18, 0x1B),
            26,
            {
                QString::fromUtf8("Aidiediepaste 离线文字识别 2026"),
                QString::fromUtf8("Hello World 12345"),
            },
            46,
            48);

        const auto res = runSync(rapid, lightImg, ++gen);
        std::cout << "[E2E Light] ok=" << res.ok << " text=[" << res.recognizedText << "]\n";
        ok &= expect(res.ok && res.engineKind == OcrEngineKind::RapidOcr,
                     "Light bilingual OCR must succeed via RapidOcr");
        ok &= expect(containsSubstring(res.recognizedText, "离线文字识别"),
                     "Light bilingual OCR must recognize Chinese phrase");
        ok &= expect(containsSubstring(res.recognizedText, "2026"),
                     "Light bilingual OCR must recognize digits 2026");
        ok &= expect(containsSubstring(res.recognizedText, "Hello") &&
                         containsSubstring(res.recognizedText, "12345"),
                     "Light bilingual OCR must recognize English + digits");
    }

    // 3. Dark-background (#1E1E1E) code + Chinese (verifies edge-color quiet padding!)
    {
        const QImage darkImg = renderLines(
            680,
            130,
            QColor(0x1E, 0x1E, 0x1E),
            QColor(0xE5, 0xE7, 0xEB),
            24,
            {
                QString::fromUtf8("const int status = 200;"),
                QString::fromUtf8("深色模式测试 OK"),
            },
            46,
            46);

        const auto res = runSync(rapid, darkImg, ++gen);
        std::cout << "[E2E Dark] ok=" << res.ok << " text=[" << res.recognizedText << "]\n";
        ok &= expect(res.ok && res.engineKind == OcrEngineKind::RapidOcr,
                     "Dark-mode OCR must succeed via RapidOcr");
        ok &= expect(containsSubstring(res.recognizedText, "status") &&
                         containsSubstring(res.recognizedText, "200"),
                     "Dark-mode OCR must recognize code line");
        ok &= expect(containsSubstring(res.recognizedText, "深色模式测试"),
                     "Dark-mode OCR must recognize light-on-dark Chinese");
    }

    // 4. Safeguard 1: Dense multi-line mixed Chinese + English paragraph (empirically verifies
    //    unclipRatio, line grouping, and BGR normalization against real PP-OCRv4 models!)
    {
        const QImage denseImg = renderLines(
            780,
            210,
            QColor(0xFF, 0xFF, 0xFF),
            QColor(0x11, 0x18, 0x27),
            20,
            {
                QString::fromUtf8("第一行：截图贴图工具支持离线识别。"),
                QString::fromUtf8("Second line: RapidOCR PP-OCRv4 engine."),
                QString::fromUtf8("第三行：支持多显示器混合缩放 150% 与 100%。"),
                QString::fromUtf8("Fourth line: Build 2026 release verified."),
            },
            36,
            34);

        const auto res = runSync(rapid, denseImg, ++gen);
        std::cout << "[E2E Dense Paragraph] ok=" << res.ok << " text=[\n"
                  << res.recognizedText << "\n]\n";
        ok &= expect(res.ok && res.engineKind == OcrEngineKind::RapidOcr,
                     "Dense multi-line paragraph OCR must succeed via RapidOcr");
        ok &= expect(containsSubstring(res.recognizedText, "第一行") &&
                         containsSubstring(res.recognizedText, "离线识别"),
                     "Dense paragraph line 1 must be recognized accurately");
        ok &= expect(containsSubstring(res.recognizedText, "RapidOCR") &&
                         containsSubstring(res.recognizedText, "PP-OCRv4"),
                     "Dense paragraph line 2 must be recognized accurately");
        ok &= expect(containsSubstring(res.recognizedText, "第三行") &&
                         containsSubstring(res.recognizedText, "150%"),
                     "Dense paragraph line 3 must be recognized accurately");
        ok &= expect(containsSubstring(res.recognizedText, "Fourth") &&
                         containsSubstring(res.recognizedText, "2026"),
                     "Dense paragraph line 4 must be recognized accurately");
    }

    // 5. Tiny single-line crop (< 48 px height) verifying tight-crop / single-line fallback
    {
        const QImage tinyImg = renderLines(
            260,
            36,
            QColor(0xFF, 0xFF, 0xFF),
            QColor(0x18, 0x18, 0x1B),
            20,
            {QString::fromUtf8("OCR 99.5%")},
            26,
            26);

        const auto res = runSync(rapid, tinyImg, ++gen);
        std::cout << "[E2E Tiny] ok=" << res.ok << " text=[" << res.recognizedText << "]\n";
        ok &= expect(res.ok && containsSubstring(res.recognizedText, "99.5"),
                     "Tiny single-line crop must recognize cleanly");
    }

    // 6. Idle session release + subsequent lazy re-initialization check
    {
        rapid.releaseIdleResources();
        const QImage reinitImg = renderLines(
            360,
            76,
            QColor(0xFF, 0xFF, 0xFF),
            QColor(0x18, 0x18, 0x1B),
            24,
            {QString::fromUtf8("Reinit OK 888")},
            46,
            40);
        const auto res = runSync(rapid, reinitImg, ++gen);
        std::cout << "[E2E After Release] ok=" << res.ok << " text=[" << res.recognizedText << "]\n";
        ok &= expect(res.ok && containsSubstring(res.recognizedText, "888"),
                     "RapidOcrService must cleanly re-initialize sessions after releaseIdleResources()");
    }

    rapid.shutdown();

    if (!ok) {
        return EXIT_FAILURE;
    }

    std::cout << "All real-model RapidOCR E2E tests passed.\n";
    return EXIT_SUCCESS;
}
