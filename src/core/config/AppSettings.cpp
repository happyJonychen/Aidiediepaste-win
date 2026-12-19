#include "core/config/AppSettings.h"

#include <algorithm>

namespace aidiediepaste::core {
namespace {

constexpr int kCurrentSchemaVersion = 1;
constexpr auto kSchemaVersionKey = "schema_version";
constexpr auto kCaptureHotkeyKey = "Hotkeys/capture";
constexpr auto kPinClipboardHotkeyKey = "Hotkeys/pin_clipboard";
constexpr auto kTogglePinsHotkeyKey = "Hotkeys/toggle_pins";
constexpr auto kLastSaveDirKey = "Capture/last_save_dir";
constexpr auto kLastSaveFormatKey = "Capture/last_save_format";

constexpr auto kAnnotationColorKey = "Annotation/color";
constexpr auto kAnnotationStrokeWidthKey = "Annotation/stroke_width";
constexpr auto kAnnotationFontSizeKey = "Annotation/font_size";
constexpr auto kAnnotationMosaicBlockSizeKey = "Annotation/mosaic_block_size";
constexpr auto kAnnotationMosaicBrushWidthKey = "Annotation/mosaic_brush_width";
constexpr auto kAnnotationMosaicShapeKey = "Annotation/mosaic_shape";
constexpr auto kAnnotationArrowLinePresetKey = "Annotation/arrow_line_preset";

} // namespace

AppSettings::AppSettings(ConfigLocation location)
    : location_(std::move(location)),
      settings_(QString::fromStdWString(location_.settingsFile.wstring()),
                QSettings::IniFormat) {
    bool modified = false;
    if (!settings_.contains(QString::fromLatin1(kSchemaVersionKey))) {
        settings_.setValue(QString::fromLatin1(kSchemaVersionKey), kCurrentSchemaVersion);
        modified = true;
    }
    if (!settings_.contains(QString::fromLatin1(kCaptureHotkeyKey))) {
        settings_.setValue(QString::fromLatin1(kCaptureHotkeyKey),
                           QString::fromLatin1(kDefaultCaptureHotkey));
        modified = true;
    }
    if (!settings_.contains(QString::fromLatin1(kPinClipboardHotkeyKey))) {
        settings_.setValue(QString::fromLatin1(kPinClipboardHotkeyKey),
                           QString::fromLatin1(kDefaultPinClipboardHotkey));
        modified = true;
    }
    if (!settings_.contains(QString::fromLatin1(kTogglePinsHotkeyKey))) {
        settings_.setValue(QString::fromLatin1(kTogglePinsHotkeyKey),
                           QString::fromLatin1(kDefaultTogglePinsHotkey));
        modified = true;
    }
    if (modified) {
        settings_.sync();
    }
}

QVariant AppSettings::value(const QString& key, const QVariant& defaultValue) const {
    return settings_.value(key, defaultValue);
}

void AppSettings::setValue(const QString& key, const QVariant& value) {
    settings_.setValue(key, value);
}

void AppSettings::sync() {
    settings_.sync();
}

QString AppSettings::captureHotkey() const {
    if (!settings_.contains(QString::fromLatin1(kCaptureHotkeyKey))) {
        return QString::fromLatin1(kDefaultCaptureHotkey);
    }
    return settings_.value(QString::fromLatin1(kCaptureHotkeyKey)).toString().trimmed();
}

bool AppSettings::hasExplicitCaptureHotkey() const {
    const QString configured = captureHotkey();
    return configured.compare(QString::fromLatin1(kDefaultCaptureHotkey),
                              Qt::CaseInsensitive) != 0;
}

void AppSettings::setCaptureHotkey(const QString& shortcut) {
    settings_.setValue(QString::fromLatin1(kCaptureHotkeyKey), shortcut.trimmed());
    settings_.sync();
}

QString AppSettings::pinClipboardHotkey() const {
    if (!settings_.contains(QString::fromLatin1(kPinClipboardHotkeyKey))) {
        return QString::fromLatin1(kDefaultPinClipboardHotkey);
    }
    return settings_.value(QString::fromLatin1(kPinClipboardHotkeyKey)).toString().trimmed();
}

void AppSettings::setPinClipboardHotkey(const QString& shortcut) {
    settings_.setValue(QString::fromLatin1(kPinClipboardHotkeyKey), shortcut.trimmed());
    settings_.sync();
}

QString AppSettings::togglePinsHotkey() const {
    if (!settings_.contains(QString::fromLatin1(kTogglePinsHotkeyKey))) {
        return QString::fromLatin1(kDefaultTogglePinsHotkey);
    }
    return settings_.value(QString::fromLatin1(kTogglePinsHotkeyKey)).toString().trimmed();
}

void AppSettings::setTogglePinsHotkey(const QString& shortcut) {
    settings_.setValue(QString::fromLatin1(kTogglePinsHotkeyKey), shortcut.trimmed());
    settings_.sync();
}

HotkeyBindingSet AppSettings::hotkeyBindings() const {
    return {
        .capture = captureHotkey().toStdString(),
        .pinClipboard = pinClipboardHotkey().toStdString(),
        .togglePins = togglePinsHotkey().toStdString(),
    };
}

void AppSettings::setHotkeyBindings(const HotkeyBindingSet& bindings) {
    settings_.setValue(QString::fromLatin1(kCaptureHotkeyKey),
                       QString::fromStdString(bindings.capture).trimmed());
    settings_.setValue(QString::fromLatin1(kPinClipboardHotkeyKey),
                       QString::fromStdString(bindings.pinClipboard).trimmed());
    settings_.setValue(QString::fromLatin1(kTogglePinsHotkeyKey),
                       QString::fromStdString(bindings.togglePins).trimmed());
    settings_.sync();
}

QString AppSettings::lastSaveDirectory() const {
    return settings_.value(QString::fromLatin1(kLastSaveDirKey)).toString();
}

void AppSettings::setLastSaveDirectory(const QString& dir) {
    settings_.setValue(QString::fromLatin1(kLastSaveDirKey), dir);
    settings_.sync();
}

QString AppSettings::lastSaveFormat() const {
    const QString fmt =
        settings_.value(QString::fromLatin1(kLastSaveFormatKey), QStringLiteral("png"))
            .toString()
            .toLower();
    return (fmt == QStringLiteral("jpg") || fmt == QStringLiteral("jpeg"))
        ? QStringLiteral("jpg")
        : QStringLiteral("png");
}

void AppSettings::setLastSaveFormat(const QString& format) {
    const QString normalized = format.trimmed().toLower();
    settings_.setValue(QString::fromLatin1(kLastSaveFormatKey),
                       (normalized == QStringLiteral("jpg") ||
                        normalized == QStringLiteral("jpeg"))
                           ? QStringLiteral("jpg")
                           : QStringLiteral("png"));
    settings_.sync();
}

QString AppSettings::annotationColor() const {
    const QString color =
        settings_.value(QString::fromLatin1(kAnnotationColorKey),
                        QString::fromLatin1(kDefaultAnnotationColor))
            .toString()
            .trimmed();
    return color.isEmpty() ? QString::fromLatin1(kDefaultAnnotationColor) : color;
}

void AppSettings::setAnnotationColor(const QString& hexColor) {
    settings_.setValue(QString::fromLatin1(kAnnotationColorKey), hexColor.trimmed());
    settings_.sync();
}

int AppSettings::annotationStrokeWidth() const {
    return std::clamp(
        settings_.value(QString::fromLatin1(kAnnotationStrokeWidthKey), 4).toInt(), 1, 20);
}

void AppSettings::setAnnotationStrokeWidth(int widthLogicalPx) {
    settings_.setValue(QString::fromLatin1(kAnnotationStrokeWidthKey),
                       std::clamp(widthLogicalPx, 1, 20));
    settings_.sync();
}

int AppSettings::annotationFontSize() const {
    return std::clamp(
        settings_.value(QString::fromLatin1(kAnnotationFontSizeKey), 18).toInt(), 10, 72);
}

void AppSettings::setAnnotationFontSize(int sizeLogicalPx) {
    settings_.setValue(QString::fromLatin1(kAnnotationFontSizeKey),
                       std::clamp(sizeLogicalPx, 10, 72));
    settings_.sync();
}

int AppSettings::annotationMosaicBlockSize() const {
    return std::clamp(
        settings_.value(QString::fromLatin1(kAnnotationMosaicBlockSizeKey), 12).toInt(), 4, 48);
}

void AppSettings::setAnnotationMosaicBlockSize(int blockSizePx) {
    settings_.setValue(QString::fromLatin1(kAnnotationMosaicBlockSizeKey),
                       std::clamp(blockSizePx, 4, 48));
    settings_.sync();
}

int AppSettings::annotationMosaicBrushWidth() const {
    return std::clamp(
        settings_.value(QString::fromLatin1(kAnnotationMosaicBrushWidthKey), 28).toInt(), 8, 96);
}

void AppSettings::setAnnotationMosaicBrushWidth(int brushWidthLogicalPx) {
    settings_.setValue(QString::fromLatin1(kAnnotationMosaicBrushWidthKey),
                       std::clamp(brushWidthLogicalPx, 8, 96));
    settings_.sync();
}

QString AppSettings::annotationMosaicShape() const {
    const QString shape =
        settings_.value(QString::fromLatin1(kAnnotationMosaicShapeKey), QStringLiteral("brush"))
            .toString()
            .trimmed()
            .toLower();
    return shape == QStringLiteral("rect") ? QStringLiteral("rect") : QStringLiteral("brush");
}

void AppSettings::setAnnotationMosaicShape(const QString& shape) {
    const QString normalized = shape.trimmed().toLower();
    settings_.setValue(QString::fromLatin1(kAnnotationMosaicShapeKey),
                       normalized == QStringLiteral("rect") ? QStringLiteral("rect")
                                                            : QStringLiteral("brush"));
    settings_.sync();
}

ArrowLinePreset AppSettings::annotationArrowLinePreset() const {
    const QString raw =
        settings_
            .value(QString::fromLatin1(kAnnotationArrowLinePresetKey),
                   QStringLiteral("solid_arrow"))
            .toString();
    return arrowLinePresetFromKey(raw.toStdString());
}

void AppSettings::setAnnotationArrowLinePreset(ArrowLinePreset preset) {
    const std::string_view key = arrowLinePresetToKey(preset);
    settings_.setValue(QString::fromLatin1(kAnnotationArrowLinePresetKey),
                       QString::fromLatin1(key.data(), static_cast<qsizetype>(key.size())));
    settings_.sync();
}

} // namespace aidiediepaste::core
