#include "core/config/AppSettings.h"

#include "core/update/UpdateUtils.h"

#include <QMetaType>
#include <QStringList>

#include <algorithm>

namespace aidiediepaste::core {
namespace {

constexpr int kCurrentSchemaVersion = 1;
constexpr auto kSchemaVersionKey = "schema_version";
// Unprefixed keys write under [General] in QSettings::IniFormat (matching schema_version).
constexpr auto kLanguageKey = "language";
constexpr auto kOnboardingCompletedKey = "onboarding_completed";
constexpr auto kCaptureHotkeyKey = "Hotkeys/capture";
constexpr auto kDelayedCaptureHotkeyKey = "Hotkeys/delayed_capture";
constexpr auto kPinClipboardHotkeyKey = "Hotkeys/pin_clipboard";
constexpr auto kTogglePinsHotkeyKey = "Hotkeys/toggle_pins";
constexpr auto kHistoryPrevShortcutKey = "Hotkeys/history_prev";
constexpr auto kHistoryNextShortcutKey = "Hotkeys/history_next";
constexpr auto kCaptureDelaySecondsKey = "Capture/delay_seconds";
constexpr auto kLastSaveDirKey = "Capture/last_save_dir";
constexpr auto kLastSaveFormatKey = "Capture/last_save_format";

constexpr auto kAnnotationColorKey = "Annotation/color";
constexpr auto kAnnotationStrokeWidthKey = "Annotation/stroke_width";
constexpr auto kAnnotationFontSizeKey = "Annotation/font_size";
constexpr auto kAnnotationMosaicBlockSizeKey = "Annotation/mosaic_block_size";
constexpr auto kAnnotationMosaicBrushWidthKey = "Annotation/mosaic_brush_width";
constexpr auto kAnnotationMosaicShapeKey = "Annotation/mosaic_shape";
constexpr auto kAnnotationArrowLinePresetKey = "Annotation/arrow_line_preset";
constexpr auto kAnnotationTextBoldKey = "Annotation/text_bold";
constexpr auto kAnnotationTextItalicKey = "Annotation/text_italic";
constexpr auto kAnnotationTextUnderlineKey = "Annotation/text_underline";
constexpr auto kAnnotationTextStrikethroughKey = "Annotation/text_strikethrough";
constexpr auto kOcrLanguageKey = "Ocr/language";
constexpr auto kUpdateAutoCheckKey = "Update/auto_check_on_startup";
constexpr auto kUpdateSkippedVersionKey = "Update/skipped_version";

// QSettings::IniFormat splits unquoted commas into QStringList; rejoin so both
// Qt-quoted `history_prev=","` and hand-edited `history_prev=,` preserve `,`.
QString readIniStringPreservingComma(const QSettings& settings, const QString& key) {
    const QVariant raw = settings.value(key);
    if (raw.metaType().id() == QMetaType::QStringList) {
        return raw.toStringList().join(QLatin1Char(',')).trimmed();
    }
    return raw.toString().trimmed();
}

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
    if (!settings_.contains(QString::fromLatin1(kLanguageKey))) {
        settings_.setValue(QString::fromLatin1(kLanguageKey),
                           QString::fromLatin1(kDefaultLanguageKey));
        modified = true;
    }
    if (!settings_.contains(QString::fromLatin1(kOnboardingCompletedKey))) {
        settings_.setValue(QString::fromLatin1(kOnboardingCompletedKey), false);
        modified = true;
    }
    if (!settings_.contains(QString::fromLatin1(kCaptureHotkeyKey))) {
        settings_.setValue(QString::fromLatin1(kCaptureHotkeyKey),
                           QString::fromLatin1(kDefaultCaptureHotkey));
        modified = true;
    }
    if (!settings_.contains(QString::fromLatin1(kDelayedCaptureHotkeyKey))) {
        settings_.setValue(QString::fromLatin1(kDelayedCaptureHotkeyKey),
                           QString::fromLatin1(kDefaultDelayedCaptureHotkey));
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
    if (!settings_.contains(QString::fromLatin1(kHistoryPrevShortcutKey))) {
        settings_.setValue(QString::fromLatin1(kHistoryPrevShortcutKey),
                           QString::fromLatin1(kDefaultHistoryPrevShortcut));
        modified = true;
    }
    if (!settings_.contains(QString::fromLatin1(kHistoryNextShortcutKey))) {
        settings_.setValue(QString::fromLatin1(kHistoryNextShortcutKey),
                           QString::fromLatin1(kDefaultHistoryNextShortcut));
        modified = true;
    }
    if (!settings_.contains(QString::fromLatin1(kCaptureDelaySecondsKey))) {
        settings_.setValue(QString::fromLatin1(kCaptureDelaySecondsKey),
                           kDefaultCaptureDelaySeconds);
        modified = true;
    }
    if (!settings_.contains(QString::fromLatin1(kOcrLanguageKey))) {
        settings_.setValue(QString::fromLatin1(kOcrLanguageKey),
                           QString::fromLatin1(kDefaultOcrLanguageTag));
        modified = true;
    }
    if (!settings_.contains(QString::fromLatin1(kUpdateAutoCheckKey))) {
        settings_.setValue(QString::fromLatin1(kUpdateAutoCheckKey), true);
        modified = true;
    }
    if (!settings_.contains(QString::fromLatin1(kUpdateSkippedVersionKey))) {
        settings_.setValue(QString::fromLatin1(kUpdateSkippedVersionKey), QString());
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

LanguagePreference AppSettings::uiLanguage() const {
    const QString key = QString::fromLatin1(kLanguageKey);
    if (!settings_.contains(key)) {
        return LanguagePreference::Auto;
    }
    return languagePreferenceFromKey(settings_.value(key).toString().toStdString());
}

void AppSettings::setUiLanguage(LanguagePreference preference) {
    const std::string_view keyVal = languagePreferenceToKey(preference);
    settings_.setValue(QString::fromLatin1(kLanguageKey),
                       QString::fromLatin1(keyVal.data(), static_cast<qsizetype>(keyVal.size())));
    settings_.sync();
}

bool AppSettings::onboardingCompleted() const {
    const QString key = QString::fromLatin1(kOnboardingCompletedKey);
    if (!settings_.contains(key)) {
        return false;
    }
    // Strict boolean parsing: only explicit "true" / "1" evaluate true; hand-edited garbage
    // safely falls back to false instead of QVariant::toBool()'s truthy fallback.
    const QString raw = settings_.value(key).toString().trimmed().toLower();
    return raw == QStringLiteral("true") || raw == QStringLiteral("1");
}

void AppSettings::setOnboardingCompleted(bool completed) {
    settings_.setValue(QString::fromLatin1(kOnboardingCompletedKey), completed);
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

QString AppSettings::delayedCaptureHotkey() const {
    if (!settings_.contains(QString::fromLatin1(kDelayedCaptureHotkeyKey))) {
        return QString::fromLatin1(kDefaultDelayedCaptureHotkey);
    }
    return settings_.value(QString::fromLatin1(kDelayedCaptureHotkeyKey)).toString().trimmed();
}

void AppSettings::setDelayedCaptureHotkey(const QString& shortcut) {
    settings_.setValue(QString::fromLatin1(kDelayedCaptureHotkeyKey), shortcut.trimmed());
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
        .delayedCapture = delayedCaptureHotkey().toStdString(),
    };
}

void AppSettings::setHotkeyBindings(const HotkeyBindingSet& bindings) {
    settings_.setValue(QString::fromLatin1(kCaptureHotkeyKey),
                       QString::fromStdString(bindings.capture).trimmed());
    settings_.setValue(QString::fromLatin1(kDelayedCaptureHotkeyKey),
                       QString::fromStdString(bindings.delayedCapture).trimmed());
    settings_.setValue(QString::fromLatin1(kPinClipboardHotkeyKey),
                       QString::fromStdString(bindings.pinClipboard).trimmed());
    settings_.setValue(QString::fromLatin1(kTogglePinsHotkeyKey),
                       QString::fromStdString(bindings.togglePins).trimmed());
    settings_.sync();
}

QString AppSettings::historyPrevShortcut() const {
    const QString key = QString::fromLatin1(kHistoryPrevShortcutKey);
    if (!settings_.contains(key)) {
        return QString::fromLatin1(kDefaultHistoryPrevShortcut);
    }
    return readIniStringPreservingComma(settings_, key);
}

void AppSettings::setHistoryPrevShortcut(const QString& shortcut) {
    settings_.setValue(QString::fromLatin1(kHistoryPrevShortcutKey), shortcut.trimmed());
    settings_.sync();
}

QString AppSettings::historyNextShortcut() const {
    const QString key = QString::fromLatin1(kHistoryNextShortcutKey);
    if (!settings_.contains(key)) {
        return QString::fromLatin1(kDefaultHistoryNextShortcut);
    }
    return readIniStringPreservingComma(settings_, key);
}

void AppSettings::setHistoryNextShortcut(const QString& shortcut) {
    settings_.setValue(QString::fromLatin1(kHistoryNextShortcutKey), shortcut.trimmed());
    settings_.sync();
}

CaptureShortcutSet AppSettings::captureShortcuts() const {
    return {
        .historyPrev = historyPrevShortcut().toStdString(),
        .historyNext = historyNextShortcut().toStdString(),
    };
}

void AppSettings::setCaptureShortcuts(const CaptureShortcutSet& shortcuts) {
    settings_.setValue(QString::fromLatin1(kHistoryPrevShortcutKey),
                       QString::fromStdString(shortcuts.historyPrev).trimmed());
    settings_.setValue(QString::fromLatin1(kHistoryNextShortcutKey),
                       QString::fromStdString(shortcuts.historyNext).trimmed());
    settings_.sync();
}

int AppSettings::captureDelaySeconds() const {
    const QString key = QString::fromLatin1(kCaptureDelaySecondsKey);
    if (!settings_.contains(key)) {
        return kDefaultCaptureDelaySeconds;
    }
    bool ok = false;
    const int parsed = settings_.value(key).toInt(&ok);
    return ok ? clampCaptureDelaySeconds(parsed) : kDefaultCaptureDelaySeconds;
}

void AppSettings::setCaptureDelaySeconds(int seconds) {
    settings_.setValue(QString::fromLatin1(kCaptureDelaySecondsKey),
                       clampCaptureDelaySeconds(seconds));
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
    return clampAnnotationFontSize(
        settings_.value(QString::fromLatin1(kAnnotationFontSizeKey), kDefaultAnnotationFontSizePx)
            .toInt());
}

void AppSettings::setAnnotationFontSize(int sizeLogicalPx) {
    settings_.setValue(QString::fromLatin1(kAnnotationFontSizeKey),
                       clampAnnotationFontSize(sizeLogicalPx));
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

TextFormatStyle AppSettings::annotationTextFormat() const {
    return {
        .bold = settings_.value(QString::fromLatin1(kAnnotationTextBoldKey), false).toBool(),
        .italic = settings_.value(QString::fromLatin1(kAnnotationTextItalicKey), false).toBool(),
        .underline =
            settings_.value(QString::fromLatin1(kAnnotationTextUnderlineKey), false).toBool(),
        .strikethrough =
            settings_.value(QString::fromLatin1(kAnnotationTextStrikethroughKey), false).toBool(),
    };
}

void AppSettings::setAnnotationTextFormat(TextFormatStyle format) {
    settings_.setValue(QString::fromLatin1(kAnnotationTextBoldKey), format.bold);
    settings_.setValue(QString::fromLatin1(kAnnotationTextItalicKey), format.italic);
    settings_.setValue(QString::fromLatin1(kAnnotationTextUnderlineKey), format.underline);
    settings_.setValue(QString::fromLatin1(kAnnotationTextStrikethroughKey), format.strikethrough);
    settings_.sync();
}

std::string AppSettings::ocrLanguageTag() const {
    const QString key = QString::fromLatin1(kOcrLanguageKey);
    if (!settings_.contains(key)) {
        return std::string(kDefaultOcrLanguageTag);
    }
    const QString raw = settings_.value(key).toString().trimmed();
    return raw.isEmpty() ? std::string(kDefaultOcrLanguageTag) : raw.toStdString();
}

void AppSettings::setOcrLanguageTag(std::string_view tag) {
    const QString trimmed =
        QString::fromUtf8(tag.data(), static_cast<qsizetype>(tag.size())).trimmed();
    settings_.setValue(
        QString::fromLatin1(kOcrLanguageKey),
        trimmed.isEmpty() ? QString::fromLatin1(kDefaultOcrLanguageTag) : trimmed);
    settings_.sync();
}

bool AppSettings::autoCheckUpdatesOnStartup() const {
    const QString key = QString::fromLatin1(kUpdateAutoCheckKey);
    if (!settings_.contains(key)) {
        return true;
    }
    // Strict boolean parsing defaulting to true when absent or invalid:
    // only explicit "false" / "0" disable startup update checks.
    const QString raw = settings_.value(key).toString().trimmed().toLower();
    if (raw == QStringLiteral("false") || raw == QStringLiteral("0")) {
        return false;
    }
    return true;
}

void AppSettings::setAutoCheckUpdatesOnStartup(bool enabled) {
    settings_.setValue(QString::fromLatin1(kUpdateAutoCheckKey), enabled);
    settings_.sync();
}

QString AppSettings::skippedUpdateVersion() const {
    const QString key = QString::fromLatin1(kUpdateSkippedVersionKey);
    if (!settings_.contains(key)) {
        return {};
    }
    const std::string normalized =
        normalizeVersionTag(settings_.value(key).toString().toStdString());
    return QString::fromUtf8(normalized.data(), static_cast<qsizetype>(normalized.size()));
}

void AppSettings::setSkippedUpdateVersion(const QString& version) {
    const std::string normalized = normalizeVersionTag(version.toStdString());
    settings_.setValue(
        QString::fromLatin1(kUpdateSkippedVersionKey),
        QString::fromUtf8(normalized.data(), static_cast<qsizetype>(normalized.size())));
    settings_.sync();
}

} // namespace aidiediepaste::core
