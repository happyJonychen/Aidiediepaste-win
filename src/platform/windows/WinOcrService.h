#pragma once

#include "platform/IOcrService.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace aidiediepaste::platform {

// Lazily-started single-thread MTA WinRT worker backed by Windows built-in Windows.Media.Ocr.
// - 0 ms cold startup and 0 KB idle RAM before first OCR invocation.
// - Releases SoftwareBitmap, IBuffer, OcrEngine, and OcrResult immediately after each request.
// - Joins cleanly on shutdown() with lock-synchronized cancel/shutdown wakeup.
class WinOcrService final : public IOcrService {
public:
    WinOcrService() = default;
    ~WinOcrService() override;

    WinOcrService(const WinOcrService&) = delete;
    WinOcrService& operator=(const WinOcrService&) = delete;

    [[nodiscard]] std::vector<OcrLanguageInfo> availableLanguages() const override;
    // Queries installed Windows.Media.Ocr languages on the calling background worker thread
    // (initializes WinRT MTA for the call scope; never call from the GUI thread).
    [[nodiscard]] static std::vector<OcrLanguageInfo> queryInstalledLanguagesOnWorkerThread();
    void recognizeAsync(OcrRequest request, OcrCallback onDone) override;
    void cancelPending(std::uint64_t newGeneration) override;
    void shutdown() override;

private:
    struct PendingWork {
        std::uint64_t internalToken = 0;
        OcrRequest request;
        OcrCallback callback;
    };

    void workerLoop();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::optional<PendingWork> pendingWork_;
    std::vector<OcrLanguageInfo> cachedLanguages_;
    std::thread workerThread_;
    void* cancelWakeEvent_ = nullptr; // Manual-reset Win32 HANDLE guarded by mutex_
    bool workerStarted_ = false;
    bool shuttingDown_ = false;
    std::uint64_t currentToken_ = 0;
    std::atomic<std::uint64_t> activeToken_{0};
    std::atomic<bool> shuttingDownFlag_{false};
};

} // namespace aidiediepaste::platform
