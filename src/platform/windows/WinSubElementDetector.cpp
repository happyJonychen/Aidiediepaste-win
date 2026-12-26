#include "platform/windows/WinSubElementDetector.h"

#include "core/capture/SubElementFilter.h"

#include <chrono>
#include <deque>
#include <memory>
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

constexpr auto kInitialScanTime = std::chrono::milliseconds{300};
constexpr auto kFollowUpScanTime = std::chrono::milliseconds{100};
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

HRESULT readCachedFrameworkAscii(IUIAutomationElement* element, std::string& out) {
    BSTR raw = nullptr;
    const HRESULT hr = element->get_CachedFrameworkId(&raw);
    const std::unique_ptr<OLECHAR, decltype(&::SysFreeString)> framework(raw, &::SysFreeString);
    if (SUCCEEDED(hr) && framework) {
        const UINT len = ::SysStringLen(framework.get());
        out.reserve(len);
        for (UINT idx = 0; idx < len; ++idx) {
            const wchar_t ch = framework.get()[idx];
            out.push_back((ch < 128U) ? static_cast<char>(ch) : '?');
        }
    }
    return hr;
}

bool createAutomationCache(ComPtr<IUIAutomation>& automation,
                           ComPtr<IUIAutomationCacheRequest>& cache) {
    ComPtr<IUIAutomationCondition> controlView;
    return SUCCEEDED(::CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                                        IID_PPV_ARGS(automation.put()))) &&
           automation &&
           SUCCEEDED(automation->get_ControlViewCondition(controlView.put())) && controlView &&
           SUCCEEDED(automation->CreateCacheRequest(cache.put())) && cache &&
           SUCCEEDED(cache->put_TreeFilter(controlView.get())) &&
           SUCCEEDED(cache->put_TreeScope(
               static_cast<TreeScope>(TreeScope_Element | TreeScope_Children))) &&
           SUCCEEDED(cache->put_AutomationElementMode(AutomationElementMode_Full)) &&
           SUCCEEDED(cache->AddProperty(UIA_BoundingRectanglePropertyId)) &&
           SUCCEEDED(cache->AddProperty(UIA_IsOffscreenPropertyId)) &&
           SUCCEEDED(cache->AddProperty(UIA_ControlTypePropertyId)) &&
           SUCCEEDED(cache->AddProperty(UIA_FrameworkIdPropertyId));
}

SubElementScanResult unavailableResult() {
    return {.status = core::SubElementScanStatus::Unavailable};
}

SubElementScanResult collectPointPrunedUiaSubElements(
    IUIAutomation& automation,
    IUIAutomationCacheRequest* cacheRequest,
    HWND hwnd,
    const SubElementRequest& request,
    const std::atomic<std::uint64_t>& activeGeneration,
    const std::atomic<bool>& shuttingDown,
    std::vector<core::RawSubElementRect> childWindows) {
    const auto cursor = request.hasCursorPoint ? std::optional{request.cursorPoint} : std::nullopt;
    core::SubElementScan scan(request.windowBounds, cursor, std::move(childWindows));

    // Client setup and the initial child-HWND snapshot are outside this deadline.
    // Provider calls are synchronous on this worker. Check again when they return.
    const auto deadline = std::chrono::steady_clock::now() +
                          (request.initialProbe ? kInitialScanTime : kFollowUpScanTime);
    const auto stopped = [&]() noexcept {
        return shuttingDown.load(std::memory_order_acquire) ||
               activeGeneration.load(std::memory_order_acquire) != request.sessionGeneration ||
               std::chrono::steady_clock::now() >= deadline;
    };
    const auto finish = [&]() {
        if (stopped()) {
            scan.markIncomplete();
        }
        return std::move(scan).finish(request.probeTargetRect);
    };

    // Always target the pre-snapped HWND, even when overlays occlude it.
    ComPtr<IUIAutomationElement> root;
    const HRESULT rootHr = automation.ElementFromHandleBuildCache(hwnd, cacheRequest, root.put());
    if (rootHr == E_ACCESSDENIED) {
        return unavailableResult();
    }
    if (FAILED(rootHr) || !root) {
        scan.markIncomplete();
        return finish();
    }

    std::deque<TraversalNode> primaryQueue;
    std::deque<TraversalNode> emptyWrapperQueue;
    primaryQueue.push_back(TraversalNode{
        .element = std::move(root),
        .depth = 0,
        .childrenCached = true,
        .clippedRect = request.windowBounds,
    });

    while (!primaryQueue.empty() || !emptyWrapperQueue.empty()) {
        if (stopped() || !scan.beginExpansion()) {
            break;
        }
        auto& queue = primaryQueue.empty() ? emptyWrapperQueue : primaryQueue;
        TraversalNode node = std::move(queue.front());
        queue.pop_front();

        ComPtr<IUIAutomationElement> updatedNode;
        IUIAutomationElement* source = node.element.get();
        if (!node.childrenCached) {
            const HRESULT hr = source->BuildUpdatedCache(cacheRequest, updatedNode.put());
            if (hr == E_ACCESSDENIED) {
                return unavailableResult();
            }
            if (stopped()) {
                break;
            }
            if (FAILED(hr) || !updatedNode) {
                scan.markIncomplete();
                continue;
            }
            source = updatedNode.get();
        }

        ComPtr<IUIAutomationElementArray> children;
        const HRESULT childrenHr = source->GetCachedChildren(children.put());
        if (childrenHr == E_ACCESSDENIED) {
            return unavailableResult();
        }
        if (stopped()) {
            break;
        }
        if (FAILED(childrenHr)) {
            scan.markIncomplete();
            continue;
        }

        // A successful null collection means the cached node has no children.
        int childCount = 0;
        if (children) {
            const HRESULT hr = children->get_Length(&childCount);
            if (hr == E_ACCESSDENIED) {
                return unavailableResult();
            }
            if (FAILED(hr) || childCount < 0) {
                scan.markIncomplete();
                continue;
            }
        }

        for (int i = 0; i < childCount; ++i) {
            if (stopped()) {
                return finish();
            }
            ComPtr<IUIAutomationElement> child;
            const HRESULT hr = children->GetElement(i, child.put());
            if (hr == E_ACCESSDENIED) {
                return unavailableResult();
            }
            if (FAILED(hr) || !child) {
                scan.markIncomplete();
                continue;
            }

            // Cached properties only. A failed framework read must not turn a
            // rich ListItem into an atomic empty-framework Explorer row.
            BOOL isOffscreen = FALSE;
            RECT br{};
            CONTROLTYPEID controlTypeId = 0;
            const HRESULT offscreenHr = child->get_CachedIsOffscreen(&isOffscreen);
            const HRESULT boundsHr = child->get_CachedBoundingRectangle(&br);
            const HRESULT typeHr = child->get_CachedControlType(&controlTypeId);
            std::string frameworkId;
            const HRESULT frameworkHr = controlTypeId == UIA_ListItemControlTypeId
                ? readCachedFrameworkAscii(child.get(), frameworkId)
                : S_OK;
            if (offscreenHr == E_ACCESSDENIED || boundsHr == E_ACCESSDENIED ||
                typeHr == E_ACCESSDENIED || frameworkHr == E_ACCESSDENIED) {
                return unavailableResult();
            }
            if (FAILED(offscreenHr) || FAILED(boundsHr) || FAILED(typeHr) || FAILED(frameworkHr)) {
                scan.markIncomplete();
            }
            if (FAILED(offscreenHr)) {
                continue;
            }
            const core::SubElementNodeInput input{
                .rawBounds = {static_cast<double>(br.left), static_cast<double>(br.top),
                              static_cast<double>(br.right), static_cast<double>(br.bottom)},
                .hasValidBounds = SUCCEEDED(boundsHr),
                .isOffscreen = (isOffscreen != FALSE),
                .uiaControlTypeId = SUCCEEDED(typeHr) && SUCCEEDED(frameworkHr)
                    ? static_cast<int>(controlTypeId) : 0,
                .frameworkId = frameworkId,
            };
            const auto decision = scan.inspectChild(input, node.depth + 1);
            if (decision.descendChildren) {
                auto& next = decision.isEmptyWrapper ? emptyWrapperQueue : primaryQueue;
                next.push_back(TraversalNode{
                    .element = std::move(child),
                    .depth = node.depth + 1,
                    .childrenCached = false,
                    .clippedRect = decision.clippedRect,
                });
            }
        }
        scan.finishExpansion(node.clippedRect);
    }
    return finish();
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

    bool comInitialized = false;

    // Inner scope guarantees every COM interface is released strictly BEFORE ::CoUninitialize().
    {
        ComPtr<IUIAutomation> automation;
        ComPtr<IUIAutomationCacheRequest> cacheRequest;
        std::optional<std::uint64_t> failedSetupGeneration;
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

            SubElementScanResult scanResult = unavailableResult();
            const HWND hwnd = reinterpret_cast<HWND>(work.request.windowHandle);
            DWORD targetPid = 0;
            if (::IsWindow(hwnd) && ::GetWindowThreadProcessId(hwnd, &targetPid) != 0 &&
                targetPid != 0 && targetPid != ownPid && failedSetupGeneration != gen) {
                // A failed client setup cannot recover by repeatedly walking a null cache.
                // Try again only when a later generation requests a real window.
                if (!cacheRequest) {
                    if (!comInitialized) {
                        comInitialized = SUCCEEDED(::CoInitializeEx(nullptr, COINIT_MULTITHREADED));
                    }
                    if (!comInitialized || !createAutomationCache(automation, cacheRequest)) {
                        cacheRequest.reset();
                        automation.reset();
                        failedSetupGeneration = gen;
                    }
                }

                if (cacheRequest && activeGeneration_.load(std::memory_order_acquire) == gen) {
                    std::vector<core::RawSubElementRect> rawRects;
                    rawRects.reserve(128);
                    if (work.request.includeChildHwnds) {
                        ChildHwndEnumContext childCtx{
                            .rawRects = &rawRects,
                            .activeGeneration = &activeGeneration_,
                            .shuttingDown = &shuttingDownFlag_,
                            .sessionGeneration = gen,
                        };
                        ::EnumChildWindows(
                            hwnd, enumChildHwndProc, reinterpret_cast<LPARAM>(&childCtx));
                    }

                    if (!shuttingDownFlag_.load(std::memory_order_acquire) &&
                        activeGeneration_.load(std::memory_order_acquire) == gen) {
                        scanResult = collectPointPrunedUiaSubElements(
                            *automation.get(), cacheRequest.get(), hwnd, work.request,
                            activeGeneration_, shuttingDownFlag_, std::move(rawRects));
                    }
                }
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
