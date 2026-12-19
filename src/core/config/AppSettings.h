#pragma once

#include "core/annotation/AnnotationTypes.h"
#include "core/config/PortableConfig.h"
#include "core/hotkeys/HotkeyBinding.h"

#include <QSettings>
#include <QString>
#include <QVariant>

namespace aidiediepaste::core {

// INI-only application settings wrapper. Never writes to the Windows Registry.
class AppSettings {
public:
    explicit AppSettings(ConfigLocation location);

    [[nodiscard]] const ConfigLocation& location() const noexcept { return location_; }
    [[nodiscard]] QVariant value(const QString& key,
                                 const QVariant& defaultValue = {}) const;
    void setValue(const QString& key, const QVariant& value);
    void sync();

    // Typed global hotkey preferences (persisted under [Hotkeys]).
    // Empty string represents an intentionally cleared/unbound hotkey.
    [[nodiscard]] QString captureHotkey() const;
    [[nodiscard]] bool hasExplicitCaptureHotkey() const;
    void setCaptureHotkey(const QString& shortcut);

    [[nodiscard]] QString pinClipboardHotkey() const;
    void setPinClipboardHotkey(const QString& shortcut);

    [[nodiscard]] QString togglePinsHotkey() const;
    void setTogglePinsHotkey(const QString& shortcut);

    [[nodiscard]] HotkeyBindingSet hotkeyBindings() const;
    void setHotkeyBindings(const HotkeyBindingSet& bindings);

    // Typed save preferences (persisted under [Capture]).
    [[nodiscard]] QString lastSaveDirectory() const;
    void setLastSaveDirectory(const QString& dir);

    [[nodiscard]] QString lastSaveFormat() const;
    void setLastSaveFormat(const QString& format);

    // Typed annotation style preferences (persisted under [Annotation]).
    [[nodiscard]] QString annotationColor() const;
    void setAnnotationColor(const QString& hexColor);

    [[nodiscard]] int annotationStrokeWidth() const;
    void setAnnotationStrokeWidth(int widthLogicalPx);

    [[nodiscard]] int annotationFontSize() const;
    void setAnnotationFontSize(int sizeLogicalPx);

    [[nodiscard]] int annotationMosaicBlockSize() const;
    void setAnnotationMosaicBlockSize(int blockSizePx);

    [[nodiscard]] int annotationMosaicBrushWidth() const;
    void setAnnotationMosaicBrushWidth(int brushWidthLogicalPx);

    [[nodiscard]] QString annotationMosaicShape() const;
    void setAnnotationMosaicShape(const QString& shape);

    [[nodiscard]] ArrowLinePreset annotationArrowLinePreset() const;
    void setAnnotationArrowLinePreset(ArrowLinePreset preset);

    static inline constexpr auto kDefaultCaptureHotkey = "F1";
    static inline constexpr auto kFallbackCaptureHotkey = "Ctrl+Shift+A";
    static inline constexpr auto kDefaultPinClipboardHotkey = "F3";
    static inline constexpr auto kDefaultTogglePinsHotkey = "Shift+F3";
    static inline constexpr auto kDefaultAnnotationColor = "#EF4444";

private:
    ConfigLocation location_;
    QSettings settings_;
};

} // namespace aidiediepaste::core
