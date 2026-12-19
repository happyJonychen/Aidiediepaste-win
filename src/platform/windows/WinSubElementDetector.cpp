#include "platform/windows/WinSubElementDetector.h"

#include "core/capture/SubElementFilter.h"

#include <chrono>
#include <deque>
#include <utility>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <uiautomation.h>

namespace aidiediepaste::platform {
namespace {

constexpr int kMaxDepth = 6;
constexpr int kMaxVisitedNodes = 400;
constexpr int kMaxScanTimeMs = 100;
constexpr int kMaxChildHwnds = 256;

template <typename T>
class ComPtr {
public:
    ComPtr() noexcept = default;
    ~ComPtr() noexcept { reset(); }

    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    ComPtr(ComPtr&& other) noexcept : ptr_(other.ptr_) { other.ptr_ = nullptr; }
    ComPtr& operator=(ComPtr&& other) noexcept {
        if (this != &other) {
            reset();
            ptr_ = other.ptr_;
            other.ptr_ = nullptr;
        }
        return *this;
    }

    void reset() noexcept {
        if (ptr_ != nullptr) {
            ptr_->Release();
            ptr_ = nullptr;
        }
    }

    [[nodiscard]] T** put() noexcept {
        reset();
        return &ptr_;
    }

    [[nodiscard]] T* get() const noexcept { return ptr_; }
    [[nodiscard]] T* operator->() const noexcept { return ptr_; }
    [[nodiscard]] explicit operator bool() const noexcept { return ptr_ != nullptr; }

private:
    T* ptr_ = nullptr;
};

struct ChildHwndEnumContext {
    std::vector<core::RawSubElementRect>* rawRects = nullptr;
    const std::atomic<std::uint64_t>* activeGeneration = nullptr;
    const std::atomic<bool>* shuttingDown = nullptr;
    std::uint64_t sessionGeneration = 0;
    int collectedCount = 0;
};

BOOL CALLBACK enumChildHwndProc(HWND childHwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<ChildHwndEnumContext*>(lParam);
    if (ctx == nullptr || childHwnd == nullptr) {
        return FALSE;
    }
    if (ctx->shuttingDown->load(std::memory_order_acquire) ||
        ctx->activeGeneration->load(std::memory_order_acquire) != ctx->sessionGeneration) {
        return FALSE;
    }
    if (ctx->collectedCount >= kMaxChildHwnds) {
        return FALSE;
    }
    if (::IsWindowVisible(childHwnd) == FALSE) {
        return TRUE;
    }

    RECT rect{};
    if (::GetWindowRect(childHwnd, &rect) != FALSE &&
        rect.right > rect.left && rect.bottom > rect.top) {
        ctx->rawRects->push_back(core::RawSubElementRect{
            .left = static_cast<double>(rect.left),
            .top = static_cast<double>(rect.top),
            .right = static_cast<double>(rect.right),
            .bottom = static_cast<double>(rect.bottom),
        });
        ++ctx->collectedCount;
    }
    return TRUE;
}

struct BfsNode {
    ComPtr<IUIAutomationElement> element;
    int depth = 0;
    bool childrenCached = false;
};

void collectBoundedUiaSubElements(IUIAutomation* automation,
                                  IUIAutomationCacheRequest* cacheRequest,
                                  HWND hwnd,
                                  core::PhysicalRect windowBounds,
                                  std::uint64_t sessionGeneration,
                                  const std::atomic<std::uint64_t>& activeGeneration,
                                  const std::atomic<bool>& shuttingDown,
                                  std::vector<core::RawSubElementRect>& rawRects) {
    if (automation == nullptr || cacheRequest == nullptr) {
        return;
    }

    const auto isCancelled = [&]() noexcept {
        return shuttingDown.load(std::memory_order_acquire) ||
               activeGeneration.load(std::memory_order_acquire) != sessionGeneration;
    };

    if (isCancelled()) {
        return;
    }

    const auto scanStart = std::chrono::steady_clock::now();
    const auto isTimedOut = [&]() noexcept {
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now() - scanStart)
                                   .count();
        return elapsedMs >= kMaxScanTimeMs;
    };

    // ElementFromHandleBuildCache targets the pre-snapped HWND directly (zero overlay occlusion)
    // and fails gracefully with E_ACCESSDENIED on UIPI-protected elevated windows.
    ComPtr<IUIAutomationElement> root;
    if (FAILED(automation->ElementFromHandleBuildCache(hwnd, cacheRequest, root.put())) || !root) {
        return;
    }

    std::deque<BfsNode> queue;
    queue.push_back(BfsNode{
        .element = std::move(root),
        .depth = 0,
        .childrenCached = true,
    });

    int visitedNodes = 0;
    while (!queue.empty()) {
        if (isCancelled() || visitedNodes >= kMaxVisitedNodes || isTimedOut()) {
            break;
        }

        BfsNode node = std::move(queue.front());
        queue.pop_front();
        ++visitedNodes;

        if (node.depth > 0) {
            // Strictly read cached properties only (never get_Current*).
            BOOL isOffscreen = FALSE;
            if (SUCCEEDED(node.element->get_CachedIsOffscreen(&isOffscreen)) &&
                isOffscreen != FALSE) {
                continue;
            }

            RECT br{};
            if (SUCCEEDED(node.element->get_CachedBoundingRectangle(&br))) {
                if (br.right > br.left && br.bottom > br.top) {
                    const bool disjoint = (br.right <= windowBounds.left()) ||
                                          (br.left >= windowBounds.right()) ||
                                          (br.bottom <= windowBounds.top()) ||
                                          (br.top >= windowBounds.bottom());
                    if (disjoint) {
                        continue;
                    }
                    rawRects.push_back(core::RawSubElementRect{
                        .left = static_cast<double>(br.left),
                        .top = static_cast<double>(br.top),
                        .right = static_cast<double>(br.right),
                        .bottom = static_cast<double>(br.bottom),
                    });
                }
                // Empty {0,0,0,0} layout wrappers are not recorded, but still descended below
                // because some UI frameworks host visible children inside zero-rect containers.
            }
        }

        // Leaf depth savings: skip BuildUpdatedCache + GetCachedChildren at depth == kMaxDepth.
        if (node.depth >= kMaxDepth) {
            continue;
        }
        if (visitedNodes + static_cast<int>(queue.size()) >= kMaxVisitedNodes) {
            continue;
        }
        if (isCancelled() || isTimedOut()) {
            break;
        }

        ComPtr<IUIAutomationElement> updatedNode;
        IUIAutomationElement* sourceElem = node.element.get();
        if (!node.childrenCached) {
            if (FAILED(node.element->BuildUpdatedCache(cacheRequest, updatedNode.put())) ||
                !updatedNode) {
                continue;
            }
            sourceElem = updatedNode.get();
        }

        ComPtr<IUIAutomationElementArray> children;
        if (FAILED(sourceElem->GetCachedChildren(children.put())) || !children) {
            continue;
        }

        int childCount = 0;
        if (FAILED(children->get_Length(&childCount)) || childCount <= 0) {
            continue;
        }

        for (int i = 0; i < childCount; ++i) {
            if (isCancelled() ||
                visitedNodes + static_cast<int>(queue.size()) >= kMaxVisitedNodes) {
                break;
            }
            ComPtr<IUIAutomationElement> child;
            if (SUCCEEDED(children->GetElement(i, child.put())) && child) {
                queue.push_back(BfsNode{
                    .element = std::move(child),
                    .depth = node.depth + 1,
                    .childrenCached = false,
                });
            }
        }
    }
}

} // namespace

WinSubElementDetector::~WinSubElementDetector() {
    shutdown();
}

void WinSubElementDetector::requestSubElements(SubElementRequest request,
                                               SubElementCallback onReady) {
    if (request.windowHandle == 0 || request.windowBounds.isEmpty() || !onReady) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (shuttingDown_) {
            return;
        }
        // Monotonic generation guard: ignore stale requests from superseded generations.
        if (request.sessionGeneration < currentGeneration_) {
            return;
        }
        if (request.sessionGeneration > currentGeneration_) {
            currentGeneration_ = request.sessionGeneration;
            activeGeneration_.store(currentGeneration_, std::memory_order_release);
        }

        if (!workerStarted_) {
            workerStarted_ = true;
            workerThread_ = std::thread(&WinSubElementDetector::workerLoop, this);
        }

        // Latest-request coalescing: replace any unstarted queued request.
        pendingWork_ = PendingWork{
            .request = request,
            .callback = std::move(onReady),
        };
    }
    cv_.notify_one();
}

void WinSubElementDetector::cancelPending(std::uint64_t newSessionGeneration) {
    std::lock_guard<std::mutex> lock(mutex_);
    pendingWork_.reset();
    if (newSessionGeneration > currentGeneration_) {
        currentGeneration_ = newSessionGeneration;
        activeGeneration_.store(currentGeneration_, std::memory_order_release);
    }
}

void WinSubElementDetector::shutdown() {
    std::thread threadToJoin;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (shuttingDown_) {
            return;
        }
        shuttingDown_ = true;
        shuttingDownFlag_.store(true, std::memory_order_release);
        pendingWork_.reset();
        ++currentGeneration_;
        activeGeneration_.store(currentGeneration_, std::memory_order_release);
        threadToJoin = std::move(workerThread_);
    }
    cv_.notify_all();
    if (threadToJoin.joinable()) {
        threadToJoin.join();
    }
}

void WinSubElementDetector::workerLoop() {
    const HRESULT coHr = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comInitialized = SUCCEEDED(coHr);

    // Inner scope guarantees every COM interface is released strictly BEFORE ::CoUninitialize().
    {
        ComPtr<IUIAutomation> automation;
        ComPtr<IUIAutomationCondition> controlViewCondition;
        ComPtr<IUIAutomationCacheRequest> cacheRequest;

        if (comInitialized || coHr == RPC_E_CHANGED_MODE) {
            if (SUCCEEDED(::CoCreateInstance(CLSID_CUIAutomation,
                                             nullptr,
                                             CLSCTX_INPROC_SERVER,
                                             IID_PPV_ARGS(automation.put()))) &&
                automation) {
                if (SUCCEEDED(automation->get_ControlViewCondition(controlViewCondition.put())) &&
                    controlViewCondition &&
                    SUCCEEDED(automation->CreateCacheRequest(cacheRequest.put())) &&
                    cacheRequest) {
                    // Explicit ControlView filter + batched Element|Children caching.
                    const HRESULT hrFilter =
                        cacheRequest->put_TreeFilter(controlViewCondition.get());
                    const HRESULT hrScope = cacheRequest->put_TreeScope(
                        static_cast<TreeScope>(TreeScope_Element | TreeScope_Children));
                    const HRESULT hrMode =
                        cacheRequest->put_AutomationElementMode(AutomationElementMode_Full);
                    const HRESULT hrRect =
                        cacheRequest->AddProperty(UIA_BoundingRectanglePropertyId);
                    const HRESULT hrOffscreen =
                        cacheRequest->AddProperty(UIA_IsOffscreenPropertyId);

                    if (FAILED(hrFilter) || FAILED(hrScope) || FAILED(hrMode) ||
                        FAILED(hrRect) || FAILED(hrOffscreen)) {
                        cacheRequest.reset();
                    }
                } else {
                    cacheRequest.reset();
                }
            }
        }

        const DWORD ownPid = ::GetCurrentProcessId();

        for (;;) {
            PendingWork work;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this]() { return shuttingDown_ || pendingWork_.has_value(); });
                if (shuttingDown_) {
                    break;
                }
                work = std::move(*pendingWork_);
                pendingWork_.reset();
            }

            const std::uint64_t gen = work.request.sessionGeneration;
            if (shuttingDownFlag_.load(std::memory_order_acquire) ||
                activeGeneration_.load(std::memory_order_acquire) != gen) {
                continue;
            }

            std::vector<core::PhysicalRect> subRects;
            const HWND hwnd = reinterpret_cast<HWND>(work.request.windowHandle);
            if (hwnd != nullptr && ::IsWindow(hwnd) != FALSE) {
                DWORD targetPid = 0;
                ::GetWindowThreadProcessId(hwnd, &targetPid);
                if (targetPid != 0 && targetPid != ownPid) {
                    std::vector<core::RawSubElementRect> rawRects;
                    rawRects.reserve(128);

                    // 1. Fast bounded Win32 EnumChildWindows pass.
                    ChildHwndEnumContext childCtx{
                        .rawRects = &rawRects,
                        .activeGeneration = &activeGeneration_,
                        .shuttingDown = &shuttingDownFlag_,
                        .sessionGeneration = gen,
                        .collectedCount = 0,
                    };
                    ::EnumChildWindows(hwnd, enumChildHwndProc, reinterpret_cast<LPARAM>(&childCtx));

                    // 2. Bounded batched UIA BFS (ControlView, depth<=6, nodes<=400, <=100ms).
                    if (!shuttingDownFlag_.load(std::memory_order_acquire) &&
                        activeGeneration_.load(std::memory_order_acquire) == gen) {
                        collectBoundedUiaSubElements(automation.get(),
                                                     cacheRequest.get(),
                                                     hwnd,
                                                     work.request.windowBounds,
                                                     gen,
                                                     activeGeneration_,
                                                     shuttingDownFlag_,
                                                     rawRects);
                    }

                    if (!shuttingDownFlag_.load(std::memory_order_acquire) &&
                        activeGeneration_.load(std::memory_order_acquire) == gen) {
                        subRects =
                            core::sanitizeSubElementRects(rawRects, work.request.windowBounds);
                    }
                }
            }

            if (!shuttingDownFlag_.load(std::memory_order_acquire) &&
                activeGeneration_.load(std::memory_order_acquire) == gen &&
                work.callback) {
                work.callback(gen, work.request.windowHandle, std::move(subRects));
            }
        }
    }

    if (comInitialized) {
        ::CoUninitialize();
    }
}

} // namespace aidiediepaste::platform
