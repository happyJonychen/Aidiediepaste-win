#pragma once

#include "platform/IOcrService.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace aidiediepaste::platform {

// Offline PP-OCRv4 Mobile OCR service backed by dynamically loaded ONNX Runtime C API
// (`onnxruntime.dll`, zero link-time dependency, zero OpenCV, zero startup overhead).
//
// Asset layout under `<root>` (defaults to `<exe_dir>`):
//   - `<root>/onnxruntime.dll`
//   - `<root>/ocr/ch_PP-OCRv4_det_infer.onnx`
//   - `<root>/ocr/ch_PP-OCRv4_rec_infer.onnx`
//
// Lifecycle & memory invariants:
// - Constructor performs zero disk/DLL/thread work.
// - Lazily loads `onnxruntime.dll` and creates a single `OrtEnv` on first OCR invocation.
// - Per-session `OrtSession`s are destroyed on `releaseIdleResources()` (and after ~5 s idle)
//   followed by `HeapCompact(GetProcessHeap(), 0)` so idle tray RAM rebounds <= 35 MB.
// - Safe teardown on `shutdown()`: releases `detSession_` / `recSession_` first, then `OrtEnv`,
//   then joins worker thread; never calls `FreeLibrary` during late process teardown.
class RapidOcrService final : public IOcrService {
public:
    explicit RapidOcrService(std::filesystem::path assetRootOverride = {});
    ~RapidOcrService() override;

    RapidOcrService(const RapidOcrService&) = delete;
    RapidOcrService& operator=(const RapidOcrService&) = delete;

    // Fast file-presence check (never loads onnxruntime.dll or models).
    [[nodiscard]] bool isRapidOcrAvailable() const override;

    [[nodiscard]] std::vector<OcrLanguageInfo> availableLanguages() const override;
    void recognizeAsync(OcrRequest request, OcrCallback onDone) override;
    void cancelPending(std::uint64_t newGeneration) override;
    void releaseIdleResources() override;
    void shutdown() override;

private:
    struct AssetPaths {
        std::filesystem::path dllPath;
        std::filesystem::path detModelPath;
        std::filesystem::path recModelPath;

        [[nodiscard]] bool allPresent() const noexcept;
    };

    struct PendingWork {
        std::uint64_t internalToken = 0;
        OcrRequest request;
        OcrCallback callback;
    };

    [[nodiscard]] AssetPaths resolveAssetPaths() const;
    void workerLoop();

    std::filesystem::path assetRootOverride_;

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::optional<PendingWork> pendingWork_;
    bool releaseRequested_ = false;
    std::thread workerThread_;
    bool workerStarted_ = false;
    bool shuttingDown_ = false;
    std::uint64_t currentToken_ = 0;
    std::atomic<std::uint64_t> activeToken_{0};
    std::atomic<bool> shuttingDownFlag_{false};
};

} // namespace aidiediepaste::platform
