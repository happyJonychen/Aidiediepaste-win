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
#include <memory>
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

struct SyncOcrCallResult {
    bool completed = false;
    std::uint64_t finishedGeneration = 0;
    OcrResultData data;
};

SyncOcrCallResult runSyncDetailed(IOcrService& svc,
                                  const QImage& img,
                                  std::uint64_t gen,
                                  const std::string& lang = "auto") {
    auto promise = std::make_shared<std::promise<SyncOcrCallResult>>();
    auto future = promise->get_future();

    OcrRequest req;
    req.requestGeneration = gen;
    req.image = img;
    req.languageTag = lang;

    svc.recognizeAsync(std::move(req),
                       [promise](std::uint64_t finishedGen, OcrResultData res) mutable {
                           promise->set_value(SyncOcrCallResult{
                               .completed = true,
                               .finishedGeneration = finishedGen,
                               .data = std::move(res),
                           });
                       });

    if (future.wait_for(std::chrono::seconds(30)) != std::future_status::ready) {
        SyncOcrCallResult timeoutRes;
        timeoutRes.completed = false;
        timeoutRes.data.errorKind = OcrErrorKind::Timeout;
        timeoutRes.data.detail = "E2E test timed out waiting for IOcrService";
        return timeoutRes;
    }
    return future.get();
}

OcrResultData runSync(IOcrService& svc,
                      const QImage& img,
                      std::uint64_t gen,
                      const std::string& lang = "auto") {
    return runSyncDetailed(svc, img, gen, lang).data;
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

bool verifyTextLinesBounds(const OcrResultData& res,
                           const QImage& img,
                           std::size_t minExpectedLines,
                           const char* label) {
    bool ok = true;
    if (res.textLines.size() < minExpectedLines) {
        std::cerr << "FAIL [" << label << "]: expected at least " << minExpectedLines
                  << " textLines, got " << res.textLines.size() << '\n';
        return false;
    }
    for (const auto& line : res.textLines) {
        const bool validRect = line.bounds.width > 0 && line.bounds.height > 0 &&
                               line.bounds.left() >= 0 && line.bounds.top() >= 0 &&
                               line.bounds.right() <= img.width() &&
                               line.bounds.bottom() <= img.height();
        if (!validRect) {
            std::cerr << "FAIL [" << label << "]: textLine out of image bounds ["
                      << line.bounds.x << "," << line.bounds.y << " " << line.bounds.width << "x"
                      << line.bounds.height << "] for image " << img.width() << "x" << img.height()
                      << '\n';
            ok = false;
        }
        if (line.text.empty()) {
            std::cerr << "FAIL [" << label << "]: textLine has empty text\n";
            ok = false;
        }
    }
    return ok;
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
        ok &= verifyTextLinesBounds(res, lightImg, 2U, "E2E Light textLines");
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
        ok &= verifyTextLinesBounds(res, darkImg, 2U, "E2E Dark textLines");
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
        ok &= verifyTextLinesBounds(res, denseImg, 4U, "E2E Dense Paragraph textLines");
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
        ok &= verifyTextLinesBounds(res, tinyImg, 1U, "E2E Tiny textLines");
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

    // 7. Bug 3 Regression: Colliding raw caller generations (gen=1 after cancelPending(5))
    //    must NEVER be silently dropped on RapidOcrService.
    {
        rapid.cancelPending(5);
        const QImage pinImg = renderLines(
            420,
            80,
            QColor(0xFF, 0xFF, 0xFF),
            QColor(0x18, 0x18, 0x1B),
            24,
            {QString::fromUtf8("Pin OCR 777")},
            48,
            40);
        const auto callRes = runSyncDetailed(rapid, pinImg, 1);
        std::cout << "[E2E Colliding Gen Rapid] completed=" << callRes.completed
                  << " gen=" << callRes.finishedGeneration
                  << " ok=" << callRes.data.ok << " text=[" << callRes.data.recognizedText << "]\n";
        ok &= expect(callRes.completed && callRes.finishedGeneration == 1 && callRes.data.ok &&
                         containsSubstring(callRes.data.recognizedText, "777"),
                     "RapidOcrService must never silently drop gen=1 after cancelPending(5)");
    }

    // 8. Bug 3 Safeguard 3: Superseded / cancelled requests always deliver Cancelled (never hang).
    {
        const QImage firstImg = renderLines(
            420,
            80,
            QColor(0xFF, 0xFF, 0xFF),
            QColor(0x18, 0x18, 0x1B),
            24,
            {QString::fromUtf8("First Job 111")},
            48,
            40);
        const QImage secondImg = renderLines(
            420,
            80,
            QColor(0xFF, 0xFF, 0xFF),
            QColor(0x18, 0x18, 0x1B),
            24,
            {QString::fromUtf8("Second Job 222")},
            48,
            40);

        auto firstPromise = std::make_shared<std::promise<SyncOcrCallResult>>();
        auto firstFuture = firstPromise->get_future();
        auto secondPromise = std::make_shared<std::promise<SyncOcrCallResult>>();
        auto secondFuture = secondPromise->get_future();

        const std::uint64_t g1 = rapid.nextRequestGeneration();
        const std::uint64_t g2 = rapid.nextRequestGeneration();
        ok &= expect(g2 > g1, "IOcrService::nextRequestGeneration() must be strictly monotonic");

        rapid.recognizeAsync(
            OcrRequest{.requestGeneration = g1, .image = firstImg, .languageTag = "auto"},
            [firstPromise](std::uint64_t fg, OcrResultData res) mutable {
                firstPromise->set_value({true, fg, std::move(res)});
            });
        rapid.recognizeAsync(
            OcrRequest{.requestGeneration = g2, .image = secondImg, .languageTag = "auto"},
            [secondPromise](std::uint64_t fg, OcrResultData res) mutable {
                secondPromise->set_value({true, fg, std::move(res)});
            });

        ok &= expect(firstFuture.wait_for(std::chrono::seconds(30)) == std::future_status::ready,
                     "Superseded first OCR request must still invoke its callback (never hang)");
        ok &= expect(secondFuture.wait_for(std::chrono::seconds(30)) == std::future_status::ready,
                     "Superseding second OCR request must complete promptly");
        if (firstFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            const auto r1 = firstFuture.get();
            ok &= expect(r1.finishedGeneration == g1 &&
                             (r1.data.errorKind == OcrErrorKind::Cancelled || r1.data.ok),
                         "Superseded first request must deliver Cancelled or completed outcome");
        }
        if (secondFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            const auto r2 = secondFuture.get();
            ok &= expect(r2.finishedGeneration == g2 && r2.data.ok &&
                             containsSubstring(r2.data.recognizedText, "222"),
                         "Superseding second request must recognize cleanly");
        }
    }

    rapid.shutdown();

    // 9. Bug 3 End-to-End Regression on shared HybridOcrService:
    //    Capture OCR -> close/cancel -> releaseIdleResources -> Pin OCR -> Reverse Pin -> Capture
    //    plus raw colliding gen=1 < 5 verification.
    {
        HybridOcrService sharedHybrid(cacheDir);
        ok &= expect(sharedHybrid.isRapidOcrAvailable(),
                     "Shared HybridOcrService must detect staged RapidOCR assets");

        const QImage captureImg = renderLines(
            480,
            84,
            QColor(0xFF, 0xFF, 0xFF),
            QColor(0x18, 0x18, 0x1B),
            24,
            {QString::fromUtf8("Capture OCR 2026")},
            48,
            40);
        const QImage pinImg = renderLines(
            480,
            84,
            QColor(0xFF, 0xFF, 0xFF),
            QColor(0x18, 0x18, 0x1B),
            24,
            {QString::fromUtf8("Pin Window 9090")},
            48,
            40);

        // Step A: Caller 1 (Capture OCR) recognizes text, then ends capture (cancel + release).
        const std::uint64_t capGen1 = sharedHybrid.nextRequestGeneration();
        const auto capRes1 = runSyncDetailed(sharedHybrid, captureImg, capGen1);
        ok &= expect(capRes1.completed && capRes1.finishedGeneration == capGen1 &&
                         capRes1.data.ok && containsSubstring(capRes1.data.recognizedText, "2026"),
                     "Shared HybridOcrService Capture OCR step must succeed");
        sharedHybrid.cancelPending(sharedHybrid.nextRequestGeneration());
        sharedHybrid.releaseIdleResources();

        // Step B: Caller 2 (Pin Window OCR) runs on the SAME HybridOcrService instance.
        const std::uint64_t pinGen1 = sharedHybrid.nextRequestGeneration();
        ok &= expect(pinGen1 > capGen1, "Shared allocator must hand Pin OCR a strictly higher gen");
        const auto pinRes1 = runSyncDetailed(sharedHybrid, pinImg, pinGen1);
        std::cout << "[E2E Shared Hybrid Capture->Pin] completed=" << pinRes1.completed
                  << " ok=" << pinRes1.data.ok << " text=[" << pinRes1.data.recognizedText << "]\n";
        ok &= expect(pinRes1.completed && pinRes1.finishedGeneration == pinGen1 &&
                         pinRes1.data.ok && containsSubstring(pinRes1.data.recognizedText, "9090"),
                     "Pin OCR after Capture OCR + cancel/release must succeed without hanging");
        sharedHybrid.cancelPending(sharedHybrid.nextRequestGeneration());

        // Step C: Reverse order (Pin -> Capture) + raw colliding generation (gen = 1 < 5).
        sharedHybrid.cancelPending(5);
        const auto rawCollidingRes = runSyncDetailed(sharedHybrid, captureImg, 1);
        std::cout << "[E2E Shared Hybrid Colliding Gen=1] completed=" << rawCollidingRes.completed
                  << " gen=" << rawCollidingRes.finishedGeneration
                  << " ok=" << rawCollidingRes.data.ok << " text=["
                  << rawCollidingRes.data.recognizedText << "]\n";
        ok &= expect(rawCollidingRes.completed && rawCollidingRes.finishedGeneration == 1 &&
                         rawCollidingRes.data.ok &&
                         containsSubstring(rawCollidingRes.data.recognizedText, "2026"),
                     "Shared HybridOcrService must never drop colliding raw gen=1 after cancelPending(5)");

        sharedHybrid.shutdown();
    }

    if (!ok) {
        return EXIT_FAILURE;
    }

    std::cout << "All real-model RapidOCR + HybridOcrService E2E tests passed.\n";
    return EXIT_SUCCESS;
}
