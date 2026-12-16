#pragma once

#include "platform/IHotkeyManager.h"

#include <QAbstractNativeEventFilter>

#include <cstdint>
#include <unordered_map>

namespace aidiediepaste::platform {

class WinHotkeyManager final : public IHotkeyManager, private QAbstractNativeEventFilter {
public:
    WinHotkeyManager();
    ~WinHotkeyManager() override;

    WinHotkeyManager(const WinHotkeyManager&) = delete;
    WinHotkeyManager& operator=(const WinHotkeyManager&) = delete;

    [[nodiscard]] HotkeyRegistrationResult registerHotkey(
        int id,
        std::string_view shortcutText,
        Callback callback) override;

    void unregisterHotkey(int id) override;
    void unregisterAll() override;

private:
    struct RegisteredBinding {
        std::uint32_t modifiers = 0;
        std::uint32_t virtualKey = 0;
        Callback callback;
    };

    bool nativeEventFilter(const QByteArray& eventType,
                           void* message,
                           qintptr* result) override;

    bool filterInstalled_ = false;
    std::unordered_map<int, RegisteredBinding> bindings_;
};

} // namespace aidiediepaste::platform
