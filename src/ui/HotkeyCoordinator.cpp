#include "ui/HotkeyCoordinator.h"

#include "core/config/AppSettings.h"
#include "ui/LocalizationManager.h"

#include <QStringList>

#include <array>

namespace aidiediepaste::ui {

HotkeyCoordinator::HotkeyCoordinator(core::AppSettings& settings,
                                     LocalizationManager& localization,
                                     platform::IHotkeyManager& hotkeyManager,
                                     TriggerCallback onCapture,
                                     TriggerCallback onDelayedCapture,
                                     TriggerCallback onPinClipboard,
                                     TriggerCallback onTogglePins,
                                     QObject* parent)
    : QObject(parent),
      settings_(settings),
      localization_(localization),
      hotkeyManager_(hotkeyManager),
      onCapture_(std::move(onCapture)),
      onDelayedCapture_(std::move(onDelayedCapture)),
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
    case core::HotkeyAction::DelayedCapture:
        cb = onDelayedCapture_;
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
    if (!bindings.delayedCapture.empty()) {
        (void)registerAction(core::HotkeyAction::DelayedCapture, bindings.delayedCapture);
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
    const core::ResolvedLanguage lang = localization_.resolvedLanguage();
    activeBindings_ = {};
    QStringList warnings;

    const auto localizedRegError = [this](const platform::HotkeyRegistrationResult& reg,
                                          const std::string& shortcut) -> QString {
        if (reg.conflict) {
            return localization_.tr(core::TextKey::HotkeyErrGlobalConflict)
                .arg(QString::fromStdString(shortcut));
        }
        return QString::fromUtf8(
            reg.errorMessage.data(), static_cast<qsizetype>(reg.errorMessage.size()));
    };

    // 1. Capture Screen (preserve non-destructive runtime fallback F1 -> Ctrl+Shift+A on default conflict)
    if (!configured.capture.empty()) {
        const auto reg = registerAction(core::HotkeyAction::CaptureScreen, configured.capture);
        if (reg.ok) {
            activeBindings_.capture =
                core::parseAndNormalizeHotkey(configured.capture, lang).canonicalText;
        } else if (reg.conflict && !settings_.hasExplicitCaptureHotkey()) {
            const std::string fallbackKey = core::AppSettings::kFallbackCaptureHotkey;
            const auto fallbackReg =
                registerAction(core::HotkeyAction::CaptureScreen, fallbackKey);
            if (fallbackReg.ok) {
                activeBindings_.capture = fallbackKey;
                warnings << localization_.tr(core::TextKey::HotkeyWarnCaptureFallback)
                                .arg(QString::fromStdString(configured.capture),
                                     QString::fromStdString(fallbackKey));
            } else {
                warnings << localization_.tr(core::TextKey::HotkeyWarnCaptureBothFailed)
                                .arg(QString::fromStdString(configured.capture),
                                     QString::fromStdString(fallbackKey),
                                     localizedRegError(fallbackReg, fallbackKey));
            }
        } else {
            warnings << QStringLiteral("%1 (%2): %3")
                            .arg(localization_.tr(core::TextKey::ActionCaptureScreen),
                                 QString::fromStdString(configured.capture),
                                 localizedRegError(reg, configured.capture));
        }
    }

    // 2. Delayed Capture (optional; empty skips RegisterHotKey cleanly)
    if (!configured.delayedCapture.empty()) {
        const auto reg =
            registerAction(core::HotkeyAction::DelayedCapture, configured.delayedCapture);
        if (reg.ok) {
            activeBindings_.delayedCapture =
                core::parseAndNormalizeHotkey(configured.delayedCapture, lang).canonicalText;
        } else {
            warnings << QStringLiteral("%1 (%2): %3")
                            .arg(localization_.tr(core::TextKey::ActionDelayedCapture),
                                 QString::fromStdString(configured.delayedCapture),
                                 localizedRegError(reg, configured.delayedCapture));
        }
    }

    // 3. Pin from Clipboard
    if (!configured.pinClipboard.empty()) {
        const auto reg =
            registerAction(core::HotkeyAction::PinClipboard, configured.pinClipboard);
        if (reg.ok) {
            activeBindings_.pinClipboard =
                core::parseAndNormalizeHotkey(configured.pinClipboard, lang).canonicalText;
        } else {
            warnings << QStringLiteral("%1 (%2): %3")
                            .arg(localization_.tr(core::TextKey::ActionPinClipboard),
                                 QString::fromStdString(configured.pinClipboard),
                                 localizedRegError(reg, configured.pinClipboard));
        }
    }

    // 3. Show / Hide All Pins
    if (!configured.togglePins.empty()) {
        const auto reg =
            registerAction(core::HotkeyAction::ToggleAllPins, configured.togglePins);
        if (reg.ok) {
            activeBindings_.togglePins =
                core::parseAndNormalizeHotkey(configured.togglePins, lang).canonicalText;
        } else {
            warnings << QStringLiteral("%1 (%2): %3")
                            .arg(localization_.tr(core::TextKey::ActionToggleAllPins),
                                 QString::fromStdString(configured.togglePins),
                                 localizedRegError(reg, configured.togglePins));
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
    const core::ResolvedLanguage lang = localization_.resolvedLanguage();
    const auto validation = core::validateHotkeySet(newBindings, lang);
    if (!validation.ok) {
        return {.ok = false, .errorMessage = validation.errorMessage};
    }

    const core::HotkeyBindingSet previousBindings = activeBindings_;
    const core::HotkeyBindingSet& normalized = validation.normalized;

    // Transactional rebind: unregister all first so swaps (e.g. F1 <-> F3) never self-conflict.
    hotkeyManager_.unregisterAll();

    const std::array<std::pair<core::HotkeyAction, std::string>, 4> targets = {{
        {core::HotkeyAction::CaptureScreen, normalized.capture},
        {core::HotkeyAction::DelayedCapture, normalized.delayedCapture},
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
            const std::string detail = reg.conflict
                ? localization_.tr(core::TextKey::HotkeyErrGlobalConflict)
                      .arg(QString::fromStdString(shortcut))
                      .toStdString()
                : reg.errorMessage;
            return {
                .ok = false,
                .errorMessage = std::string(core::hotkeyActionDisplayName(action, lang)) + ": " +
                                detail,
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
