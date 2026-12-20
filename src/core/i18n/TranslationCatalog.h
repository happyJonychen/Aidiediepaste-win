#pragma once

#include "core/i18n/AppLanguage.h"

#include <cstddef>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>

namespace aidiediepaste::core {

enum class TextKey : std::size_t {
    // Qt built-in dialog buttons (used by EmbeddedQtTranslator)
    QtButtonOk = 0,
    QtButtonCancel,
    QtButtonApply,
    QtButtonClose,
    QtButtonYes,
    QtButtonNo,
    QtButtonSave,
    QtButtonOpen,

    // Language selector items
    LanguageOptionAuto,
    LanguageOptionEnglish,
    LanguageOptionChinese,

    // Shared action names
    ActionCaptureScreen,
    ActionPinClipboard,
    ActionToggleAllPins,
    ActionHistoryPrev,
    ActionHistoryNext,
    ActionUnknown,

    // Tray menu & startup notifications
    TrayShowAllPins,
    TrayHideAllPins,
    TrayCloseAllPins,
    TrayCloseAllPinsCount,
    TraySettings,
    TrayAbout,
    TrayExit,
    TrayUnavailableMessage,
    TrayConfigFallbackTitle,
    TrayConfigFallbackMessage,
    TrayHotkeyNoticeTitle,

    // Global hotkey & in-capture shortcut validation messages
    HotkeyErrMultiplePrimaryKeys,
    HotkeyErrUnsupportedToken,
    HotkeyErrPrimaryKeyRequired,
    HotkeyErrDuplicate,
    HotkeyErrGlobalConflict,
    HotkeyWarnCaptureFallback,
    HotkeyWarnCaptureBothFailed,
    CaptureShortcutErrInvalidSyntax,
    CaptureShortcutErrWinUnsupported,
    CaptureShortcutErrReservedKey,
    CaptureShortcutErrUnsupportedKey,
    CaptureShortcutErrReservedCombo,
    CaptureShortcutErrDuplicate,
    CaptureReservedCopyToClipboard,
    CaptureReservedCopyAsFile,
    CaptureReservedSaveToFile,
    CaptureReservedPinToScreen,
    CaptureReservedUndo,
    CaptureReservedRedo,
    CaptureReservedOcr,

    // History Pill Badge
    HistoryBadgeIndexed,
    HistoryBadgePlain,
    HistoryBadgeHintPrevOnly,
    HistoryBadgeHintNextOnly,

    // HotkeyInputWidget
    HotkeyInputPlaceholder,
    HotkeyInputPressPrompt,
    HotkeyInputTooltipIdle,
    HotkeyInputTooltipRecording,

    // SettingsDialog
    SettingsWindowTitle,
    SettingsGroupGlobalHotkeys,
    SettingsGroupCaptureShortcuts,
    SettingsGroupGeneral,
    SettingsGroupPortableConfig,
    SettingsLabelCaptureScreen,
    SettingsLabelPinClipboard,
    SettingsLabelTogglePins,
    SettingsLabelHistoryPrev,
    SettingsLabelHistoryNext,
    SettingsLabelLanguage,
    SettingsButtonClear,
    SettingsHintGlobalHotkeys,
    SettingsHintCaptureShortcuts,
    SettingsCheckboxStartup,
    SettingsStartupDifferentPath,
    SettingsStartupDisabledTaskManager,
    SettingsStartupNonStringValue,
    SettingsStartupErrExePath,
    SettingsStartupErrExePathTooLong,
    SettingsStartupErrFormatCommand,
    SettingsStartupErrOpenKey,
    SettingsStartupErrQueryEntry,
    SettingsStartupErrReadEntry,
    SettingsStartupErrSaveEntry,
    SettingsStartupErrRemoveEntry,
    ConfigModePortable,
    ConfigModeFallback,
    SettingsConfigInfoHtml,
    SettingsButtonOpenConfigFolder,
    SettingsButtonResetDefaultHotkeys,
    SettingsStatusAppliedAll,
    SettingsStatusAppliedShortcuts,
    SettingsStatusAppliedCaptureShortcuts,
    SettingsStatusAppliedStartup,
    SettingsStatusAppliedLanguage,

    // AboutDialog
    AboutWindowTitle,
    AboutSummary,
    AboutConfigInfoHtml,
    AboutQtNoticeHtml,
    AboutButtonOpenLicenses,
    AboutLicensesMissingTitle,
    AboutLicensesMissingMessage,

    // CaptureActionBar buttons & tooltips
    ToolBox,
    ToolArrowLine,
    ToolText,
    ToolMosaic,
    ToolUndoName,
    ToolUndoTooltip,
    ToolRedoName,
    ToolRedoTooltip,
    ToolPinName,
    ToolPinTooltip,
    ToolOcrName,
    ToolOcrTooltip,
    ToolSaveName,
    ToolSaveTooltip,
    ToolCopyAsFileName,
    ToolCopyAsFileTooltip,
    ToolCancelName,
    ToolCancelTooltip,
    ToolCopyName,
    ToolCopyTooltip,

    // AnnotationStyleBar & ArrowPresetPopup
    StyleSectionSize,
    StyleSectionFont,
    StyleSectionBlock,
    StyleSectionWidth,
    StyleMosaicBrush,
    StyleMosaicRect,
    StyleMosaicBrushTooltip,
    StyleMosaicRectTooltip,
    PresetSolidArrow,
    PresetDashedArrow,
    PresetSolidLine,
    PresetDashedLine,
    StyleLineStyleTooltip,
    StyleTextFormatTooltip,
    StyleTextFormatActiveTooltip,
    StyleListSeparator,
    FormatBold,
    FormatItalic,
    FormatUnderline,
    FormatStrikethrough,
    StyleFontSizeInputTooltip,
    StyleFontSizePresetsTooltip,
    StyleStrokeWidthTooltip,
    StyleFontSizeTooltip,
    StyleBlockSizeTooltip,
    StyleBrushWidthTooltip,
    ColorRed,
    ColorOrange,
    ColorYellow,
    ColorGreen,
    ColorBlue,
    ColorWhite,
    ColorBlack,

    // Capture / Save / Clipboard / Pin notifications & menus
    NotifyCaptureFailedTitle,
    NotifyCaptureFailedFallback,
    NotifyCropFailed,
    NotifyCropPinFailed,
    NotifyClipboardErrorTitle,
    NotifyCopyAsFileFailedTitle,
    NotifySaveFailedTitle,
    SaveDialogTitle,
    SaveFilterPng,
    SaveFilterJpeg,
    SaveErrEmptyImage,
    SaveErrWriteFailed,
    CopyFileErrEmptyImage,
    CopyFileErrCreateDir,
    CopyFileErrAllocatePath,
    CopyFileErrWritePng,
    ClipboardErrEmptyImage,
    ClipboardErrNormalize,
    ClipboardErrPngEncode,
    ClipboardErrLocked,
    ClipboardErrEmpty,
    ClipboardErrWriteImage,
    ClipboardErrInvalidPath,
    ClipboardErrPathEncoding,
    ClipboardErrAllocBuffer,
    ClipboardErrLockBuffer,
    ClipboardErrWriteFileDrop,
    ClipboardErrNoImage,
    PinClipboardTitle,
    PinMenuCopy,
    PinMenuCopyAsFile,
    PinMenuOcr,
    PinMenuSaveAs,
    PinMenuResetSize,
    PinMenuOpacity,
    PinMenuClose,
    PinHudCopied,
    PinHudCopiedAsFile,
    PinHudOpacity,

    // Offline OCR (RapidOCR + Windows OCR fallback) & external capture OCR panel
    OcrWindowTitle,
    OcrPanelTitle,
    OcrEngineTagRapid,
    OcrEngineTagWindows,
    OcrPanelTooltipRerecognize,
    OcrPanelTooltipClose,
    OcrLanguageLabel,
    OcrLanguageAuto,
    OcrLanguageUnavailableItem,
    OcrTextPlaceholder,
    OcrButtonCopyAll,
    OcrButtonCopyAndClose,
    OcrStatusRecognizing,
    OcrStatusRecognizedCount,
    OcrStatusRecognizedCountShort,
    OcrStatusNoText,
    OcrStatusNoTextShort,
    OcrStatusCopied,
    OcrStatusCopiedShort,
    OcrErrEmptyImage,
    OcrErrNoLanguagePack,
    OcrErrLanguageNotSupported,
    OcrErrInitFailed,
    OcrErrRecognitionFailed,
    OcrErrTimeout,

    Count,
};

struct TranslationEntry {
    TextKey key;
    std::string_view en;
    std::string_view zhCn;
};

[[nodiscard]] constexpr std::size_t textKeyCount() noexcept {
    return static_cast<std::size_t>(TextKey::Count);
}

[[nodiscard]] std::span<const TranslationEntry> allTranslations() noexcept;
[[nodiscard]] std::string_view lookupText(TextKey key, ResolvedLanguage lang) noexcept;

// Single-pass left-to-right `%1`..`%9` formatter (never re-scans substituted argument text,
// so arguments containing `%20` or `%2` are preserved verbatim).
[[nodiscard]] std::string formatText(std::string_view tmpl,
                                     std::initializer_list<std::string_view> args);

} // namespace aidiediepaste::core
