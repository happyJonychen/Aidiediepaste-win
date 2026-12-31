#include "core/capture/GeometryTypes.h"
#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"
#include "platform/IScreenCapturer.h"
#include "platform/IScrollHelper.h"
#include "platform/windows/WinScrollHelper.h"
#include "ui/LocalizationManager.h"
#include "ui/ScrollCaptureController.h"
#include "ui/ScrollCaptureHud.h"

#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QPushButton>
#include <QThread>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

#include <windows.h>

namespace {

namespace fs = std::filesystem;
using namespace aidiediepaste::core;
using namespace aidiediepaste::platform;
using namespace aidiediepaste::ui;

struct TempDir {
    fs::path path;

    explicit TempDir(const std::wstring& suffix) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() /
               (L"aidiediepaste_scroll_test_" + suffix + L"_" + std::to_wstring(stamp));
        fs::create_directories(path);
    }

    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

template <typename Predicate>
bool waitUntil(Predicate&& pred, int timeoutMs = 2500) {
    QElapsedTimer timer;
    timer.start();
    while (!pred()) {
        if (timer.elapsed() >= timeoutMs) {
            return false;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(10);
    }
    return true;
}

QImage buildRichTextureCanvas(int width, int height) {
    QImage canvas(width, height, QImage::Format_RGB32);
    for (int y = 0; y < height; ++y) {
        auto* row = reinterpret_cast<std::uint8_t*>(canvas.scanLine(y));
        const std::uint32_t ySeed = static_cast<std::uint32_t>(y) * 2654435761U + 1337U;
        for (int x = 0; x < width; ++x) {
            std::uint32_t h = ySeed ^ (static_cast<std::uint32_t>(x) * 2246822519U);
            h ^= h >> 13U;
            h *= 3266489917U;
            h ^= h >> 16U;
            const bool bandLine = ((y % 14) >= 3 && (y % 14) <= 10) && ((x % 9) < 6);
            const std::uint8_t base = bandLine ? 42U : 216U;
            const std::size_t off = static_cast<std::size_t>(x) * 4U;
            row[off + 0U] = static_cast<std::uint8_t>((base + (h & 0x5FU)) & 0xFFU);
            row[off + 1U] = static_cast<std::uint8_t>((base + ((h >> 8U) & 0x5FU)) & 0xFFU);
            row[off + 2U] = static_cast<std::uint8_t>((base + ((h >> 16U) & 0x5FU)) & 0xFFU);
            row[off + 3U] = 0xFFU;
        }
    }
    return canvas;
}

struct WheelPostCall {
    PhysicalPoint pt{};
    int wheelDelta = 0;
    bool preferParent = false;
};

class MockScreenCapturer final : public IScreenCapturer {
public:
    explicit MockScreenCapturer(QImage tallCanvas)
        : canvas_(std::move(tallCanvas)) {}

    ScreenCaptureResult captureAllMonitors() override { return {}; }

    QImage capturePhysicalRect(PhysicalRect rect) override {
        ++captureCount;
        const int maxOffset = std::max(0, canvas_.height() - rect.height);
        const int clampedY = std::clamp(scrollOffsetY, 0, maxOffset);
        return canvas_.copy(0, clampedY, std::min(rect.width, canvas_.width()), rect.height);
    }

    PhysicalPoint currentCursorPhysicalPos() const override { return {0, 0}; }

    int scrollOffsetY = 0;
    int captureCount = 0;

private:
    QImage canvas_;
};

class MockScrollHelper final : public IScrollHelper {
public:
    std::function<ScrollPostStatus(const WheelPostCall&)> onPostWheel;
    std::vector<WheelPostCall> wheelCalls;
    std::atomic_bool escapePressed{false};

    ScrollPostStatus postMouseWheelAtPhysicalPoint(PhysicalPoint pt,
                                                   int wheelDelta,
                                                   bool preferParent) override {
        WheelPostCall call{pt, wheelDelta, preferParent};
        wheelCalls.push_back(call);
        if (onPostWheel) {
            return onPostWheel(call);
        }
        return ScrollPostStatus::Posted;
    }

    void applyClickThroughBorderStyles(std::uintptr_t /*nativeWinId*/) override {}
    void applyNonActivatingHudStyles(std::uintptr_t /*nativeWinId*/) override {}
    bool setWindowPhysicalRect(std::uintptr_t /*nativeWinId*/, PhysicalRect /*rect*/) override {
        return true;
    }
    std::optional<PhysicalRect> windowPhysicalRect(std::uintptr_t /*nativeWinId*/) const override {
        return std::nullopt;
    }
    bool setExcludedFromCapture(std::uintptr_t /*nativeWinId*/) override { return true; }
    bool disableWindowTransitions(std::uintptr_t /*nativeWinId*/) override { return true; }
    void flushDwmComposition() override {}

    bool consumeEscapeKeyPressed() override {
        return escapePressed.exchange(false, std::memory_order_relaxed);
    }
};

MonitorDescriptor makeTestMonitor() {
    return MonitorDescriptor{
        .id = R"(\\.\DISPLAY_TEST)",
        .physicalBounds = {0, 0, 1920, 1080},
        .logicalBounds = {0, 0, 1920, 1080},
        .devicePixelRatio = 1.0,
        .isPrimary = true,
    };
}

ScrollCaptureHud* findActiveScrollHud() {
    for (QWidget* w : QApplication::topLevelWidgets()) {
        if (auto* hud = qobject_cast<ScrollCaptureHud*>(w)) {
            if (hud->isVisible()) {
                return hud;
            }
        }
    }
    return nullptr;
}

QPushButton* findButtonByText(QWidget* root, const QString& text) {
    if (root == nullptr) {
        return nullptr;
    }
    for (QPushButton* btn : root->findChildren<QPushButton*>()) {
        if (btn != nullptr && btn->text() == text) {
            return btn;
        }
    }
    return nullptr;
}

bool testControllerAutoScrollAndUipiFallback(LocalizationManager& localization) {
    bool ok = true;
    const QImage tallCanvas = buildRichTextureCanvas(320, 1400);
    const PhysicalRect targetRect{100, 120, 320, 300};
    const PhysicalPoint expectedCenter{260, 270};
    const MonitorDescriptor mon = makeTestMonitor();

    // 1. Happy path: posts WM_MOUSEWHEEL at region center (preferParent=false) and stitches cleanly.
    {
        MockScreenCapturer capturer(tallCanvas);
        MockScrollHelper helper;
        helper.onPostWheel = [&capturer](const WheelPostCall&) {
            capturer.scrollOffsetY += 90;
            return ScrollPostStatus::Posted;
        };

        ScrollCaptureController ctrl(localization, capturer, helper);
        QImage completedImg;
        QObject::connect(&ctrl,
                         &ScrollCaptureController::scrollCaptureCompleted,
                         [&](const QImage& img, QScreen*) { completedImg = img; });

        ctrl.startScrollCapture(targetRect, mon);
        ok &= expect(waitUntil([&]() { return helper.wheelCalls.size() >= 2U; }),
                     "Auto-scroll must post WM_MOUSEWHEEL steps cleanly");
        ok &= expect(!helper.wheelCalls.empty() && helper.wheelCalls[0].pt == expectedCenter &&
                         helper.wheelCalls[0].wheelDelta == -120 &&
                         !helper.wheelCalls[0].preferParent,
                     "First wheel post must target region center with preferParent=false");

        ctrl.finishCapture();
        QCoreApplication::processEvents();
        ok &= expect(!ctrl.isActive(), "finishCapture() must transition controller to Idle");
        ok &= expect(!completedImg.isNull() && completedImg.height() > targetRect.height,
                     "Finished scrolling capture must emit stitched image taller than single frame");
    }

    // 2. AccessDeniedUipi on tick 0 -> immediate Manual Scroll Mode (no second post attempt).
    {
        MockScreenCapturer capturer(tallCanvas);
        MockScrollHelper helper;
        helper.onPostWheel = [](const WheelPostCall&) {
            return ScrollPostStatus::AccessDeniedUipi;
        };

        ScrollCaptureController ctrl(localization, capturer, helper);
        ctrl.startScrollCapture(targetRect, mon);
        ok &= expect(waitUntil([&]() { return helper.wheelCalls.size() >= 1U; }),
                     "Controller must attempt initial wheel post");

        // Wait > 350 ms (> kAutoScrollSettleMs) and confirm it switched to Manual (no retry post).
        QElapsedTimer settleWait;
        settleWait.start();
        while (settleWait.elapsed() < 360) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(10);
        }
        ok &= expect(helper.wheelCalls.size() == 1U,
                     "AccessDeniedUipi must switch immediately to Manual mode without retrying");
        ctrl.cancelCapture();
        QCoreApplication::processEvents();
    }

    // 3. NoTargetWindow on tick 0 -> immediate Manual Scroll Mode.
    {
        MockScreenCapturer capturer(tallCanvas);
        MockScrollHelper helper;
        helper.onPostWheel = [](const WheelPostCall&) {
            return ScrollPostStatus::NoTargetWindow;
        };

        ScrollCaptureController ctrl(localization, capturer, helper);
        ctrl.startScrollCapture(targetRect, mon);
        ok &= expect(waitUntil([&]() { return helper.wheelCalls.size() >= 1U; }),
                     "Controller must attempt initial wheel post for NoTargetWindow test");

        QElapsedTimer settleWait;
        settleWait.start();
        while (settleWait.elapsed() < 360) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(10);
        }
        ok &= expect(helper.wheelCalls.size() == 1U,
                     "NoTargetWindow must switch immediately to Manual mode without retrying");
        ctrl.cancelCapture();
        QCoreApplication::processEvents();
    }

    return ok;
}

bool testControllerPreferParentRetryPauseResumeAndEsc(LocalizationManager& localization) {
    bool ok = true;
    const QImage tallCanvas = buildRichTextureCanvas(320, 1400);
    const PhysicalRect targetRect{100, 120, 320, 300};
    const MonitorDescriptor mon = makeTestMonitor();

    // 4. Identical tick 1 -> retries tick 2 with preferParent=true -> tick 2 still Identical -> Manual.
    {
        MockScreenCapturer capturer(tallCanvas);
        MockScrollHelper helper;
        // scrollOffsetY stays 0 (target ignores WM_MOUSEWHEEL on both leaf and parent)
        helper.onPostWheel = [](const WheelPostCall&) { return ScrollPostStatus::Posted; };

        ScrollCaptureController ctrl(localization, capturer, helper);
        ctrl.startScrollCapture(targetRect, mon);
        ok &= expect(waitUntil([&]() { return helper.wheelCalls.size() >= 2U; }),
                     "Identical tick 1 must trigger tick 2 retry");

        QElapsedTimer settleWait;
        settleWait.start();
        while (settleWait.elapsed() < 420) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(10);
        }
        ok &= expect(helper.wheelCalls.size() == 2U,
                     "Tick 2 still Identical must switch to Manual mode (no 3rd auto post)");
        if (helper.wheelCalls.size() >= 2U) {
            ok &= expect(!helper.wheelCalls[0].preferParent && helper.wheelCalls[1].preferParent,
                         "Tick 1 must use preferParent=false and Tick 2 must retry preferParent=true");
        }
        ctrl.cancelCapture();
        QCoreApplication::processEvents();
    }

    // 5. Identical tick 1 -> tick 2 with preferParent=true SUCCEEDS -> tick 3 keeps preferParent=true.
    {
        MockScreenCapturer capturer(tallCanvas);
        MockScrollHelper helper;
        helper.onPostWheel = [&capturer](const WheelPostCall& call) {
            if (call.preferParent) {
                capturer.scrollOffsetY += 90;
            }
            return ScrollPostStatus::Posted;
        };

        ScrollCaptureController ctrl(localization, capturer, helper);
        ctrl.startScrollCapture(targetRect, mon);
        ok &= expect(waitUntil([&]() { return helper.wheelCalls.size() >= 3U; }),
                     "Parent-targeted scroll must advance to tick 3");
        if (helper.wheelCalls.size() >= 3U) {
            ok &= expect(!helper.wheelCalls[0].preferParent &&
                             helper.wheelCalls[1].preferParent &&
                             helper.wheelCalls[2].preferParent,
                         "Once preferParent=true succeeds, subsequent ticks must keep preferParent=true");
        }
        ctrl.cancelCapture();
        QCoreApplication::processEvents();
    }

    // 6. HUD Pause / Resume Auto works cleanly without moving cursor; Esc cancels instantaneously.
    {
        MockScreenCapturer capturer(tallCanvas);
        MockScrollHelper helper;
        helper.onPostWheel = [&capturer](const WheelPostCall&) {
            capturer.scrollOffsetY += 80;
            return ScrollPostStatus::Posted;
        };

        ScrollCaptureController ctrl(localization, capturer, helper);
        ctrl.startScrollCapture(targetRect, mon);
        ok &= expect(waitUntil([&]() { return helper.wheelCalls.size() >= 1U; }),
                     "Auto-scroll must start cleanly before HUD Pause test");

        ScrollCaptureHud* hud = findActiveScrollHud();
        ok &= expect(hud != nullptr, "ScrollCaptureHud must be visible while scrolling");
        QPushButton* pauseBtn =
            findButtonByText(hud, localization.tr(TextKey::ScrollHudButtonPause));
        ok &= expect(pauseBtn != nullptr && pauseBtn->isEnabled(),
                     "HUD Pause button must be enabled during AutoScrolling");
        if (pauseBtn != nullptr) {
            pauseBtn->click();
            QCoreApplication::processEvents();
        }
        const std::size_t callsAtPause = helper.wheelCalls.size();

        QElapsedTimer pauseHold;
        pauseHold.start();
        while (pauseHold.elapsed() < 360) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(10);
        }
        ok &= expect(helper.wheelCalls.size() == callsAtPause,
                     "No auto-scroll wheel events may be posted while Paused");

        QPushButton* resumeBtn =
            findButtonByText(hud, localization.tr(TextKey::ScrollHudButtonResume));
        ok &= expect(resumeBtn != nullptr && resumeBtn->isEnabled(),
                     "HUD Resume Auto button must be visible and enabled while Paused");
        if (resumeBtn != nullptr) {
            resumeBtn->click();
            QCoreApplication::processEvents();
        }
        ok &= expect(waitUntil([&]() { return helper.wheelCalls.size() > callsAtPause; }),
                     "Clicking Resume Auto must resume posting WM_MOUSEWHEEL cleanly");

        // Trigger Esc via 50 ms input monitor poll -> instantaneous cancellation.
        helper.escapePressed.store(true, std::memory_order_relaxed);
        ok &= expect(waitUntil([&]() { return !ctrl.isActive(); }, 500),
                     "Pressing Esc must cancel scrolling capture promptly");
    }

    return ok;
}

std::atomic_int gOwnTestWindowWheelCount{0};

LRESULT CALLBACK ownTestWindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_MOUSEWHEEL) {
        gOwnTestWindowWheelCount.fetch_add(1, std::memory_order_relaxed);
        return 0;
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

void pumpMessagesForHwnd(HWND hwnd) {
    MSG msg{};
    while (::PeekMessageW(&msg, hwnd, 0, 0, PM_REMOVE) != FALSE) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }
}

bool testWinScrollHelperRealSafetyAndOwnProcessSkip() {
    bool ok = true;
    WinScrollHelper helper;

    // Record cursor before tests to verify ZERO cursor movement across all calls.
    POINT cursorStart{};
    const bool hasCursorStart = (::GetCursorPos(&cursorStart) != FALSE);

    // 1. Zero wheel delta -> NoTargetWindow safely
    ok &= expect(
        helper.postMouseWheelAtPhysicalPoint({100, 100}, 0, false) ==
            ScrollPostStatus::NoTargetWindow,
        "postMouseWheelAtPhysicalPoint with wheelDelta=0 must return NoTargetWindow");

    // 2. Far off-desktop physical coordinate -> NoTargetWindow safely
    ok &= expect(
        helper.postMouseWheelAtPhysicalPoint({-30000, -30000}, -120, false) ==
            ScrollPostStatus::NoTargetWindow,
        "postMouseWheelAtPhysicalPoint at off-desktop coordinate must return NoTargetWindow");
    ok &= expect(
        helper.postMouseWheelAtPhysicalPoint({-30000, -30000}, -120, true) ==
            ScrollPostStatus::NoTargetWindow,
        "postMouseWheelAtPhysicalPoint (preferParent=true) off-desktop must return NoTargetWindow");

    // 3. Real visible own-process Win32 popup window: must be skipped cleanly (0 WM_MOUSEWHEEL
    //    messages delivered to our own HWND after pumping pending messages) + clean RAII teardown.
    HINSTANCE hInst = ::GetModuleHandleW(nullptr);
    const std::wstring className =
        L"AidiediepasteScrollSkipTestWnd_" + std::to_wstring(::GetCurrentProcessId());

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = ownTestWindowProc;
    wc.hInstance = hInst;
    wc.lpszClassName = className.c_str();

    const ATOM atom = ::RegisterClassExW(&wc);
    ok &= expect(atom != 0, "RegisterClassExW for own-process test window must succeed");
    if (atom != 0) {
        struct WindowScopeGuard {
            HWND hwnd = nullptr;
            HINSTANCE hInst = nullptr;
            std::wstring className;
            ~WindowScopeGuard() {
                if (hwnd != nullptr) {
                    ::DestroyWindow(hwnd);
                }
                ::UnregisterClassW(className.c_str(), hInst);
            }
        } guard{nullptr, hInst, className};

        gOwnTestWindowWheelCount.store(0, std::memory_order_relaxed);
        guard.hwnd = ::CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            className.c_str(),
            L"",
            WS_POPUP | WS_VISIBLE,
            10,
            10,
            5,
            5,
            nullptr,
            nullptr,
            hInst,
            nullptr);
        ok &= expect(guard.hwnd != nullptr, "CreateWindowExW for own-process test window must succeed");

        if (guard.hwnd != nullptr) {
            pumpMessagesForHwnd(guard.hwnd);
            const PhysicalPoint ptInsideOwn{12, 12};

            // Invoke both preferParent=false and preferParent=true while our own window sits topmost.
            (void)helper.postMouseWheelAtPhysicalPoint(ptInsideOwn, -120, false);
            (void)helper.postMouseWheelAtPhysicalPoint(ptInsideOwn, -120, true);

            // Pump pending Win32 messages (PostMessageW is asynchronous) before asserting count == 0.
            pumpMessagesForHwnd(guard.hwnd);
            QThread::msleep(20);
            pumpMessagesForHwnd(guard.hwnd);

            ok &= expect(gOwnTestWindowWheelCount.load(std::memory_order_relaxed) == 0,
                         "WinScrollHelper must NEVER post WM_MOUSEWHEEL to an own-process HWND");
        }
    }

    if (hasCursorStart) {
        POINT cursorEnd{};
        if (::GetCursorPos(&cursorEnd) != FALSE) {
            ok &= expect(cursorEnd.x == cursorStart.x && cursorEnd.y == cursorStart.y,
                         "WinScrollHelper::postMouseWheelAtPhysicalPoint must NEVER move cursor");
        }
    }

    return ok;
}

} // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);

    TempDir temp(L"scroll_ctrl");
    auto loc = resolveConfigLocation(temp.path, temp.path);
    AppSettings settings(std::move(loc));
    LocalizationManager localization(settings);
    localization.applyLanguagePreference(LanguagePreference::English);

    bool ok = true;
    ok &= testControllerAutoScrollAndUipiFallback(localization);
    ok &= testControllerPreferParentRetryPauseResumeAndEsc(localization);
    ok &= testWinScrollHelperRealSafetyAndOwnProcessSkip();

    if (!ok) {
        return EXIT_FAILURE;
    }

    std::cout << "All zero-cursor-hijack Scrolling Capture & WinScrollHelper safety tests passed.\n";
    return EXIT_SUCCESS;
}
