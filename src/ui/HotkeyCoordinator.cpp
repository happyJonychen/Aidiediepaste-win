#include "ui/HotkeyCoordinator.h"

#include "core/config/AppSettings.h"

#include <QStringList>

#include <array>

namespace aidiediepaste::ui {

HotkeyCoordinator::HotkeyCoordinator(core::AppSettings& settings,
                                     platform::IHotkeyManager& hotkeyManager,
                                     TriggerCallback onCapture,
                                     TriggerCallback onPinClipboard,
                                     TriggerCallback onTogglePins,
                                     QObject* parent)
    : QObject(parent),
      settings_(settings),
      hotkeyManager_(hotkeyManager),
      onCapture_(std::move(onCapture)),
      onPinClipboard_(std::move(onPinClipboard)),
      onTogglePins_(std::move(onTogglePins)) {}

platform::HotkeyRegistrationResult HotkeyCoordinator::registerAction(
    core::HotkeyAction action,
    std::string_view shortcut) {
    if (shortcut.empty()) {
        hotkeyManager_.unregisterHotkey(static_cast<int>(action));
        return {.ok = true, .conflict = false, .errorMessage = {}};
    }

    TriggerCallback cb;
    switch (action) {
    case core::HotkeyAction::CaptureScreen:
        cb = onCapture_;
        break;
    case core::HotkeyAction::PinClipboard:
        cb = onPinClipboard_;
        break;
    case core::HotkeyAction::ToggleAllPins:
        cb = onTogglePins_;
        break;
    }

    return hotkeyManager_.registerHotkey(static_cast<int>(action), shortcut, std::move(cb));
}

void HotkeyCoordinator::registerBindingSetBestEffort(const core::HotkeyBindingSet& bindings) {
    hotkeyManager_.unregisterAll();
    if (!bindings.capture.empty()) {
        (void)registerAction(core::HotkeyAction::CaptureScreen, bindings.capture);
    }
    if (!bindings.pinClipboard.empty()) {
        (void)registerAction(core::HotkeyAction::PinClipboard, bindings.pinClipboard);
    }
    if (!bindings.togglePins.empty()) {
        (void)registerAction(core::HotkeyAction::ToggleAllPins, bindings.togglePins);
    }
}

QString HotkeyCoordinator::registerStartupHotkeys() {
    const core::HotkeyBindingSet configured = settings_.hotkeyBindings();
    activeBindings_ = {};
    QStringList warnings;

    // 1. Capture Screen (preserve non-destructive runtime fallback F1 -> Ctrl+Shift+A on default conflict)
    if (!configured.capture.empty()) {
        const auto reg = registerAction(core::HotkeyAction::CaptureScreen, configured.capture);
        if (reg.ok) {
            activeBindings_.capture =
                core::parseAndNormalizeHotkey(configured.capture).canonicalText;
        } else if (reg.conflict && !settings_.hasExplicitCaptureHotkey()) {
            const std::string fallbackKey = core::AppSettings::kFallbackCaptureHotkey;
            const auto fallbackReg =
                registerAction(core::HotkeyAction::CaptureScreen, fallbackKey);
            if (fallbackReg.ok) {
                activeBindings_.capture = fallbackKey;
                warnings << QStringLiteral(
                                "Default Capture hotkey %1 is in use; using %2 for this session "
                                "(settings.ini was not modified).")
                                .arg(QString::fromStdString(configured.capture),
                                     QString::fromStdString(fallbackKey));
            } else {
                warnings << QStringLiteral("Capture Screen: could not register %1 or %2 (%3).")
                                .arg(QString::fromStdString(configured.capture),
                                     QString::fromStdString(fallbackKey),
                                     QString::fromStdString(fallbackReg.errorMessage));
            }
        } else {
            warnings << QStringLiteral("Capture Screen (%1): %2")
                            .arg(QString::fromStdString(configured.capture),
                                 QString::fromStdString(reg.errorMessage));
        }
    }

    // 2. Pin from Clipboard
    if (!configured.pinClipboard.empty()) {
        const auto reg =
            registerAction(core::HotkeyAction::PinClipboard, configured.pinClipboard);
        if (reg.ok) {
            activeBindings_.pinClipboard =
                core::parseAndNormalizeHotkey(configured.pinClipboard).canonicalText;
        } else {
            warnings << QStringLiteral("Pin from Clipboard (%1): %2")
                            .arg(QString::fromStdString(configured.pinClipboard),
                                 QString::fromStdString(reg.errorMessage));
        }
    }

    // 3. Show / Hide All Pins
    if (!configured.togglePins.empty()) {
        const auto reg =
            registerAction(core::HotkeyAction::ToggleAllPins, configured.togglePins);
        if (reg.ok) {
            activeBindings_.togglePins =
                core::parseAndNormalizeHotkey(configured.togglePins).canonicalText;
        } else {
            warnings << QStringLiteral("Show / Hide All Pins (%1): %2")
                            .arg(QString::fromStdString(configured.togglePins),
                                 QString::fromStdString(reg.errorMessage));
        }
    }

    emit activeHotkeysChanged(activeBindings_);
    return warnings.join(QLatin1Char('\n'));
}

void HotkeyCoordinator::suspendHotkeys() {
    if (suspended_) {
        return;
    }
    suspended_ = true;
    hotkeyManager_.unregisterAll();
}

void HotkeyCoordinator::resumeHotkeys() {
    if (!suspended_) {
        return;
    }
    suspended_ = false;
    registerBindingSetBestEffort(activeBindings_);
}

HotkeyApplyResult HotkeyCoordinator::applyHotkeys(const core::HotkeyBindingSet& newBindings) {
    const auto validation = core::validateHotkeySet(newBindings);
    if (!validation.ok) {
        return {.ok = false, .errorMessage = validation.errorMessage};
    }

    const core::HotkeyBindingSet previousBindings = activeBindings_;
    const core::HotkeyBindingSet& normalized = validation.normalized;

    // Transactional rebind: unregister all first so swaps (e.g. F1 <-> F3) never self-conflict.
    hotkeyManager_.unregisterAll();

    const std::array<std::pair<core::HotkeyAction, std::string>, 3> targets = {{
        {core::HotkeyAction::CaptureScreen, normalized.capture},
        {core::HotkeyAction::PinClipboard, normalized.pinClipboard},
        {core::HotkeyAction::ToggleAllPins, normalized.togglePins},
    }};

    for (const auto& [action, shortcut] : targets) {
        if (shortcut.empty()) {
            continue;
        }
        const auto reg = registerAction(action, shortcut);
        if (!reg.ok) {
            // Roll back all registrations cleanly.
            hotkeyManager_.unregisterAll();
            if (!suspended_) {
                registerBindingSetBestEffort(previousBindings);
            }
            activeBindings_ = previousBindings;
            return {
                .ok = false,
                .errorMessage = std::string(core::hotkeyActionDisplayName(action)) + ": " +
                                reg.errorMessage,
            };
        }
    }

    // All new bindings succeeded in Win32 — commit & persist to settings.ini.
    activeBindings_ = normalized;
    settings_.setHotkeyBindings(activeBindings_);

    // If hotkeys are currently suspended (e.g. a hotkey field is recording), keep them unregistered
    // until recording exits and resumeHotkeys() runs.
    if (suspended_) {
        hotkeyManager_.unregisterAll();
    }

    emit activeHotkeysChanged(activeBindings_);
    return {.ok = true, .errorMessage = {}};
}

} // namespace aidiediepaste::ui
