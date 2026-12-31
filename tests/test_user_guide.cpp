#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"
#include "core/i18n/TranslationCatalog.h"
#include "platform/IHotkeyManager.h"
#include "platform/IScrollHelper.h"
#include "ui/HotkeyCoordinator.h"
#include "ui/LocalizationManager.h"
#include "ui/UserGuideDialog.h"

#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QPointer>
#include <QPushButton>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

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
               (L"aidiediepaste_guide_test_" + suffix + L"_" + std::to_wstring(stamp));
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

class MockHotkeyManager final : public IHotkeyManager {
public:
    HotkeyRegistrationResult registerHotkey(int /*id*/,
                                            std::string_view /*shortcutText*/,
                                            Callback /*callback*/) override {
        return {.ok = true, .conflict = false, .errorMessage = {}};
    }
    void unregisterHotkey(int /*id*/) override {}
    void unregisterAll() override {}
};

class RecordingScrollHelper final : public IScrollHelper {
public:
    QPointer<QWidget> observedDialog;
    std::vector<std::string> events;
    std::uintptr_t lastTransitionWinId = 0;
    std::uintptr_t lastExcludedWinId = 0;

    ScrollPostStatus postMouseWheelAtPhysicalPoint(PhysicalPoint /*pt*/,
                                                   int /*wheelDelta*/,
                                                   bool /*preferParent*/) override {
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

    bool setExcludedFromCapture(std::uintptr_t nativeWinId) override {
        lastExcludedWinId = nativeWinId;
        const bool vis = observedDialog && observedDialog->isVisible();
        events.push_back(vis ? "exclude_capture:visible" : "exclude_capture:hidden");
        return true;
    }

    bool disableWindowTransitions(std::uintptr_t nativeWinId) override {
        lastTransitionWinId = nativeWinId;
        const bool vis = observedDialog && observedDialog->isVisible();
        events.push_back(vis ? "disable_transitions:visible" : "disable_transitions:hidden");
        return true;
    }

    void flushDwmComposition() override {
        const bool vis = observedDialog && observedDialog->isVisible();
        events.push_back(vis ? "flush_dwm:visible" : "flush_dwm:hidden");
    }

    bool consumeEscapeKeyPressed() override { return false; }
};

QPushButton* findVisibleButtonByText(QWidget* root, const QString& expectedText) {
    const auto buttons = root->findChildren<QPushButton*>();
    for (QPushButton* btn : buttons) {
        if (btn != nullptr && btn->isVisibleTo(root) && btn->text() == expectedText) {
            return btn;
        }
    }
    return nullptr;
}

bool testTryCaptureNowDisablesTransitionsExcludesHidesAndFlushesBeforeSignal() {
    bool ok = true;

    TempDir temp(L"try_capture");
    auto loc = resolveConfigLocation(temp.path, temp.path);
    AppSettings settings(std::move(loc));
    LocalizationManager localization(settings);
    MockHotkeyManager hotkeyManager;
    HotkeyCoordinator coordinator(settings, localization, hotkeyManager, {}, {}, {}, {});
    RecordingScrollHelper scrollHelper;

    auto* dialog = new UserGuideDialog(settings, localization, coordinator, &scrollHelper);
    QPointer<UserGuideDialog> guard(dialog);
    scrollHelper.observedDialog = dialog;

    QObject::connect(dialog, &UserGuideDialog::tryCaptureNowRequested, [&]() {
        const bool vis = guard && guard->isVisible();
        scrollHelper.events.push_back(vis ? "signal:visible" : "signal:hidden");
    });

    dialog->show();
    QCoreApplication::processEvents();

    // Verify rendered title is genuinely the User Guide title (catches stale-obj TextKey drift).
    localization.applyLanguagePreference(LanguagePreference::English);
    QCoreApplication::processEvents();
    ok &= expect(dialog->windowTitle().contains(QStringLiteral("User Guide")),
                 "UserGuideDialog English window title must contain 'User Guide'");

    // Advance from Page 1 to Page 5 where "Try Capture Now" is displayed.
    const QString nextText = localization.tr(TextKey::GuideButtonNext);
    for (int step = 0; step < UserGuideDialog::kPageCount - 1; ++step) {
        QPushButton* nextBtn = findVisibleButtonByText(dialog, nextText);
        if (!expect(nextBtn != nullptr, "Next button must be visible on guide pages 1-4")) {
            return false;
        }
        nextBtn->click();
        QCoreApplication::processEvents();
    }

    const QString tryCaptureText = localization.tr(TextKey::GuideButtonTryCapture);
    QPushButton* tryBtn = findVisibleButtonByText(dialog, tryCaptureText);
    if (!expect(tryBtn != nullptr, "Try Capture Now button must be visible on final guide page")) {
        return false;
    }

    tryBtn->click();
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    ok &= expect(scrollHelper.lastTransitionWinId != 0,
                 "disableWindowTransitions must receive a valid native winId");
    ok &= expect(scrollHelper.lastExcludedWinId == scrollHelper.lastTransitionWinId,
                 "setExcludedFromCapture must receive the same dialog winId");

    const std::vector<std::string> expectedOrder = {
        "disable_transitions:visible",
        "exclude_capture:visible",
        "flush_dwm:hidden",
        "signal:hidden",
    };
    ok &= expect(scrollHelper.events == expectedOrder,
                 "Try Capture Now must disable transitions & exclude while visible, "
                 "then hide, flush DWM, and only then emit tryCaptureNowRequested");
    if (scrollHelper.events != expectedOrder) {
        std::cerr << "Observed order:";
        for (const auto& ev : scrollHelper.events) {
            std::cerr << ' ' << ev;
        }
        std::cerr << '\n';
    }

    ok &= expect(settings.onboardingCompleted(),
                 "Try Capture Now must mark onboarding_completed=true");
    ok &= expect(guard.isNull(),
                 "UserGuideDialog must be destroyed via Qt::WA_DeleteOnClose (0 KB idle memory)");

    return ok;
}

} // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);

    if (!testTryCaptureNowDisablesTransitionsExcludesHidesAndFlushesBeforeSignal()) {
        return EXIT_FAILURE;
    }

    std::cout << "All UserGuideDialog DWM transition/exclusion and cleanup tests passed.\n";
    return EXIT_SUCCESS;
}
