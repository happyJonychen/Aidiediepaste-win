#pragma once

#include "core/hotkeys/HotkeyBinding.h"
#include "platform/IHotkeyManager.h"

#include <QObject>
#include <QString>

#include <functional>
#include <string>

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::ui {

class LocalizationManager;

struct HotkeyApplyResult {
    bool ok = false;
    std::string errorMessage;
};

// Coordinates startup registration, suspend/resume during SettingsDialog editing,
// and transactional live rebinding (swap-safe with full rollback) for all 4 V1 global hotkeys.
class HotkeyCoordinator final : public QObject {
    Q_OBJECT

public:
    using TriggerCallback = platform::IHotkeyManager::Callback;

    HotkeyCoordinator(core::AppSettings& settings,
                      LocalizationManager& localization,
                      platform::IHotkeyManager& hotkeyManager,
                      TriggerCallback onCapture,
                      TriggerCallback onDelayedCapture,
                      TriggerCallback onPinClipboard,
                      TriggerCallback onTogglePins,
                      QObject* parent = nullptr);
    ~HotkeyCoordinator() override = default;

    // Registers all configured hotkeys on startup; returns optional warning summary if any conflicted.
    [[nodiscard]] QString registerStartupHotkeys();

    // Temporarily suspends Win32 global hotkeys while a HotkeyInputWidget is actively recording.
    void suspendHotkeys();
    void resumeHotkeys();
    [[nodiscard]] bool isSuspended() const noexcept { return suspended_; }

    // Validates and transactionally applies new hotkey bindings without restarting.
    // Rolls back cleanly on any Win32 conflict and persists to settings.ini only on full success.
    [[nodiscard]] HotkeyApplyResult applyHotkeys(const core::HotkeyBindingSet& newBindings);

    [[nodiscard]] const core::HotkeyBindingSet& activeBindings() const noexcept {
        return activeBindings_;
    }

signals:
    void activeHotkeysChanged(const core::HotkeyBindingSet& activeBindings);

private:
    [[nodiscard]] platform::HotkeyRegistrationResult registerAction(
        core::HotkeyAction action,
        std::string_view shortcut);
    void registerBindingSetBestEffort(const core::HotkeyBindingSet& bindings);

    core::AppSettings& settings_;
    LocalizationManager& localization_;
    platform::IHotkeyManager& hotkeyManager_;
    TriggerCallback onCapture_;
    TriggerCallback onDelayedCapture_;
    TriggerCallback onPinClipboard_;
    TriggerCallback onTogglePins_;

    core::HotkeyBindingSet activeBindings_;
    bool suspended_ = false;
};

} // namespace aidiediepaste::ui
