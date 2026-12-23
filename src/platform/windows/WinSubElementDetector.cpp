#include "platform/windows/WinSubElementDetector.h"

#include "core/capture/SubElementFilter.h"

#include <algorithm>
#include <chrono>
#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <uiautomation.h>

namespace aidiediepaste::platform {
namespace {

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

struct TraversalNode {
    ComPtr<IUIAutomationElement> element;
    int depth = 0;
    bool childrenCached = false;
    core::PhysicalRect clippedRect;
};

std::string readCachedFrameworkAscii(IUIAutomationElement* elem) {
    std::string out;
    if (elem == nullptr) {
        return out;
    }
    BSTR rawFramework = nullptr;
    if (SUCCEEDED(elem->get_CachedFrameworkId(&rawFramework)) && rawFramework != nullptr) {
        const UINT len = ::SysStringLen(rawFramework);
        out.reserve(len);
        for (UINT idx = 0; idx < len; ++idx) {
            const wchar_t ch = rawFramework[idx];
            out.push_back((ch < 128U) ? static_cast<char>(ch) : '?');
        }
        ::SysFreeString(rawFramework);
    }
    return out;
}

// Returns true when UIA traversal completed normally (not cancelled, timed out, or
// expansion-budget capped), false if truncated early.
bool collectPointPrunedUiaSubElements(IUIAutomation* automation,
                                      IUIAutomationCacheRequest* cacheRequest,
                                      HWND hwnd,
                                      core::PhysicalRect windowBounds,
                                      std::optional<core::PhysicalPoint> cursorPoint,
                                      std::uint64_t sessionGeneration,
                                      const std::atomic<std::uint64_t>& activeGeneration,
                                      const std::atomic<bool>& shuttingDown,
                                      std::vector<core::RawSubElementRect>& rawRects,
                                      std::vector<core::PhysicalRect>& resolvedRects) {
    if (automation == nullptr || cacheRequest == nullptr) {
        return false;
    }

    const auto isCancelled = [&]() noexcept {
        return shuttingDown.load(std::memory_order_acquire) ||
               activeGeneration.load(std::memory_order_acquire) != sessionGeneration;
    };

    if (isCancelled()) {
        return false;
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
        // Mark windowBounds resolved so elevated / UIPI windows fall back cleanly to Tier 1
        // without re-probing on subsequent hover moves.
        resolvedRects.push_back(windowBounds);
        return false;
    }

    std::deque<TraversalNode> primaryQueue;
    std::deque<TraversalNode> emptyWrapperQueue;
    primaryQueue.push_back(TraversalNode{
        .element = std::move(root),
        .depth = 0,
        .childrenCached = true,
        .clippedRect = windowBounds,
    });

    int expandedNodes = 0;
    int recordedRects = 0;
    bool completedNormally = true;

    while (!primaryQueue.empty() || !emptyWrapperQueue.empty()) {
        if (isCancelled() || isTimedOut()) {
            completedNormally = false;
            break;
        }
        if (expandedNodes >= core::kMaxSubElementExpandedNodes) {
            completedNormally = false;
            break;
        }

        TraversalNode node;
        if (!primaryQueue.empty()) {
            node = std::move(primaryQueue.front());
            primaryQueue.pop_front();
        } else {
            node = std::move(emptyWrapperQueue.front());
            emptyWrapperQueue.pop_front();
        }

        ++expandedNodes;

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
            if (!node.clippedRect.isEmpty()) {
                resolvedRects.push_back(node.clippedRect);
            }
            continue;
        }

        int childCount = 0;
        if (FAILED(children->get_Length(&childCount)) || childCount <= 0) {
            if (!node.clippedRect.isEmpty()) {
                resolvedRects.push_back(node.clippedRect);
            }
            continue;
        }

        int emptyWrappersEnqueued = 0;
        bool abortedChildren = false;
        for (int i = 0; i < childCount; ++i) {
            if (isCancelled() || isTimedOut()) {
                completedNormally = false;
                abortedChildren = true;
                break;
            }

            ComPtr<IUIAutomationElement> child;
            if (FAILED(children->GetElement(i, child.put())) || !child) {
                continue;
            }

            // Strictly read cached properties only (never get_Current*).
            BOOL isOffscreen = FALSE;
            (void)child->get_CachedIsOffscreen(&isOffscreen);

            RECT br{};
            const bool hasRect = SUCCEEDED(child->get_CachedBoundingRectangle(&br));

            CONTROLTYPEID controlTypeId = 0;
            (void)child->get_CachedControlType(&controlTypeId);

            const std::string frameworkId = readCachedFrameworkAscii(child.get());

            const core::SubElementNodeInput nodeInput{
                .rawBounds =
                    core::RawSubElementRect{
                        .left = static_cast<double>(br.left),
                        .top = static_cast<double>(br.top),
                        .right = static_cast<double>(br.right),
                        .bottom = static_cast<double>(br.bottom),
                    },
                .hasValidBounds = hasRect,
                .isOffscreen = (isOffscreen != FALSE),
                .uiaControlTypeId = static_cast<int>(controlTypeId),
                .frameworkId = frameworkId,
            };

            const core::SubElementNodeDecision decision =
                core::evaluateSubElementNode(nodeInput, windowBounds, cursorPoint);

            if (decision.recordRect) {
                // Always record cursor-containing children even if a huge folder exceeds cap.
                if (recordedRects < core::kMaxSubElementRecordedRects || decision.containsCursor) {
                    rawRects.push_back(nodeInput.rawBounds);
                    ++recordedRects;
                    if (decision.markResolved) {
                        resolvedRects.push_back(decision.clippedRect);
                    }
                }
            }

            if (decision.descendChildren) {
                if (node.depth + 1 < core::kMaxSubElementDepth) {
                    if (decision.isEmptyWrapper) {
                        if (emptyWrappersEnqueued < core::kMaxEmptyWrapperDescentsPerNode) {
                            emptyWrapperQueue.push_back(TraversalNode{
                                .element = std::move(child),
                                .depth = node.depth + 1,
                                .childrenCached = false,
                                .clippedRect = {},
                            });
                            ++emptyWrappersEnqueued;
                        }
                    } else {
                        primaryQueue.push_back(TraversalNode{
                            .element = std::move(child),
                            .depth = node.depth + 1,
                            .childrenCached = false,
                            .clippedRect = decision.clippedRect,
                        });
                    }
                } else if (decision.recordRect) {
                    resolvedRects.push_back(decision.clippedRect);
                }
            }
        }

        if (!abortedChildren && !node.clippedRect.isEmpty()) {
            resolvedRects.push_back(node.clippedRect);
        }
    }

    return completedNormally;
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
    // Guarantee PerMonitorV2 physical virtual-desktop pixel coordinates from UIA on this
    // dedicated MTA worker thread across mixed-DPI multi-monitor setups.
    ::SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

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
                    const HRESULT hrControlType =
                        cacheRequest->AddProperty(UIA_ControlTypePropertyId);
                    const HRESULT hrFrameworkId =
                        cacheRequest->AddProperty(UIA_FrameworkIdPropertyId);

                    if (FAILED(hrFilter) || FAILED(hrScope) || FAILED(hrMode) ||
                        FAILED(hrRect) || FAILED(hrOffscreen) || FAILED(hrControlType) ||
                        FAILED(hrFrameworkId)) {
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

            SubElementScanResult scanResult;
            const HWND hwnd = reinterpret_cast<HWND>(work.request.windowHandle);
            if (hwnd != nullptr && ::IsWindow(hwnd) != FALSE) {
                DWORD targetPid = 0;
                ::GetWindowThreadProcessId(hwnd, &targetPid);
                if (targetPid != 0 && targetPid != ownPid) {
                    std::vector<core::RawSubElementRect> rawRects;
                    rawRects.reserve(128);
                    std::vector<core::PhysicalRect> resolvedRects;
                    resolvedRects.reserve(64);

                    // 1. Fast bounded Win32 EnumChildWindows pass (only on initial window probe).
                    if (work.request.includeChildHwnds) {
                        ChildHwndEnumContext childCtx{
                            .rawRects = &rawRects,
                            .activeGeneration = &activeGeneration_,
                            .shuttingDown = &shuttingDownFlag_,
                            .sessionGeneration = gen,
                            .collectedCount = 0,
                        };
                        ::EnumChildWindows(
                            hwnd, enumChildHwndProc, reinterpret_cast<LPARAM>(&childCtx));
                    }

                    // 2. Point-pruned deep UIA traversal (ControlView, depth<=16, expand<=64, <=100ms).
                    bool uiaCompletedNormally = false;
                    if (!shuttingDownFlag_.load(std::memory_order_acquire) &&
                        activeGeneration_.load(std::memory_order_acquire) == gen) {
                        const std::optional<core::PhysicalPoint> cursorOpt =
                            work.request.hasCursorPoint
                                ? std::optional<core::PhysicalPoint>{work.request.cursorPoint}
                                : std::nullopt;
                        uiaCompletedNormally = collectPointPrunedUiaSubElements(
                            automation.get(),
                            cacheRequest.get(),
                            hwnd,
                            work.request.windowBounds,
                            cursorOpt,
                            gen,
                            activeGeneration_,
                            shuttingDownFlag_,
                            rawRects,
                            resolvedRects);
                    }

                    if (!shuttingDownFlag_.load(std::memory_order_acquire) &&
                        activeGeneration_.load(std::memory_order_acquire) == gen) {
                        scanResult.subRects =
                            core::sanitizeSubElementRects(rawRects, work.request.windowBounds);

                        // Safeguard 2: if point-pruned UIA completed normally without discovering
                        // any smaller unresolved rect containing cursorPoint, mark probeTargetRect
                        // resolved so 1-2 px Win32-vs-UIA border discrepancies never re-probe.
                        if (uiaCompletedNormally && work.request.hasCursorPoint &&
                            !work.request.probeTargetRect.isEmpty()) {
                            bool hasSmallerUnresolvedAtCursor = false;
                            const long long targetArea = work.request.probeTargetRect.area();
                            for (const auto& candidate : scanResult.subRects) {
                                if (candidate.area() < targetArea &&
                                    candidate.contains(work.request.cursorPoint)) {
                                    const bool alreadyResolved =
                                        std::find(resolvedRects.begin(),
                                                  resolvedRects.end(),
                                                  candidate) != resolvedRects.end();
                                    if (!alreadyResolved) {
                                        hasSmallerUnresolvedAtCursor = true;
                                        break;
                                    }
                                }
                            }
                            if (!hasSmallerUnresolvedAtCursor) {
                                resolvedRects.push_back(work.request.probeTargetRect);
                            }
                        }

                        scanResult.resolvedRects = std::move(resolvedRects);
                    }
                } else if (!work.request.windowBounds.isEmpty()) {
                    scanResult.resolvedRects.push_back(work.request.windowBounds);
                }
            } else if (!work.request.windowBounds.isEmpty()) {
                scanResult.resolvedRects.push_back(work.request.windowBounds);
            }

            if (!shuttingDownFlag_.load(std::memory_order_acquire) &&
                activeGeneration_.load(std::memory_order_acquire) == gen &&
                work.callback) {
                work.callback(gen, work.request.windowHandle, std::move(scanResult));
            }
        }
    }

    if (comInitialized) {
        ::CoUninitialize();
    }
}

} // namespace aidiediepaste::platform
