#pragma once

#include "core/annotation/AnnotationTypes.h"
#include "core/annotation/ColorUtils.h"
#include "core/config/PortableConfig.h"
#include "core/hotkeys/HotkeyBinding.h"
#include "core/i18n/AppLanguage.h"
#include "core/translation/TranslationTypes.h"

#include <QSettings>
#include <QString>
#include <QVariant>

#include <span>
#include <vector>

namespace aidiediepaste::core {

inline constexpr int kMinCaptureDelaySeconds = 1;
inline constexpr int kMaxCaptureDelaySeconds = 30;
inline constexpr int kDefaultCaptureDelaySeconds = 3;

[[nodiscard]] constexpr int clampCaptureDelaySeconds(int seconds) noexcept {
    return seconds < kMinCaptureDelaySeconds
               ? kMinCaptureDelaySeconds
               : (seconds > kMaxCaptureDelaySeconds ? kMaxCaptureDelaySeconds : seconds);
}

// INI-only application settings wrapper. Never writes to the Windows Registry.
class AppSettings {
public:
    explicit AppSettings(ConfigLocation location);

    [[nodiscard]] const ConfigLocation& location() const noexcept { return location_; }
    [[nodiscard]] QVariant value(const QString& key,
                                 const QVariant& defaultValue = {}) const;
    void setValue(const QString& key, const QVariant& value);
    void sync();

    // UI language preference (persisted under [General]/language, default "auto").
    [[nodiscard]] LanguagePreference uiLanguage() const;
    void setUiLanguage(LanguagePreference preference);

    // First-run User Guide completion flag (persisted under [General]/onboarding_completed, default false).
    [[nodiscard]] bool onboardingCompleted() const;
    void setOnboardingCompleted(bool completed);

    // Typed global hotkey preferences (persisted under [Hotkeys]).
    // Empty string represents an intentionally cleared/unbound hotkey.
    [[nodiscard]] QString captureHotkey() const;
    [[nodiscard]] bool hasExplicitCaptureHotkey() const;
    void setCaptureHotkey(const QString& shortcut);

    [[nodiscard]] QString delayedCaptureHotkey() const;
    void setDelayedCaptureHotkey(const QString& shortcut);

    [[nodiscard]] QString pinClipboardHotkey() const;
    void setPinClipboardHotkey(const QString& shortcut);

    [[nodiscard]] QString togglePinsHotkey() const;
    void setTogglePinsHotkey(const QString& shortcut);

    [[nodiscard]] HotkeyBindingSet hotkeyBindings() const;
    void setHotkeyBindings(const HotkeyBindingSet& bindings);

    // Typed in-capture shortcut preferences (persisted under [Hotkeys], NEVER registered globally).
    // Empty string represents an intentionally cleared/disabled shortcut.
    [[nodiscard]] QString historyPrevShortcut() const;
    void setHistoryPrevShortcut(const QString& shortcut);

    [[nodiscard]] QString historyNextShortcut() const;
    void setHistoryNextShortcut(const QString& shortcut);

    [[nodiscard]] CaptureShortcutSet captureShortcuts() const;
    void setCaptureShortcuts(const CaptureShortcutSet& shortcuts);

    // Typed save & delayed-capture preferences (persisted under [Capture]).
    [[nodiscard]] int captureDelaySeconds() const;
    void setCaptureDelaySeconds(int seconds);

    [[nodiscard]] QString lastSaveDirectory() const;
    void setLastSaveDirectory(const QString& dir);

    [[nodiscard]] QString lastSaveFormat() const;
    void setLastSaveFormat(const QString& format);

    [[nodiscard]] ColorCopyFormat colorPickerFormat() const;
    void setColorPickerFormat(ColorCopyFormat format);

    // Typed annotation style preferences (persisted under [Annotation]).
    [[nodiscard]] QString annotationColor() const;
    void setAnnotationColor(const QString& hexColor);

    [[nodiscard]] std::vector<RgbaColor> recentCustomAnnotationColors() const;
    void setRecentCustomAnnotationColors(std::span<const RgbaColor> colors);

    [[nodiscard]] int annotationStrokeWidth() const;
    void setAnnotationStrokeWidth(int widthLogicalPx);

    [[nodiscard]] int annotationFontSize() const;
    void setAnnotationFontSize(int sizeLogicalPx);

    [[nodiscard]] int annotationMosaicBlockSize() const;
    void setAnnotationMosaicBlockSize(int blockSizePx);

    [[nodiscard]] int annotationMosaicBrushWidth() const;
    void setAnnotationMosaicBrushWidth(int brushWidthLogicalPx);

    [[nodiscard]] int annotationEraserWidth() const;
    void setAnnotationEraserWidth(int widthLogicalPx);

    [[nodiscard]] QString annotationMosaicShape() const;
    void setAnnotationMosaicShape(const QString& shape);

    [[nodiscard]] ArrowLinePreset annotationArrowLinePreset() const;
    void setAnnotationArrowLinePreset(ArrowLinePreset preset);

    [[nodiscard]] TextFormatStyle annotationTextFormat() const;
    void setAnnotationTextFormat(TextFormatStyle format);

    // Typed OCR preferences (persisted under [Ocr]/language, default "auto").
    [[nodiscard]] std::string ocrLanguageTag() const;
    void setOcrLanguageTag(std::string_view tag);

    // Typed update preferences (persisted under [Update], zero Registry writes).
    [[nodiscard]] bool autoCheckUpdatesOnStartup() const;
    void setAutoCheckUpdatesOnStartup(bool enabled);

    [[nodiscard]] QString skippedUpdateVersion() const;
    void setSkippedUpdateVersion(const QString& version);

    // Typed translation preferences (persisted under [Translation], zero Registry writes).
    // All secret fields store DPAPI-encrypted blobs ("dpapi:v1:<base64>") or empty string.
    [[nodiscard]] TranslationStoredSettings translationSettings() const;
    void setTranslationSettings(const TranslationStoredSettings& settings);

    [[nodiscard]] TranslationTargetLanguage translationTargetLanguage() const;
    void setTranslationTargetLanguage(TranslationTargetLanguage language);

    static inline constexpr auto kDefaultLanguageKey = "auto";
    static inline constexpr auto kDefaultOcrLanguageTag = "auto";
    static inline constexpr auto kDefaultCaptureHotkey = "F1";
    static inline constexpr auto kFallbackCaptureHotkey = "Ctrl+Shift+A";
    static inline constexpr auto kDefaultDelayedCaptureHotkey = "";
    static inline constexpr auto kDefaultPinClipboardHotkey = "F3";
    static inline constexpr auto kDefaultTogglePinsHotkey = "Shift+F3";
    static inline constexpr auto kDefaultHistoryPrevShortcut = ",";
    static inline constexpr auto kDefaultHistoryNextShortcut = ".";
    static inline constexpr auto kDefaultAnnotationColor = "#EF4444";

private:
    ConfigLocation location_;
    QSettings settings_;
};

} // namespace aidiediepaste::core
