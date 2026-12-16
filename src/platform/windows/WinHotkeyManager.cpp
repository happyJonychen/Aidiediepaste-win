#include "platform/windows/WinHotkeyManager.h"

#include "core/hotkeys/HotkeyBinding.h"

#include <QCoreApplication>

#include <string>

#include <windows.h>

namespace aidiediepaste::platform {
namespace {

bool resolveWin32Key(const core::ParsedHotkey& parsed,
                     std::uint32_t& outModifiers,
                     std::uint32_t& outVirtualKey,
                     std::string& outError) {
    outModifiers = 0;
    outVirtualKey = 0;

    if (!parsed.valid) {
        outError = parsed.errorMessage;
        return false;
    }
    if (parsed.empty) {
        outError = "Shortcut string is empty.";
        return false;
    }

    if (parsed.ctrl) {
        outModifiers |= MOD_CONTROL;
    }
    if (parsed.alt) {
        outModifiers |= MOD_ALT;
    }
    if (parsed.shift) {
        outModifiers |= MOD_SHIFT;
    }
    if (parsed.win) {
        outModifiers |= MOD_WIN;
    }

    const std::string& key = parsed.primaryKey;
    if (key.size() == 1 && ((key[0] >= 'A' && key[0] <= 'Z') || (key[0] >= '0' && key[0] <= '9'))) {
        outVirtualKey = static_cast<std::uint32_t>(key[0]);
        return true;
    }
    if (key.size() >= 2 && key[0] == 'F') {
        const int fNum = std::stoi(key.substr(1));
        if (fNum >= 1 && fNum <= 24) {
            outVirtualKey = static_cast<std::uint32_t>(VK_F1 + (fNum - 1));
            return true;
        }
    }
    if (key == "PrintScreen") {
        outVirtualKey = VK_SNAPSHOT;
        return true;
    }
    if (key == "Space") {
        outVirtualKey = VK_SPACE;
        return true;
    }
    if (key == "Insert") {
        outVirtualKey = VK_INSERT;
        return true;
    }
    if (key == "Delete") {
        outVirtualKey = VK_DELETE;
        return true;
    }
    if (key == "Home") {
        outVirtualKey = VK_HOME;
        return true;
    }
    if (key == "End") {
        outVirtualKey = VK_END;
        return true;
    }
    if (key == "PageUp") {
        outVirtualKey = VK_PRIOR;
        return true;
    }
    if (key == "PageDown") {
        outVirtualKey = VK_NEXT;
        return true;
    }
    if (key == "Pause") {
        outVirtualKey = VK_PAUSE;
        return true;
    }

    outError = "Unsupported Win32 virtual key: " + key;
    return false;
}

std::string formatWin32Error(DWORD errorCode) {
    LPWSTR buffer = nullptr;
    const DWORD flags =
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD length = ::FormatMessageW(flags,
                                          nullptr,
                                          errorCode,
                                          MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                                          reinterpret_cast<LPWSTR>(&buffer),
                                          0,
                                          nullptr);
    std::string message;
    if (length > 0 && buffer != nullptr) {
        const QString text = QString::fromWCharArray(buffer, static_cast<int>(length)).trimmed();
        message = text.toStdString();
        ::LocalFree(buffer);
    } else {
        message = "Win32 error code " + std::to_string(errorCode);
    }
    return message;
}

} // namespace

WinHotkeyManager::WinHotkeyManager() {
    if (auto* app = QCoreApplication::instance()) {
        app->installNativeEventFilter(this);
        filterInstalled_ = true;
    }
}

WinHotkeyManager::~WinHotkeyManager() {
    unregisterAll();
    if (filterInstalled_) {
        if (auto* app = QCoreApplication::instance()) {
            app->removeNativeEventFilter(this);
        }
        filterInstalled_ = false;
    }
}

HotkeyRegistrationResult WinHotkeyManager::registerHotkey(int id,
                                                          std::string_view shortcutText,
                                                          Callback callback) {
    const core::ParsedHotkey parsed = core::parseAndNormalizeHotkey(shortcutText);
    std::uint32_t modifiers = 0;
    std::uint32_t vk = 0;
    std::string parseError;
    if (!resolveWin32Key(parsed, modifiers, vk, parseError)) {
        return {.ok = false, .conflict = false, .errorMessage = std::move(parseError)};
    }

    const auto existingIt = bindings_.find(id);
    const bool hadExisting = (existingIt != bindings_.end());
    RegisteredBinding previousBinding;
    if (hadExisting) {
        previousBinding = std::move(existingIt->second);
        ::UnregisterHotKey(nullptr, id);
        bindings_.erase(existingIt);
    }

    const UINT winModifiers = static_cast<UINT>(modifiers) | MOD_NOREPEAT;
    if (::RegisterHotKey(nullptr, id, winModifiers, static_cast<UINT>(vk)) == FALSE) {
        const DWORD error = ::GetLastError();

        if (hadExisting) {
            if (::RegisterHotKey(nullptr,
                                 id,
                                 static_cast<UINT>(previousBinding.modifiers) | MOD_NOREPEAT,
                                 static_cast<UINT>(previousBinding.virtualKey)) != FALSE) {
                bindings_.emplace(id, std::move(previousBinding));
            }
        }

        const bool isConflict = (error == ERROR_HOTKEY_ALREADY_REGISTERED);
        return {
            .ok = false,
            .conflict = isConflict,
            .errorMessage = isConflict
                ? ("Global hotkey '" + parsed.canonicalText +
                   "' is already registered by another application.")
                : formatWin32Error(error),
        };
    }

    bindings_.emplace(id,
                      RegisteredBinding{
                          .modifiers = modifiers,
                          .virtualKey = vk,
                          .callback = std::move(callback),
                      });
    return {.ok = true, .conflict = false, .errorMessage = {}};
}

void WinHotkeyManager::unregisterHotkey(int id) {
    const auto it = bindings_.find(id);
    if (it != bindings_.end()) {
        ::UnregisterHotKey(nullptr, id);
        bindings_.erase(it);
    }
}

void WinHotkeyManager::unregisterAll() {
    for (const auto& [id, binding] : bindings_) {
        (void)binding;
        ::UnregisterHotKey(nullptr, id);
    }
    bindings_.clear();
}

bool WinHotkeyManager::nativeEventFilter(const QByteArray& eventType,
                                         void* message,
                                         qintptr* result) {
    if (message == nullptr) {
        return false;
    }
    if (eventType != "windows_generic_MSG" && eventType != "windows_dispatcher_MSG") {
        return false;
    }

    const auto* msg = static_cast<const MSG*>(message);
    if (msg->message != WM_HOTKEY) {
        return false;
    }

    const auto triggerTime = std::chrono::steady_clock::now();
    const int hotkeyId = static_cast<int>(msg->wParam);
    const auto it = bindings_.find(hotkeyId);
    if (it != bindings_.end() && it->second.callback) {
        auto callbackCopy = it->second.callback;
        callbackCopy(triggerTime);
        if (result != nullptr) {
            *result = 0;
        }
        return true;
    }

    return false;
}

} // namespace aidiediepaste::platform
