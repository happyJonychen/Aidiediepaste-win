#pragma once

#include "platform/ISubElementDetector.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>

namespace aidiediepaste::platform {

// Dedicated lazily-started background MTA COM worker for Tier 2 sub-element auto-detection.
// Never invokes UIA/COM on the GUI thread, enforces strict BFS depth/node/time caps,
// coalesces rapid hover targets, and degrades gracefully on UIPI-protected elevated windows.
class WinSubElementDetector final : public ISubElementDetector {
public:
    WinSubElementDetector() = default;
    ~WinSubElementDetector() override;

    WinSubElementDetector(const WinSubElementDetector&) = delete;
    WinSubElementDetector& operator=(const WinSubElementDetector&) = delete;

    void requestSubElements(SubElementRequest request, SubElementCallback onReady) override;
    void cancelPending(std::uint64_t newSessionGeneration) override;
    void shutdown() override;

private:
    struct PendingWork {
        SubElementRequest request;
        SubElementCallback callback;
    };

    void workerLoop();

    std::mutex mutex_;
    std::condition_variable cv_;
    std::optional<PendingWork> pendingWork_;
    std::thread workerThread_;
    bool workerStarted_ = false;
    bool shuttingDown_ = false;
    std::uint64_t currentGeneration_ = 0;
    std::atomic<std::uint64_t> activeGeneration_{0};
    std::atomic<bool> shuttingDownFlag_{false};
};

} // namespace aidiediepaste::platform
