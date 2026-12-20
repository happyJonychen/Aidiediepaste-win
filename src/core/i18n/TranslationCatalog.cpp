#include "core/i18n/TranslationCatalog.h"

#include <array>
#include <vector>

namespace aidiediepaste::core {
namespace {

constexpr std::array<TranslationEntry, textKeyCount()> kCatalog = {{
    // Qt built-in dialog buttons (used by EmbeddedQtTranslator)
    {TextKey::QtButtonOk, "OK", "确定"},
    {TextKey::QtButtonCancel, "Cancel", "取消"},
    {TextKey::QtButtonApply, "Apply", "应用"},
    {TextKey::QtButtonClose, "Close", "关闭"},
    {TextKey::QtButtonYes, "Yes", "是"},
    {TextKey::QtButtonNo, "No", "否"},
    {TextKey::QtButtonSave, "Save", "保存"},
    {TextKey::QtButtonOpen, "Open", "打开"},

    // Language selector items
    {TextKey::LanguageOptionAuto, "Auto (Follow System)", "自动（跟随系统）"},
    {TextKey::LanguageOptionEnglish, "English", "English"},
    {TextKey::LanguageOptionChinese, "简体中文", "简体中文"},

    // Shared action names
    {TextKey::ActionCaptureScreen, "Capture Screen", "区域截图"},
    {TextKey::ActionPinClipboard, "Pin from Clipboard", "剪贴板贴图"},
    {TextKey::ActionToggleAllPins, "Show / Hide All Pins", "显示 / 隐藏所有贴图"},
    {TextKey::ActionHistoryPrev, "Previous History", "上一条历史记录"},
    {TextKey::ActionHistoryNext, "Next History", "下一条历史记录"},
    {TextKey::ActionUnknown, "Unknown Action", "未知操作"},

    // Tray menu & startup notifications
    {TextKey::TrayShowAllPins, "Show All Pins", "显示所有贴图"},
    {TextKey::TrayHideAllPins, "Hide All Pins", "隐藏所有贴图"},
    {TextKey::TrayCloseAllPins, "Close All Pins", "关闭所有贴图"},
    {TextKey::TrayCloseAllPinsCount, "Close All Pins (%1)", "关闭所有贴图 (%1)"},
    {TextKey::TraySettings, "Settings...", "设置..."},
    {TextKey::TrayAbout, "About Aidiediepaste", "关于 Aidiediepaste"},
    {TextKey::TrayExit, "Exit", "退出"},
    {TextKey::TrayUnavailableMessage,
     "System tray is not available on this desktop session.",
     "当前桌面会话不支持系统托盘。"},
    {TextKey::TrayConfigFallbackTitle,
     "Aidiediepaste — Config Fallback Active",
     "Aidiediepaste — 已启用配置回退目录"},
    {TextKey::TrayConfigFallbackMessage,
     "The application folder is read-only. Settings are being stored at:\n%1",
     "程序目录为只读状态，设置已自动保存至：\n%1"},
    {TextKey::TrayHotkeyNoticeTitle,
     "Aidiediepaste — Hotkey Notice",
     "Aidiediepaste — 快捷键提示"},

    // Global hotkey & in-capture shortcut validation messages
    {TextKey::HotkeyErrMultiplePrimaryKeys,
     "Shortcut specifies more than one primary key.",
     "快捷键包含多个主键。"},
    {TextKey::HotkeyErrUnsupportedToken,
     "Unsupported hotkey token: %1",
     "不支持的快捷键按键：%1"},
    {TextKey::HotkeyErrPrimaryKeyRequired,
     "Shortcut must include a primary key (not modifiers only).",
     "快捷键必须包含主键（不能仅包含修饰键）。"},
    {TextKey::HotkeyErrDuplicate,
     "Duplicate hotkey '%1' assigned to both '%2' and '%3'.",
     "快捷键“%1”冲突：已同时分配给“%2”和“%3”。"},
    {TextKey::HotkeyErrGlobalConflict,
     "Global hotkey '%1' is already registered by another application.",
     "全局快捷键“%1”已被其他程序占用。"},
    {TextKey::HotkeyWarnCaptureFallback,
     "Default Capture hotkey %1 is in use; using %2 for this session (settings.ini was not modified).",
     "默认截图快捷键 %1 已被占用；本次运行临时改用 %2（未修改 settings.ini）。"},
    {TextKey::HotkeyWarnCaptureBothFailed,
     "Capture Screen: could not register %1 or %2 (%3).",
     "区域截图：无法注册 %1 或 %2（%3）。"},
    {TextKey::CaptureShortcutErrInvalidSyntax,
     "Invalid shortcut syntax.",
     "快捷键格式无效。"},
    {TextKey::CaptureShortcutErrWinUnsupported,
     "Windows key modifier is not supported for in-capture shortcuts.",
     "截图内快捷键不支持 Win 修饰键。"},
    {TextKey::CaptureShortcutErrReservedKey,
     "'%1' is reserved for capture controls and cannot be assigned.",
     "“%1”已保留给截图操作，无法分配。"},
    {TextKey::CaptureShortcutErrUnsupportedKey,
     "Unsupported capture shortcut key: %1",
     "不支持的截图内快捷键按键：%1"},
    {TextKey::CaptureShortcutErrReservedCombo,
     "%1: '%2' is reserved for %3 during capture.",
     "%1：“%2”在截图时已保留给“%3”。"},
    {TextKey::CaptureShortcutErrDuplicate,
     "Duplicate capture shortcut '%1' assigned to both '%2' and '%3'.",
     "截图内快捷键“%1”冲突：已同时分配给“%2”和“%3”。"},
    {TextKey::CaptureReservedCopyToClipboard, "Copy to Clipboard", "复制到剪贴板"},
    {TextKey::CaptureReservedCopyAsFile, "Copy as File", "复制图像为文件"},
    {TextKey::CaptureReservedSaveToFile, "Save to File", "保存到文件"},
    {TextKey::CaptureReservedPinToScreen, "Pin to Screen", "贴图到屏幕"},
    {TextKey::CaptureReservedUndo, "Undo", "撤销"},
    {TextKey::CaptureReservedRedo, "Redo", "重做"},
    {TextKey::CaptureReservedOcr, "Recognize Text (OCR)", "文字识别 (OCR)"},

    // History Pill Badge
    {TextKey::HistoryBadgeIndexed, "History %1 / %2", "历史 %1 / %2"},
    {TextKey::HistoryBadgePlain, "History", "历史"},
    {TextKey::HistoryBadgeHintPrevOnly, "(Prev: %1)", "(上一条：%1)"},
    {TextKey::HistoryBadgeHintNextOnly, "(Next: %1)", "(下一条：%1)"},

    // HotkeyInputWidget
    {TextKey::HotkeyInputPlaceholder, "Not set", "未设置"},
    {TextKey::HotkeyInputPressPrompt,
     "Press shortcut... (Esc to cancel)",
     "请按下快捷键... (Esc 取消)"},
    {TextKey::HotkeyInputTooltipIdle,
     "Click to record a new shortcut",
     "点击录制新的快捷键"},
    {TextKey::HotkeyInputTooltipRecording,
     "Press a key combination, or press Esc to cancel",
     "请按下组合键，或按 Esc 取消"},

    // SettingsDialog
    {TextKey::SettingsWindowTitle, "Aidiediepaste Settings", "Aidiediepaste 设置"},
    {TextKey::SettingsGroupGlobalHotkeys, "Global Hotkeys", "全局快捷键"},
    {TextKey::SettingsGroupCaptureShortcuts,
     "Capture Shortcuts (In-Capture Only)",
     "截图内快捷键（仅截图时生效）"},
    {TextKey::SettingsGroupGeneral, "General", "常规"},
    {TextKey::SettingsGroupPortableConfig, "Portable Configuration", "便携配置"},
    {TextKey::SettingsLabelCaptureScreen, "Capture Screen:", "区域截图："},
    {TextKey::SettingsLabelPinClipboard, "Pin from Clipboard:", "剪贴板贴图："},
    {TextKey::SettingsLabelTogglePins, "Show / Hide All Pins:", "显示 / 隐藏所有贴图："},
    {TextKey::SettingsLabelHistoryPrev, "Previous History:", "上一条历史记录："},
    {TextKey::SettingsLabelHistoryNext, "Next History:", "下一条历史记录："},
    {TextKey::SettingsLabelLanguage, "Language:", "界面语言："},
    {TextKey::SettingsButtonClear, "Clear", "清除"},
    {TextKey::SettingsHintGlobalHotkeys,
     "Click a field to record a shortcut (e.g. F1, F3, Shift+F3, Ctrl+Shift+A, PrintScreen). "
     "Press Esc to cancel recording, or Backspace / Clear to unbind.",
     "点击输入框以录制快捷键（如 F1、F3、Shift+F3、Ctrl+Shift+A、PrintScreen）。"
     "按 Esc 取消录制，按 Backspace 或点击“清除”解绑。"},
    {TextKey::SettingsHintCaptureShortcuts,
     "Active only during screen capture (never registered system-wide). Default: , and . "
     "(supports punctuation, arrows, F1-F24, and Ctrl/Alt/Shift combos).",
     "仅在截图过程中生效（不会注册为系统全局快捷键）。默认：, 和 . "
     "（支持标点、方向键、F1-F24 及 Ctrl/Alt/Shift 组合）。"},
    {TextKey::SettingsCheckboxStartup,
     "Launch Aidiediepaste at Windows startup (current user)",
     "开机自动启动 Aidiediepaste（仅当前用户）"},
    {TextKey::SettingsStartupDifferentPath,
     "Startup currently points to a different location:\n%1\n"
     "Check the box above and click Apply to update it to this folder.",
     "当前开机启动项指向其他路径：\n%1\n"
     "勾选上方选项并点击“应用”即可更新为当前程序目录。"},
    {TextKey::SettingsStartupDisabledTaskManager,
     "Note: Currently disabled in Windows Task Manager → Startup apps.",
     "提示：当前在 Windows 任务管理器 → 启动应用 中已被禁用。"},
    {TextKey::SettingsStartupNonStringValue,
     "(non-string registry value)",
     "（非字符串注册表值）"},
    {TextKey::SettingsStartupErrExePath,
     "Could not determine current executable path: %1",
     "无法获取当前程序路径：%1"},
    {TextKey::SettingsStartupErrExePathTooLong,
     "Current executable path exceeds maximum supported length.",
     "当前程序路径超出系统支持的最大长度。"},
    {TextKey::SettingsStartupErrFormatCommand,
     "Could not format startup command for the current executable.",
     "无法为当前程序生成启动命令。"},
    {TextKey::SettingsStartupErrOpenKey,
     "Could not open Windows startup registry key: %1",
     "无法打开 Windows 开机启动注册表项：%1"},
    {TextKey::SettingsStartupErrQueryEntry,
     "Could not query Windows startup entry: %1",
     "无法查询 Windows 开机启动项：%1"},
    {TextKey::SettingsStartupErrReadEntry,
     "Could not read Windows startup entry: %1",
     "无法读取 Windows 开机启动项：%1"},
    {TextKey::SettingsStartupErrSaveEntry,
     "Could not save Windows startup entry: %1",
     "无法保存 Windows 开机启动项：%1"},
    {TextKey::SettingsStartupErrRemoveEntry,
     "Could not remove Windows startup entry: %1",
     "无法移除 Windows 开机启动项：%1"},
    {TextKey::ConfigModePortable,
     "Portable (Application Folder)",
     "便携模式（程序目录）"},
    {TextKey::ConfigModeFallback,
     "Fallback (Read-Only App Folder)",
     "回退模式（程序目录只读）"},
    {TextKey::SettingsConfigInfoHtml,
     "<b>Storage Mode:</b> %1<br><b>Settings File:</b> <code>%2</code>",
     "<b>存储模式：</b>%1<br><b>配置文件：</b><code>%2</code>"},
    {TextKey::SettingsButtonOpenConfigFolder, "Open Config Folder", "打开配置目录"},
    {TextKey::SettingsButtonResetDefaultHotkeys, "Reset Default Hotkeys", "恢复默认快捷键"},
    {TextKey::SettingsStatusAppliedAll,
     "Settings applied and saved to settings.ini.",
     "设置已应用并保存至 settings.ini。"},
    {TextKey::SettingsStatusAppliedShortcuts,
     "Shortcuts applied and saved to settings.ini.",
     "快捷键已应用并保存至 settings.ini。"},
    {TextKey::SettingsStatusAppliedCaptureShortcuts,
     "Capture shortcuts applied and saved to settings.ini.",
     "截图内快捷键已应用并保存至 settings.ini。"},
    {TextKey::SettingsStatusAppliedStartup,
     "Windows startup setting updated.",
     "Windows 开机启动设置已更新。"},
    {TextKey::SettingsStatusAppliedLanguage,
     "Language setting applied and saved to settings.ini.",
     "界面语言已切换并保存至 settings.ini。"},

    // AboutDialog
    {TextKey::AboutWindowTitle, "About Aidiediepaste", "关于 Aidiediepaste"},
    {TextKey::AboutSummary,
     "Fast, lightweight, zero-install portable screenshot and screen-pinning utility for Windows.\n"
     "Licensed under the Apache License, Version 2.0.",
     "轻量、高速、免安装便携的 Windows 截图与贴图工具。\n"
     "基于 Apache License 2.0 开源协议发布。"},
    {TextKey::AboutConfigInfoHtml,
     "<b>Configuration Mode:</b> %1<br><b>Settings File:</b> <code>%2</code>",
     "<b>配置模式：</b>%1<br><b>配置文件：</b><code>%2</code>"},
    {TextKey::AboutQtNoticeHtml,
     "<b>Qt LGPLv3 Notice</b><br>"
     "Aidiediepaste dynamically links Qt %1 (Qt Core, Qt Gui, Qt Widgets, and "
     "audited Windows platform/style plugins) under the <b>GNU Lesser General "
     "Public License v3 (LGPLv3)</b>.<br><br>"
     "You may replace the bundled Qt shared libraries with interface-compatible "
     "modified versions. Full license texts (LGPLv3, GPLv3, and bundled third-party "
     "notices) are provided in <code>THIRD_PARTY_LICENSES/</code>.<br><br>"
     "Corresponding Qt source code: <a href=\"%2\">%2</a>",
     "<b>Qt LGPLv3 开源声明</b><br>"
     "Aidiediepaste 依据 <b>GNU 宽通用公共许可证第 3 版 (LGPLv3)</b> 动态链接 Qt %1"
     "（Qt Core、Qt Gui、Qt Widgets 及经审计的 Windows 平台/样式插件）。<br><br>"
     "您可以将随附的 Qt 动态链接库替换为接口兼容的修改版本。完整许可证文本"
     "（LGPLv3、GPLv3 及第三方声明）位于 <code>THIRD_PARTY_LICENSES/</code> 目录中。<br><br>"
     "对应 Qt 源码地址：<a href=\"%2\">%2</a>"},
    {TextKey::AboutButtonOpenLicenses, "Open Licenses Folder", "打开许可证目录"},
    {TextKey::AboutLicensesMissingTitle, "Third-Party Licenses", "第三方开源许可证"},
    {TextKey::AboutLicensesMissingMessage,
     "The bundled THIRD_PARTY_LICENSES folder was not found next to the executable.\n\n"
     "If you are running directly from a local CMake build directory, run "
     "scripts/package-portable.ps1 to generate the portable release bundle containing "
     "LICENSE and THIRD_PARTY_LICENSES/.",
     "在程序所在目录未找到 THIRD_PARTY_LICENSES 文件夹。\n\n"
     "如果您正从本地 CMake 构建目录直接运行，请执行 scripts/package-portable.ps1 "
     "生成包含 LICENSE 与 THIRD_PARTY_LICENSES/ 的便携发布包。"},

    // CaptureActionBar buttons & tooltips
    {TextKey::ToolBox, "Box", "矩形框"},
    {TextKey::ToolArrowLine, "Arrow / Line", "箭头 / 直线"},
    {TextKey::ToolText, "Text", "文字"},
    {TextKey::ToolMosaic, "Mosaic", "马赛克"},
    {TextKey::ToolUndoName, "Undo", "撤销"},
    {TextKey::ToolUndoTooltip, "Undo (Ctrl+Z)", "撤销 (Ctrl+Z)"},
    {TextKey::ToolRedoName, "Redo", "重做"},
    {TextKey::ToolRedoTooltip, "Redo (Ctrl+Y)", "重做 (Ctrl+Y)"},
    {TextKey::ToolPinName, "Pin to Screen", "贴图到屏幕"},
    {TextKey::ToolPinTooltip, "Pin to Screen (Ctrl+T)", "贴图到屏幕 (Ctrl+T)"},
    {TextKey::ToolOcrName, "Recognize Text", "文字识别"},
    {TextKey::ToolOcrTooltip, "Recognize Text (Ctrl+O)", "文字识别 (Ctrl+O)"},
    {TextKey::ToolSaveName, "Save to File", "保存到文件"},
    {TextKey::ToolSaveTooltip, "Save to File (Ctrl+S)", "保存到文件 (Ctrl+S)"},
    {TextKey::ToolCopyAsFileName, "Copy as File", "复制图像为文件"},
    {TextKey::ToolCopyAsFileTooltip, "Copy as File (Ctrl+Shift+C)", "复制图像为文件 (Ctrl+Shift+C)"},
    {TextKey::ToolCancelName, "Cancel Capture", "取消截图"},
    {TextKey::ToolCancelTooltip, "Cancel Capture (Esc)", "取消截图 (Esc)"},
    {TextKey::ToolCopyName, "Copy to Clipboard", "复制到剪贴板"},
    {TextKey::ToolCopyTooltip,
     "Copy to Clipboard (Ctrl+C / Enter)",
     "复制到剪贴板 (Ctrl+C / Enter)"},

    // AnnotationStyleBar & ArrowPresetPopup
    {TextKey::StyleSectionSize, "Size", "粗细"},
    {TextKey::StyleSectionFont, "Font", "字号"},
    {TextKey::StyleSectionBlock, "Block", "块大小"},
    {TextKey::StyleSectionWidth, "Width", "画笔"},
    {TextKey::StyleMosaicBrush, "Brush", "涂抹"},
    {TextKey::StyleMosaicRect, "Rect", "矩形"},
    {TextKey::StyleMosaicBrushTooltip, "Mosaic Brush", "马赛克画笔"},
    {TextKey::StyleMosaicRectTooltip, "Mosaic Rectangle", "矩形马赛克"},
    {TextKey::PresetSolidArrow, "Solid Arrow", "实线箭头"},
    {TextKey::PresetDashedArrow, "Dashed Arrow", "虚线箭头"},
    {TextKey::PresetSolidLine, "Solid Line", "实线"},
    {TextKey::PresetDashedLine, "Dashed Line", "虚线"},
    {TextKey::StyleLineStyleTooltip, "Line Style: %1", "线条样式：%1"},
    {TextKey::StyleTextFormatTooltip, "Text Format", "文字格式"},
    {TextKey::StyleTextFormatActiveTooltip, "Text Format: %1", "文字格式：%1"},
    {TextKey::StyleListSeparator, ", ", "、"},
    {TextKey::FormatBold, "Bold", "粗体"},
    {TextKey::FormatItalic, "Italic", "斜体"},
    {TextKey::FormatUnderline, "Underline", "下划线"},
    {TextKey::FormatStrikethrough, "Strikethrough", "删除线"},
    {TextKey::StyleFontSizeInputTooltip,
     "Font Size (%1-%2 px, click to type)",
     "字号（%1-%2 px，点击可自定义输入）"},
    {TextKey::StyleFontSizePresetsTooltip, "Preset Font Sizes", "预设字号"},
    {TextKey::StyleStrokeWidthTooltip, "Stroke Width: %1 px", "线宽：%1 px"},
    {TextKey::StyleFontSizeTooltip, "Font Size: %1 px", "字号：%1 px"},
    {TextKey::StyleBlockSizeTooltip, "Block Size: %1 px", "块大小：%1 px"},
    {TextKey::StyleBrushWidthTooltip, "Brush Width: %1 px", "画笔宽度：%1 px"},
    {TextKey::ColorRed, "Red", "红色"},
    {TextKey::ColorOrange, "Orange", "橙色"},
    {TextKey::ColorYellow, "Yellow", "黄色"},
    {TextKey::ColorGreen, "Green", "绿色"},
    {TextKey::ColorBlue, "Blue", "蓝色"},
    {TextKey::ColorWhite, "White", "白色"},
    {TextKey::ColorBlack, "Black", "黑色"},

    // Capture / Save / Clipboard / Pin notifications & menus
    {TextKey::NotifyCaptureFailedTitle,
     "Aidiediepaste — Capture Failed",
     "Aidiediepaste — 截图失败"},
    {TextKey::NotifyCaptureFailedFallback,
     "Unable to capture display monitors.",
     "无法捕获显示器画面。"},
    {TextKey::NotifyCropFailed,
     "Failed to crop selected region.",
     "裁剪所选区域失败。"},
    {TextKey::NotifyCropPinFailed,
     "Failed to crop selected region for pinning.",
     "裁剪贴图区域失败。"},
    {TextKey::NotifyClipboardErrorTitle,
     "Aidiediepaste — Clipboard Error",
     "Aidiediepaste — 剪贴板错误"},
    {TextKey::NotifyCopyAsFileFailedTitle,
     "Aidiediepaste — Copy as File Failed",
     "Aidiediepaste — 复制为文件失败"},
    {TextKey::NotifySaveFailedTitle,
     "Aidiediepaste — Save Failed",
     "Aidiediepaste — 保存失败"},
    {TextKey::SaveDialogTitle, "Save Screenshot", "保存截图"},
    {TextKey::SaveFilterPng, "PNG Image (*.png)", "PNG 图像 (*.png)"},
    {TextKey::SaveFilterJpeg, "JPEG Image (*.jpg *.jpeg)", "JPEG 图像 (*.jpg *.jpeg)"},
    {TextKey::SaveErrEmptyImage, "Cannot save an empty image.", "无法保存空图像。"},
    {TextKey::SaveErrWriteFailed,
     "Could not save image to:\n%1",
     "无法保存图像到：\n%1"},
    {TextKey::CopyFileErrEmptyImage,
     "Cannot copy an empty image as a file.",
     "无法将空图像复制为文件。"},
    {TextKey::CopyFileErrCreateDir,
     "Could not create temporary clipboard folder:\n%1",
     "无法创建临时剪贴板目录：\n%1"},
    {TextKey::CopyFileErrAllocatePath,
     "Could not allocate a unique temporary PNG file in:\n%1",
     "无法在以下目录分配临时 PNG 文件：\n%1"},
    {TextKey::CopyFileErrWritePng,
     "Failed to write temporary PNG file:\n%1",
     "写入临时 PNG 文件失败：\n%1"},
    {TextKey::ClipboardErrEmptyImage,
     "Cannot copy empty image to clipboard.",
     "无法将空图像复制到剪贴板。"},
    {TextKey::ClipboardErrNormalize,
     "Failed to normalize image format for clipboard.",
     "剪贴板图像格式转换失败。"},
    {TextKey::ClipboardErrPngEncode,
     "Failed to encode PNG payload for clipboard.",
     "剪贴板 PNG 数据编码失败。"},
    {TextKey::ClipboardErrLocked,
     "Unable to open the Windows clipboard (locked by another app).",
     "无法打开 Windows 剪贴板（可能正被其他程序占用）。"},
    {TextKey::ClipboardErrEmpty,
     "Failed to clear existing Windows clipboard data.",
     "清空 Windows 剪贴板数据失败。"},
    {TextKey::ClipboardErrWriteImage,
     "Failed to write PNG, CF_DIBV5, and CF_DIB formats to clipboard.",
     "向剪贴板写入图像数据失败。"},
    {TextKey::ClipboardErrInvalidPath,
     "Cannot copy an empty or invalid file path to clipboard.",
     "无法将空路径或无效文件路径复制到剪贴板。"},
    {TextKey::ClipboardErrPathEncoding,
     "Failed to convert staged file path to UTF-16.",
     "文件路径 UTF-16 编码转换失败。"},
    {TextKey::ClipboardErrAllocBuffer,
     "Failed to allocate CF_HDROP clipboard buffer.",
     "分配剪贴板文件缓冲区失败。"},
    {TextKey::ClipboardErrLockBuffer,
     "Failed to lock CF_HDROP clipboard buffer.",
     "锁定剪贴板文件缓冲区失败。"},
    {TextKey::ClipboardErrWriteFileDrop,
     "Failed to write CF_HDROP file path to clipboard.",
     "向剪贴板写入文件路径失败。"},
    {TextKey::ClipboardErrNoImage,
     "No image found in the clipboard.",
     "剪贴板中未找到图像。"},
    {TextKey::PinClipboardTitle,
     "Aidiediepaste — Pin from Clipboard",
     "Aidiediepaste — 剪贴板贴图"},
    {TextKey::PinMenuCopy, "Copy (Ctrl+C)", "复制 (Ctrl+C)"},
    {TextKey::PinMenuCopyAsFile, "Copy as File (Ctrl+Shift+C)", "复制图像为文件 (Ctrl+Shift+C)"},
    {TextKey::PinMenuOcr, "Recognize Text (Ctrl+O)", "文字识别 (Ctrl+O)"},
    {TextKey::PinMenuSaveAs, "Save As... (Ctrl+S)", "另存为... (Ctrl+S)"},
    {TextKey::PinMenuResetSize, "Reset Size (100%)", "重置大小 (100%)"},
    {TextKey::PinMenuOpacity, "Opacity", "不透明度"},
    {TextKey::PinMenuClose, "Close (Esc)", "关闭 (Esc)"},
    {TextKey::PinHudCopied, "Copied", "已复制"},
    {TextKey::PinHudCopiedAsFile, "Copied as File", "已复制为文件"},
    {TextKey::PinHudOpacity, "Opacity %1%", "不透明度 %1%"},

    // Offline OCR (RapidOCR + Windows OCR fallback) & external capture OCR panel
    {TextKey::OcrWindowTitle, "Recognize Text (OCR)", "文字识别 (OCR)"},
    {TextKey::OcrPanelTitle, "OCR Result", "文字识别结果"},
    {TextKey::OcrEngineTagRapid, "PP-OCRv4", "PP-OCRv4"},
    {TextKey::OcrEngineTagWindows, "WinOCR", "WinOCR"},
    {TextKey::OcrPanelTooltipRerecognize, "Re-recognize", "重新识别"},
    {TextKey::OcrPanelTooltipClose, "Close OCR panel (Esc)", "关闭识别面板 (Esc)"},
    {TextKey::OcrLanguageLabel, "OCR Language:", "识别语言："},
    {TextKey::OcrLanguageAuto, "Auto (Built-in / System)", "自动（内置 / 系统）"},
    {TextKey::OcrLanguageUnavailableItem, "%1 (Not installed)", "%1（未安装）"},
    {TextKey::OcrTextPlaceholder,
     "Recognized text will appear here...",
     "识别出的文字将显示在此处..."},
    {TextKey::OcrButtonCopyAll, "Copy All", "复制全部"},
    {TextKey::OcrButtonCopyAndClose, "Copy & Close", "复制并关闭"},
    {TextKey::OcrStatusRecognizing, "Recognizing text...", "正在识别文字..."},
    {TextKey::OcrStatusRecognizedCount, "Recognized %1 characters", "已识别 %1 个字符"},
    {TextKey::OcrStatusRecognizedCountShort, "%1 chars", "%1 字"},
    {TextKey::OcrStatusNoText,
     "No text detected in the selected region.",
     "所选区域未识别到文字。"},
    {TextKey::OcrStatusNoTextShort, "No text detected", "未识别到文字"},
    {TextKey::OcrStatusCopied,
     "Copied all text to clipboard.",
     "已复制全部文字到剪贴板。"},
    {TextKey::OcrStatusCopiedShort, "Copied", "已复制"},
    {TextKey::OcrErrEmptyImage,
     "Cannot recognize text from an empty image.",
     "无法对空图像执行文字识别。"},
    {TextKey::OcrErrNoLanguagePack,
     "No offline OCR model or Windows OCR language pack is available. Install a language pack with "
     "Optical Character Recognition in Windows Settings → Time & language → Language & region.",
     "未找到离线 OCR 模型或 Windows 文字识别语言包。请前往 Windows 设置 → 时间和语言 → 语言和区域，"
     "安装包含光学字符识别功能的语言包。"},
    {TextKey::OcrErrLanguageNotSupported,
     "OCR language '%1' is not installed on this PC. Choose another language above or switch to Auto.",
     "当前电脑未安装 OCR 语言包“%1”。请在上方选择其他已安装语言或切换为“自动（内置 / 系统）”。"},
    {TextKey::OcrErrInitFailed,
     "Failed to initialize offline OCR engine.",
     "初始化离线文字识别引擎失败。"},
    {TextKey::OcrErrRecognitionFailed,
     "Offline OCR recognition failed.",
     "离线文字识别执行失败。"},
    {TextKey::OcrErrTimeout,
     "Text recognition timed out. Try a smaller region.",
     "文字识别超时，请尝试选择更小的区域。"},
}};

} // namespace

std::span<const TranslationEntry> allTranslations() noexcept {
    return kCatalog;
}

std::string_view lookupText(TextKey key, ResolvedLanguage lang) noexcept {
    const std::size_t idx = static_cast<std::size_t>(key);
    if (idx < kCatalog.size() && kCatalog[idx].key == key) {
        return lang == ResolvedLanguage::SimplifiedChinese ? kCatalog[idx].zhCn : kCatalog[idx].en;
    }
    for (const auto& entry : kCatalog) {
        if (entry.key == key) {
            return lang == ResolvedLanguage::SimplifiedChinese ? entry.zhCn : entry.en;
        }
    }
    return {};
}

std::string formatText(std::string_view tmpl, std::initializer_list<std::string_view> args) {
    const std::vector<std::string_view> argList(args);
    std::string out;
    out.reserve(tmpl.size() + 32U);

    // Single-pass left-to-right scan: substituted argument text is never re-scanned,
    // so arguments containing e.g. `%20` or `%2` are preserved verbatim.
    for (std::size_t i = 0; i < tmpl.size(); ++i) {
        if (tmpl[i] == '%' && i + 1U < tmpl.size() && tmpl[i + 1U] >= '1' && tmpl[i + 1U] <= '9') {
            const std::size_t argIndex = static_cast<std::size_t>(tmpl[i + 1U] - '1');
            if (argIndex < argList.size()) {
                out.append(argList[argIndex]);
                ++i;
                continue;
            }
        }
        out.push_back(tmpl[i]);
    }
    return out;
}

} // namespace aidiediepaste::core
