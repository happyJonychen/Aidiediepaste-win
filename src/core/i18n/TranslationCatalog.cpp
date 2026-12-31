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
    {TextKey::ActionDelayedCapture, "Delayed Capture", "延迟截图"},
    {TextKey::ActionPinClipboard, "Pin from Clipboard", "剪贴板贴图"},
    {TextKey::ActionToggleAllPins, "Show / Hide All Pins", "显示 / 隐藏所有贴图"},
    {TextKey::ActionHistoryPrev, "Previous History", "上一条历史记录"},
    {TextKey::ActionHistoryNext, "Next History", "下一条历史记录"},
    {TextKey::ActionUnknown, "Unknown Action", "未知操作"},

    // Tray menu & startup notifications
    {TextKey::TrayTooltipFormat,
     "Aidiediepaste\nCapture: %1\nPin: %2",
     "Aidiediepaste\n截屏：%1\n贴图：%2"},
    {TextKey::TrayDelayedCapture, "Delayed Capture", "延迟截图"},
    {TextKey::TrayDelayedSeconds, "%1 seconds", "%1 秒"},
    {TextKey::TrayDelayedDefaultSeconds, "Default (%1 s)", "默认 (%1 秒)"},
    {TextKey::TrayCancelDelayedCapture,
     "Cancel Delayed Capture (%1 s)",
     "取消延迟截图 (%1 秒)"},
    {TextKey::TrayColorPicker, "Color Picker", "取色器"},
    {TextKey::TrayShowAllPins, "Show All Pins", "显示所有贴图"},
    {TextKey::TrayHideAllPins, "Hide All Pins", "隐藏所有贴图"},
    {TextKey::TrayCloseAllPins, "Close All Pins", "关闭所有贴图"},
    {TextKey::TrayCloseAllPinsCount, "Close All Pins (%1)", "关闭所有贴图 (%1)"},
    {TextKey::TraySettings, "Settings...", "设置..."},
    {TextKey::TrayUserGuide, "User Guide...", "使用指南..."},
    {TextKey::TrayCheckForUpdates, "Check for Updates...", "检查更新..."},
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
    {TextKey::CaptureReservedScrollCapture, "Scrolling Capture", "滚动截屏"},
    {TextKey::CaptureReservedColorPicker, "Color Picker", "取色器"},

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
    {TextKey::SettingsLabelDelayedCapture, "Delayed Capture:", "延迟截图："},
    {TextKey::SettingsLabelPinClipboard, "Pin from Clipboard:", "剪贴板贴图："},
    {TextKey::SettingsLabelTogglePins, "Show / Hide All Pins:", "显示 / 隐藏所有贴图："},
    {TextKey::SettingsLabelHistoryPrev, "Previous History:", "上一条历史记录："},
    {TextKey::SettingsLabelHistoryNext, "Next History:", "下一条历史记录："},
    {TextKey::SettingsLabelLanguage, "Language:", "界面语言："},
    {TextKey::SettingsLabelCaptureDelay, "Default Capture Delay:", "默认截屏延迟："},
    {TextKey::SettingsDelaySuffix, " s", " 秒"},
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
    {TextKey::SettingsCheckboxAutoUpdate,
     "Automatically check for updates on startup",
     "启动时自动检查更新"},
    {TextKey::SettingsButtonCheckNow, "Check Now", "立即检查"},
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
    {TextKey::SettingsButtonResetDefaultHotkeys, "Reset Defaults", "恢复默认设置"},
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
    {TextKey::SettingsStatusAppliedDelay,
     "Default capture delay saved to settings.ini.",
     "默认截屏延迟已保存至 settings.ini。"},
    {TextKey::SettingsStatusAppliedUpdate,
     "Update check preference saved to settings.ini.",
     "自动检查更新设置已保存至 settings.ini。"},
    {TextKey::SettingsTabGeneralHotkeys, "General && Hotkeys", "常规与快捷键"},
    {TextKey::SettingsTabTranslation, "Translation", "翻译"},
    {TextKey::SettingsStatusAppliedTranslation,
     "Translation settings saved (secrets encrypted via Windows DPAPI).",
     "翻译设置已保存（密钥已通过 Windows DPAPI 加密存储）。"},

    // Translation Providers, Presets, Target Languages & Settings UI
    {TextKey::TranslationProviderOpenAi, "OpenAI-Compatible", "OpenAI 兼容接口"},
    {TextKey::TranslationProviderYoudao, "Youdao AI Cloud", "有道智云翻译"},
    {TextKey::TranslationProviderBaidu, "Baidu Translate", "百度翻译开放平台"},
    {TextKey::TranslationProviderDeepL, "DeepL API", "DeepL API"},
    {TextKey::TranslationPresetDeepSeek, "DeepSeek", "DeepSeek"},
    {TextKey::TranslationPresetQwen, "Qwen (DashScope)", "通义千问 (DashScope)"},
    {TextKey::TranslationPresetZhipuGlm, "Zhipu GLM", "智谱 GLM"},
    {TextKey::TranslationPresetOpenAi, "OpenAI", "OpenAI"},
    {TextKey::TranslationPresetOllamaLocal, "Ollama (Local)", "Ollama（本地）"},
    {TextKey::TranslationPresetLmStudioLocal, "LM Studio (Local)", "LM Studio（本地）"},
    {TextKey::TranslationPresetCustom, "Custom", "自定义"},
    {TextKey::TranslationTargetAutoZhEn, "Auto (ZH ↔ EN)", "自动（中 ↔ 英）"},
    {TextKey::TranslationTargetZhCn, "Simplified Chinese", "简体中文"},
    {TextKey::TranslationTargetEn, "English", "英文"},
    {TextKey::TranslationTargetJa, "Japanese", "日文"},
    {TextKey::TranslationTargetKo, "Korean", "韩文"},
    {TextKey::TranslationTargetFr, "French", "法文"},
    {TextKey::TranslationTargetDe, "German", "德文"},
    {TextKey::SettingsGroupTranslationEngine, "Translation Engine", "翻译引擎"},
    {TextKey::SettingsGroupTranslationCredentials, "Provider Settings", "服务商配置"},
    {TextKey::SettingsLabelTranslationProvider, "Provider:", "翻译服务商："},
    {TextKey::SettingsLabelTranslationTargetLang, "Default Target Language:", "默认目标语言："},
    {TextKey::SettingsLabelOpenAiPreset, "Quick Preset:", "快捷预设："},
    {TextKey::SettingsLabelOpenAiBaseUrl, "Base URL:", "接口地址 (Base URL)："},
    {TextKey::SettingsLabelOpenAiApiKey, "API Key:", "API 密钥："},
    {TextKey::SettingsLabelOpenAiModel, "Model:", "模型名称："},
    {TextKey::SettingsPlaceholderApiKeyRequired, "Enter API key...", "输入 API 密钥..."},
    {TextKey::SettingsPlaceholderApiKeyOptional,
     "Optional for local endpoints",
     "本地接口可留空"},
    {TextKey::SettingsPlaceholderModel,
     "Enter or refresh model name...",
     "输入或点击刷新获取模型..."},
    {TextKey::SettingsButtonShowSecret, "Show", "显示"},
    {TextKey::SettingsButtonHideSecret, "Hide", "隐藏"},
    {TextKey::SettingsButtonRefreshModels, "Refresh Models", "刷新模型"},
    {TextKey::SettingsButtonRefreshingModels, "Refreshing...", "刷新中..."},
    {TextKey::SettingsLabelYoudaoAppKey, "App Key:", "应用 ID (App Key)："},
    {TextKey::SettingsLabelYoudaoAppSecret, "App Secret:", "应用密钥 (App Secret)："},
    {TextKey::SettingsLabelBaiduAppId, "App ID:", "应用 ID (App ID)："},
    {TextKey::SettingsLabelBaiduSecretKey, "Secret Key:", "密钥 (Secret Key)："},
    {TextKey::SettingsLabelDeepLAuthKey, "Auth Key:", "认证密钥 (Auth Key)："},
    {TextKey::SettingsHintDeepL,
     "Keys ending in ':fx' automatically use DeepL API Free; other keys use DeepL API Pro.",
     "以“:fx”结尾的密钥自动使用 DeepL Free 接口，其余自动使用 DeepL Pro 接口。"},
    {TextKey::SettingsButtonTestConnection, "Test Connection", "测试连接"},
    {TextKey::SettingsButtonTestingConnection, "Testing...", "测试中..."},
    {TextKey::SettingsDpapiSecurityNote,
     "API keys and secrets are encrypted with Windows DPAPI (current user only) before saving to "
     "config/settings.ini. Remote endpoints require HTTPS; HTTP is allowed only for local loopback "
     "(127.0.0.1 / localhost).",
     "API 密钥与秘钥在写入 config/settings.ini 前会使用 Windows DPAPI（仅限当前用户）加密。"
     "远程接口强制使用 HTTPS，仅本机回环地址（127.0.0.1 / localhost）允许使用 HTTP。"},
    {TextKey::SettingsTranslationModelsLoaded,
     "Loaded %1 model(s) from endpoint.",
     "已从接口获取 %1 个模型。"},
    {TextKey::SettingsTranslationModelsEmpty,
     "Endpoint responded, but no models were returned.",
     "接口已响应，但未返回可用模型列表。"},
    {TextKey::SettingsTranslationTestSuccess,
     "Connection OK: \"Hello\" → \"%1\"",
     "连接成功：“Hello” → “%1”"},
    {TextKey::SettingsTranslationErrInvalidUrl,
     "Invalid Base URL. Use https:// for remote endpoints (http:// is allowed only for "
     "127.0.0.1, localhost, or [::1]).",
     "无效的接口地址。远程服务必须使用 https://（仅 127.0.0.1、localhost 或 [::1] 允许使用 http://）。"},

    // Form A Sidebar Translation UI & Errors
    {TextKey::TranslationTargetLabel, "Target:", "目标："},
    {TextKey::TranslationButtonTranslate, "Translate", "翻译"},
    {TextKey::TranslationButtonTranslating, "Translating...", "翻译中..."},
    {TextKey::TranslationButtonCopy, "Copy Translation", "复制译文"},
    {TextKey::TranslationButtonSettings, "Translation Settings...", "翻译设置..."},
    {TextKey::TranslationPaneTitle, "Translation (%1)", "译文（%1）"},
    {TextKey::TranslationPaneTitlePlain, "Translation", "译文"},
    {TextKey::TranslationPlaceholder,
     "Translated text will appear here...",
     "翻译结果将显示在此处..."},
    {TextKey::TranslationStatusTranslating, "Translating...", "正在翻译..."},
    {TextKey::TranslationStatusDone, "Translated to %1", "已翻译为%1"},
    {TextKey::TranslationStatusCopied,
     "Copied translation to clipboard.",
     "已复制译文到剪贴板。"},
    {TextKey::TranslationStatusCopiedShort, "Translation copied", "已复制译文"},
    {TextKey::TranslationErrNotConfiguredCapture,
     "Translation engine not configured. Open Tray → Settings → Translation to add an API key or "
     "local endpoint.",
     "尚未配置翻译引擎。请打开系统托盘 → 设置 → 翻译，填写 API 密钥或本地模型接口。"},
    {TextKey::TranslationErrNotConfiguredDialog,
     "Translation engine not configured. Click \"Translation Settings...\" to configure an API key "
     "or local endpoint.",
     "尚未配置翻译引擎。点击“翻译设置...”配置 API 密钥或本地模型接口。"},
    {TextKey::TranslationErrEmptyText,
     "No source text available to translate.",
     "没有可供翻译的文本。"},
    {TextKey::TranslationErrInvalidUrl,
     "Disallowed or invalid translation endpoint URL (remote hosts require HTTPS).",
     "翻译接口地址无效或不受允许（远程服务必须使用 HTTPS）。"},
    {TextKey::TranslationErrNetwork,
     "Could not connect to the translation service. Check your network, proxy, or local server.",
     "无法连接到翻译服务，请检查网络连接、代理设置或本地服务状态。"},
    {TextKey::TranslationErrTimeout,
     "Translation request timed out. Please try again.",
     "翻译请求超时，请稍后重试。"},
    {TextKey::TranslationErrAuth,
     "Authentication failed. Verify your API key or credentials in Settings → Translation.",
     "鉴权失败，请在“设置 → 翻译”中检查 API 密钥或应用凭证。"},
    {TextKey::TranslationErrRateLimited,
     "Translation rate limit or quota exceeded. Please try again later.",
     "已触发翻译频率限制或配额不足，请稍后重试。"},
    {TextKey::TranslationErrHttp,
     "Translation service returned HTTP %1.",
     "翻译服务返回异常 HTTP 状态码（%1）。"},
    {TextKey::TranslationErrParse,
     "Could not parse the translation response.",
     "无法解析翻译服务返回的数据。"},
    {TextKey::TranslationErrProvider,
     "Translation failed: %1",
     "翻译失败：%1"},
    {TextKey::TranslationErrProviderGeneric,
     "Translation request failed.",
     "翻译请求失败。"},

    // Form B In-Image Overlay Translation UI
    {TextKey::TranslationButtonOverlay, "Overlay", "覆盖原图"},
    {TextKey::TranslationButtonOverlayTooltip,
     "Translate and overlay directly onto the image",
     "直接将译文覆盖绘制到原图对应位置"},
    {TextKey::TranslationOverlayPaneTitle, "Translated Image (%1)", "译图预览（%1）"},
    {TextKey::TranslationOverlayPaneTitlePlain, "Translated Image", "译图预览"},
    {TextKey::TranslationButtonCopyImage, "Copy Image", "复制译图"},
    {TextKey::TranslationButtonSaveImage, "Save Image...", "保存译图..."},
    {TextKey::TranslationButtonPinImage, "Pin Image", "贴出译图"},
    {TextKey::TranslationStatusOverlayReady, "Overlay applied (%1)", "已覆盖原图（%1）"},
    {TextKey::TranslationStatusImageCopied,
     "Copied translated image to clipboard.",
     "已复制译图到剪贴板。"},
    {TextKey::TranslationErrNoOverlayRegions,
     "No positioned text regions found for image overlay.",
     "未检测到可覆盖翻译的文字区域。"},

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
    {TextKey::AboutButtonUserGuide, "User Guide", "使用指南"},
    {TextKey::AboutButtonCheckForUpdates, "Check for Updates", "检查更新"},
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
    {TextKey::ToolBrushName, "Brush", "画笔"},
    {TextKey::ToolBrushTooltip, "Brush (Wheel to adjust size)", "画笔（滚轮调节粗细）"},
    {TextKey::ToolText, "Text", "文字"},
    {TextKey::ToolMosaic, "Mosaic", "马赛克"},
    {TextKey::ToolEraserName, "Eraser", "橡皮擦"},
    {TextKey::ToolEraserTooltip, "Eraser (Wheel to adjust size)", "橡皮擦（滚轮调节大小）"},
    {TextKey::ToolUndoName, "Undo", "撤销"},
    {TextKey::ToolUndoTooltip, "Undo (Ctrl+Z)", "撤销 (Ctrl+Z)"},
    {TextKey::ToolRedoName, "Redo", "重做"},
    {TextKey::ToolRedoTooltip, "Redo (Ctrl+Y)", "重做 (Ctrl+Y)"},
    {TextKey::ToolPinName, "Pin to Screen", "贴图到屏幕"},
    {TextKey::ToolPinTooltip, "Pin to Screen (Ctrl+T)", "贴图到屏幕 (Ctrl+T)"},
    {TextKey::ToolOcrName, "Recognize Text", "文字识别"},
    {TextKey::ToolOcrTooltip, "Recognize Text (Ctrl+O)", "文字识别 (Ctrl+O)"},
    {TextKey::ToolScrollName, "Scrolling Capture", "滚动截屏"},
    {TextKey::ToolScrollTooltip, "Scrolling Capture (Ctrl+L)", "滚动截屏 (Ctrl+L)"},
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
    {TextKey::StyleSectionEraserSize, "Size", "大小"},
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
    {TextKey::StyleStrokeWidthReadoutTooltip,
     "Current Stroke Width: %1 px (Scroll mouse wheel to adjust)",
     "当前线宽：%1 px（滚动鼠标滚轮可调节）"},
    {TextKey::StyleFontSizeTooltip, "Font Size: %1 px", "字号：%1 px"},
    {TextKey::StyleBlockSizeTooltip, "Block Size: %1 px", "块大小：%1 px"},
    {TextKey::StyleBlockSizeReadoutTooltip,
     "Current Block Size: %1 px (Scroll mouse wheel in Rect mode to adjust)",
     "当前块大小：%1 px（矩形模式下滚轮可调节）"},
    {TextKey::StyleBrushWidthTooltip, "Brush Width: %1 px", "画笔宽度：%1 px"},
    {TextKey::StyleBrushWidthReadoutTooltip,
     "Current Brush Width: %1 px (Scroll mouse wheel to adjust)",
     "当前画笔宽度：%1 px（滚动鼠标滚轮可调节）"},
    {TextKey::StyleEraserSizeTooltip, "Eraser Size: %1 px", "橡皮擦大小：%1 px"},
    {TextKey::StyleEraserSizeReadoutTooltip,
     "Current Eraser Size: %1 px (Scroll mouse wheel to adjust)",
     "当前橡皮擦大小：%1 px（滚动鼠标滚轮可调节）"},
    {TextKey::ColorRed, "Red", "红色"},
    {TextKey::ColorOrange, "Orange", "橙色"},
    {TextKey::ColorYellow, "Yellow", "黄色"},
    {TextKey::ColorGreen, "Green", "绿色"},
    {TextKey::ColorBlue, "Blue", "蓝色"},
    {TextKey::ColorWhite, "White", "白色"},
    {TextKey::ColorBlack, "Black", "黑色"},
    {TextKey::StyleCustomColorTooltip, "Custom Color...", "自定义颜色..."},
    {TextKey::StyleCustomColorActiveTooltip, "Custom Color (%1)", "自定义颜色 (%1)"},
    {TextKey::StyleCustomColorHexTooltip,
     "Click to edit Hex color (e.g. #FF6B4A)",
     "点击编辑十六进制色值（如 #FF6B4A）"},
    {TextKey::StyleCustomColorRecentLabel, "Recent", "最近使用"},
    {TextKey::StyleCustomColorEyedropperTooltip, "Pick Color from Screen", "屏幕吸管取色"},

    // Pixel Magnifier & Color Picker
    {TextKey::ColorPickerHintCapture,
     "Shift: HEX/RGB · C: Copy",
     "Shift 切换 · C 复制"},
    {TextKey::ColorPickerHintStandalone,
     "Shift: HEX/RGB · Click/C: Copy",
     "Shift 切换 · 单击/C 复制"},
    {TextKey::ColorPickerHintEyedropper,
     "Shift: HEX/RGB · Click: Pick",
     "Shift 切换 · 单击取色"},
    {TextKey::ColorPickerCopiedTitle, "Color Copied", "已复制颜色"},
    {TextKey::ColorPickerCopiedMessage,
     "Copied %1 to clipboard.",
     "已复制 %1 到剪贴板。"},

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

    // Scrolling Capture HUD & Preview Dialog
    {TextKey::ScrollErrRegionTooSmall,
     "Select a larger region (at least 64 × 64 px) for scrolling capture.",
     "请选择更大的区域（至少 64 × 64 像素）以进行滚动截屏。"},
    {TextKey::ScrollErrCaptureFailed,
     "Failed to capture the scrolling region.",
     "捕获滚动区域图像失败。"},
    {TextKey::ScrollHudTitle, "Scrolling Capture", "滚动截屏"},
    {TextKey::ScrollHudDimensions, "%1 × %2 px", "%1 × %2 像素"},
    {TextKey::ScrollHudStatusStarting, "Preparing...", "正在准备..."},
    {TextKey::ScrollHudStatusAuto, "Auto-scrolling...", "自动滚动拼接中..."},
    {TextKey::ScrollHudStatusPaused,
     "Paused — scroll manually or resume",
     "已暂停 — 可手动滚动或继续自动"},
    {TextKey::ScrollHudStatusManual,
     "Scroll manually with mouse wheel",
     "请使用鼠标滚轮手动向下滚动"},
    {TextKey::ScrollHudStatusSlowDown,
     "Scroll slower for seamless stitching",
     "请放慢滚动速度以保证无缝拼接"},
    {TextKey::ScrollHudStatusReachedBottom,
     "Reached bottom — click Finish",
     "已滚动到底部 — 点击完成"},
    {TextKey::ScrollHudStatusHeightCap,
     "Height limit reached — click Finish",
     "已达最大高度上限 — 点击完成"},
    {TextKey::ScrollHudButtonPause, "Pause", "暂停"},
    {TextKey::ScrollHudButtonResume, "Resume Auto", "继续自动"},
    {TextKey::ScrollHudButtonFinish, "Finish", "完成"},
    {TextKey::ScrollHudButtonCancel, "Cancel", "取消"},
    {TextKey::ScrollPreviewWindowTitle, "Scrolling Capture Preview", "滚动截屏预览"},
    {TextKey::ScrollPreviewDimensions, "Stitched image: %1 × %2 px", "拼接尺寸：%1 × %2 像素"},
    {TextKey::ScrollPreviewButtonCopy, "Copy (Ctrl+C)", "复制 (Ctrl+C)"},
    {TextKey::ScrollPreviewButtonCopyAsFile, "Copy as File", "复制为文件"},
    {TextKey::ScrollPreviewButtonSave, "Save As...", "另存为..."},
    {TextKey::ScrollPreviewButtonPin, "Pin (Ctrl+T)", "贴图 (Ctrl+T)"},
    {TextKey::ScrollPreviewButtonOcr, "OCR (Ctrl+O)", "文字识别 (Ctrl+O)"},
    {TextKey::ScrollPreviewStatusCopied,
     "Copied stitched image to clipboard.",
     "已将长截图复制到剪贴板。"},
    {TextKey::ScrollPreviewStatusCopiedAsFile,
     "Copied stitched image as file.",
     "已将长截图复制为文件。"},

    // Delayed Capture Countdown HUD
    {TextKey::DelayHudCounting, "Capturing in %1 s...", "%1 秒后开始截图..."},
    {TextKey::DelayHudCancelTooltip, "Cancel delayed capture (Esc)", "取消延迟截图 (Esc)"},

    // First-Run User Guide Dialog (clean semantic HTML; theme CSS is applied in UserGuideDialog)
    {TextKey::GuideWindowTitle, "Aidiediepaste — User Guide", "Aidiediepaste — 使用指南"},
    {TextKey::GuideStepCounter, "%1 / %2", "%1 / %2"},
    {TextKey::GuideLanguageLabel, "Language:", "界面语言："},
    {TextKey::GuideButtonSkip, "Skip", "跳过"},
    {TextKey::GuideButtonPrevious, "Previous", "上一步"},
    {TextKey::GuideButtonNext, "Next", "下一步"},
    {TextKey::GuideButtonTryCapture, "Try Capture Now", "立即体验截图"},
    {TextKey::GuideButtonFinish, "Finish", "完成"},
    {TextKey::GuidePage1Title, "Welcome & Quick Capture", "欢迎使用与快速截图"},
    {TextKey::GuidePage1BodyHtml,
     "<ul>"
     "<li><b>Capture Screen:</b> Press <code>%1</code> to freeze displays immediately. Click a highlighted window or UI element to lock it, press <code>Tab</code> to expand to its parent, or drag freely.</li>"
     "<li><b>Pixel Magnifier &amp; Color Picker:</b> While selecting, press <code>Shift</code> to switch HEX/RGB and <code>C</code> to copy the pixel color — or launch standalone <b>Color Picker</b> from the System Tray.</li>"
     "<li><b>Delayed Capture:</b> Open menus or tooltips cleanly via Tray (3s / 5s / 10s, default <code>%2 s</code>) or your optional hotkey <code>%3</code>.</li>"
     "<li><b>Capture History:</b> While capturing, step through recent editable captures with <code>%4</code> and <code>%5</code>.</li>"
     "</ul>",
     "<ul>"
     "<li><b>区域截图：</b>按 <code>%1</code> 立即冻结屏幕。单击自动高亮的窗口或子控件即可锁定，按 <code>Tab</code> 向上扩展父级区域，也可直接自由拖选。</li>"
     "<li><b>像素放大镜与取色器：</b>选区过程中自动跟随放大镜，按 <code>Shift</code> 切换 HEX/RGB，按 <code>C</code> 复制色值并退出；也可通过托盘菜单打开独立<b>取色器</b>。</li>"
     "<li><b>延迟截图：</b>通过托盘菜单（3 秒 / 5 秒 / 10 秒，默认 <code>%2 秒</code>）或可选快捷键 <code>%3</code> 倒计时截屏，轻松截取右键菜单与悬停提示。</li>"
     "<li><b>截图历史：</b>截图过程中按 <code>%4</code> / <code>%5</code> 回溯近期记录，并继续编辑或重新导出。</li>"
     "</ul>"},
    {TextKey::GuidePage2Title, "Annotate & Edit Anytime", "标注与随时编辑"},
    {TextKey::GuidePage2BodyHtml,
     "<ul>"
     "<li><b>Vector Tools &amp; Custom Colors:</b> Draw Boxes, solid or dashed Arrows &amp; Lines, smooth freehand Brush strokes, resizable formatted Text, brush or rectangle Mosaic, and the smart vector Eraser — scroll the mouse wheel to adjust size live, or open the HSV color palette &amp; screen Eyedropper for any color.</li>"
     "<li><b>Smart Eraser:</b> Partially split Brush and Mosaic Brush strokes along your drag path, or click/swipe Box borders, Arrows, Text, and Mosaic Rectangles to remove them cleanly in one undoable gesture.</li>"
     "<li><b>Multi-Line Text:</b> Inside a text box, press <code>Enter</code> for a newline, <code>Ctrl+Enter</code> to commit, and double-click later to re-edit.</li>"
     "<li><b>Non-Destructive Editing:</b> Click any committed Box, Arrow/Line, Brush, or Text to move, resize, restyle, or press <code>Delete</code> to remove; press <code>Ctrl+Z</code> / <code>Ctrl+Y</code> to Undo or Redo anytime.</li>"
     "</ul>",
     "<ul>"
     "<li><b>矢量标注与自定义色盘：</b>支持矩形框、实线/虚线箭头与直线、顺滑自由画笔、可调宽度与格式的文字框、涂抹/矩形马赛克及智能矢量橡皮擦；滚轮实时调节粗细，并支持 HSV 色盘与屏幕吸管取色。</li>"
     "<li><b>智能橡皮擦：</b>可沿涂抹路径局部截断画笔与涂抹马赛克，也可直接擦除矩形框边框、箭头、文字与矩形马赛克，单次拖拽一键撤销。</li>"
     "<li><b>多行文字：</b>在文字框内按 <code>Enter</code> 换行，按 <code>Ctrl+Enter</code> 确认提交，双击已提交文字可再次编辑。</li>"
     "<li><b>随时二次编辑：</b>点击已提交的矩形框、箭头/直线、画笔或文字即可拖动、缩放、修改样式，或按 <code>Delete</code> 删除；随时按 <code>Ctrl+Z</code> / <code>Ctrl+Y</code> 撤销或重做。</li>"
     "</ul>"},
    {TextKey::GuidePage3Title, "Pin to Screen", "贴图到屏幕"},
    {TextKey::GuidePage3BodyHtml,
     "<ul>"
     "<li><b>Pin Anywhere:</b> Press <code>Ctrl+T</code> during capture to float your selection on top, or press <code>%1</code> to pin an image from the clipboard.</li>"
     "<li><b>Show / Hide All Pins:</b> Toggle every floating pin with <code>%2</code>.</li>"
     "<li><b>Inspect &amp; Adjust:</b> Use the mouse wheel to zoom, <code>Ctrl+Wheel</code> to adjust opacity, and double-click or press <code>Esc</code> to close.</li>"
     "<li><b>Quick Export:</b> Right-click any pin to Copy, Copy as File (<code>Ctrl+Shift+C</code>), Recognize Text (<code>Ctrl+O</code>), or Save (<code>Ctrl+S</code>).</li>"
     "</ul>",
     "<ul>"
     "<li><b>置顶贴图：</b>截图时按 <code>Ctrl+T</code> 将选区置顶悬浮，或随时按 <code>%1</code> 将剪贴板图像直接贴图到屏幕。</li>"
     "<li><b>一键显隐：</b>按 <code>%2</code> 快速显示或隐藏所有置顶贴图。</li>"
     "<li><b>缩放与透明：</b>滚轮自由缩放，按住 <code>Ctrl+Wheel</code> 调节不透明度，双击贴图或按 <code>Esc</code> 关闭。</li>"
     "<li><b>快捷操作：</b>右键贴图即可复制、复制为文件 (<code>Ctrl+Shift+C</code>)、文字识别 (<code>Ctrl+O</code>) 或另存为 (<code>Ctrl+S</code>)。</li>"
     "</ul>"},
    {TextKey::GuidePage4Title,
     "Offline OCR, Translation & Scrolling Capture",
     "离线文字识别、翻译与滚动截屏"},
    {TextKey::GuidePage4BodyHtml,
     "<ul>"
     "<li><b>100% Offline OCR:</b> Press <code>Ctrl+O</code> in capture or on any pin to extract Chinese &amp; English text locally with zero network access.</li>"
     "<li><b>Sidebar &amp; Overlay Translation:</b> Click <b>Translate</b> to compare text side-by-side, or toggle <b>Overlay</b> to render translations directly onto the image (auto-baked into Copy, Save, and Pin; configure your own API key or local Ollama/LM Studio in <b>Settings → Translation</b>).</li>"
     "<li><b>Non-Intrusive Side Panel:</b> During capture, the OCR panel opens outside your selection so you can copy text or toggle Overlay without losing your screenshot — press <code>Esc</code> to close only the OCR panel.</li>"
     "<li><b>Scrolling Capture (Beta):</b> Press <code>Ctrl+L</code> after selecting a scrollable region to stitch long webpages, documents, or chats into one image.</li>"
     "</ul>",
     "<ul>"
     "<li><b>完全离线文字识别：</b>在截图或贴图上按 <code>Ctrl+O</code> 即可本地离线识别中英文文字，全程无需联网。</li>"
     "<li><b>侧边栏与覆盖原图翻译：</b>点击<b>翻译</b>对照查看原文与译文，或开启<b>覆盖原图</b>将译文直接覆盖渲染到原图位置（复制、保存、贴图自动生效；可在<b>设置 → 翻译</b>中配置自有 API 密钥或本地 Ollama / LM Studio）。</li>"
     "<li><b>不打断截图流程：</b>识别结果面板显示在选区外侧，可自由选取文本或随时切换覆盖原图而不关闭截图；按 <code>Esc</code> 仅关闭识别面板。</li>"
     "<li><b>滚动截屏 (Beta)：</b>框选可滚动区域后按 <code>Ctrl+L</code>，即可自动或手动滚动拼接长网页、文档与聊天记录。</li>"
     "</ul>"},
    {TextKey::GuidePage5Title, "System Tray & Portable Settings", "系统托盘与便携设置"},
    {TextKey::GuidePage5BodyHtml,
     "<ul>"
     "<li><b>Quiet Tray Utility:</b> Aidiediepaste stays lightweight in the Windows system tray and releases capture buffers immediately after every session.</li>"
     "<li><b>Customize Everything:</b> Open <b>Settings...</b> from the tray to rebind global or in-capture shortcuts, switch UI language live, or opt into Windows startup.</li>"
     "<li><b>Zero-Install Portable:</b> All settings live in <code>config/settings.ini</code> beside the executable with zero Registry writes by default. Reopen this guide anytime from the System Tray or About dialog.</li>"
     "</ul>",
     "<ul>"
     "<li><b>轻量常驻托盘：</b>Aidiediepaste 安静驻留在系统托盘，每次截图结束立即释放大内存缓冲区，保持极低闲置占用。</li>"
     "<li><b>灵活自定义：</b>在托盘打开 <b>设置...</b> 即可随时修改全局/截图内快捷键、热切换中英文界面，或按需开启开机自启。</li>"
     "<li><b>免安装便携存储：</b>全部配置保存在程序目录下的 <code>config/settings.ini</code>（默认零注册表写入）。可随时从系统托盘或“关于”窗口重新打开本指南。</li>"
     "</ul>"},

    // Check for Updates & Portable Self-Updater
    {TextKey::UpdateWindowTitle,
     "Check for Updates — Aidiediepaste",
     "检查更新 — Aidiediepaste"},
    {TextKey::UpdateCheckingStatus,
     "Checking GitHub Releases for updates...",
     "正在检查 GitHub Releases 更新..."},
    {TextKey::UpdateUpToDateTitle, "You're up to date", "当前已是最新版本"},
    {TextKey::UpdateUpToDateMessage,
     "Aidiediepaste v%1 is the latest stable release.",
     "Aidiediepaste v%1 已是最新稳定版本。"},
    {TextKey::UpdateAvailableTitle,
     "A new version of Aidiediepaste is available",
     "发现 Aidiediepaste 新版本"},
    {TextKey::UpdateVersionSummary,
     "Current: v%1  →  Latest: v%2 (%3)",
     "当前版本：v%1  →  最新版本：v%2（%3）"},
    {TextKey::UpdateReleaseNotesLabel, "Release Notes:", "更新日志："},
    {TextKey::UpdateNoReleaseNotes,
     "No release notes provided for this version.",
     "此版本暂无更新说明。"},
    {TextKey::UpdateReadOnlyWarning,
     "The installation folder is read-only. To avoid UAC elevation, download the portable ZIP "
     "from GitHub Releases and extract it manually.",
     "当前程序目录为只读状态。为避免触发管理员权限 (UAC)，请前往 GitHub Releases 手动下载便携版 ZIP 替换。"},
    {TextKey::UpdateButtonDownloadAndUpdate, "Download && Update", "下载并更新"},
    {TextKey::UpdateButtonOpenReleasePage, "Open Release Page", "打开下载页"},
    {TextKey::UpdateButtonSkipVersion, "Skip This Version", "跳过此版本"},
    {TextKey::UpdateButtonLater, "Later", "稍后提醒"},
    {TextKey::UpdateButtonRetry, "Retry", "重试"},
    {TextKey::UpdateButtonOpenReleasesBrowser,
     "Open Releases in Browser",
     "在浏览器中打开发布页"},
    {TextKey::UpdateStageFetchingChecksums,
     "Fetching SHA256SUMS.txt...",
     "正在获取 SHA256SUMS.txt 校验文件..."},
    {TextKey::UpdateStageDownloading,
     "Downloading portable package... (%1 / %2)",
     "正在下载便携版更新包...（%1 / %2）"},
    {TextKey::UpdateStageDownloadingUnknown,
     "Downloading portable package... (%1)",
     "正在下载便携版更新包...（%1）"},
    {TextKey::UpdateStageVerifying,
     "Verifying SHA-256 checksum...",
     "正在校验 SHA-256 完整性..."},
    {TextKey::UpdateStageExtracting,
     "Extracting update package...",
     "正在解压更新包..."},
    {TextKey::UpdateStageRestarting,
     "Launching updater and restarting Aidiediepaste...",
     "正在启动更新程序并重启 Aidiediepaste..."},
    {TextKey::UpdateErrorTitle, "Update Check Failed", "更新检查失败"},
    {TextKey::UpdateErrNetwork,
     "Could not reach GitHub Releases. Please check your internet connection or proxy settings.",
     "无法连接到 GitHub Releases，请检查网络连接或系统代理设置。"},
    {TextKey::UpdateErrTimeout,
     "The request timed out while contacting GitHub Releases.",
     "连接 GitHub Releases 超时，请稍后重试。"},
    {TextKey::UpdateErrRateLimited,
     "GitHub API rate limit reached. Please try again later or open the Releases page in your browser.",
     "已达到 GitHub API 访问频率限制，请稍后重试或在浏览器中查看发布页。"},
    {TextKey::UpdateErrHttp,
     "GitHub returned an unexpected HTTP status (%1).",
     "GitHub 返回异常 HTTP 状态码（%1）。"},
    {TextKey::UpdateErrDisallowedUrl,
     "Blocked an untrusted download URL outside official GitHub release hosts.",
     "已拦截非官方 GitHub 发布域名的不安全下载地址。"},
    {TextKey::UpdateErrParse,
     "Could not parse the GitHub Releases metadata.",
     "无法解析 GitHub Releases 版本信息。"},
    {TextKey::UpdateErrMissingAsset,
     "This release does not include a matching Windows x64 portable ZIP or SHA256SUMS.txt.",
     "该版本缺少对应的 Windows x64 便携版 ZIP 或 SHA256SUMS.txt 文件。"},
    {TextKey::UpdateErrSha256Mismatch,
     "SHA-256 checksum verification failed. The downloaded file was deleted for safety.",
     "SHA-256 校验失败，为安全起见已自动删除下载的文件。"},
    {TextKey::UpdateErrExtract,
     "Failed to extract the update package safely.",
     "安全解压更新包失败。"},
    {TextKey::UpdateErrReadOnly,
     "The application folder is not writable. Please update manually from GitHub Releases.",
     "程序所在目录不可写，请从 GitHub Releases 手动下载更新。"},
    {TextKey::UpdateErrLaunchHelper,
     "Could not launch the staged updater process.",
     "无法启动更新替换进程。"},
    {TextKey::UpdateTrayAvailableTitle,
     "Update Available — Aidiediepaste v%1",
     "发现新版本 — Aidiediepaste v%1"},
    {TextKey::UpdateTrayAvailableMessage,
     "Click to view release notes and update.",
     "点击查看更新日志并一键更新。"},
    {TextKey::UpdateTrayCompletedTitle,
     "Aidiediepaste Updated",
     "Aidiediepaste 更新完成"},
    {TextKey::UpdateTrayCompletedMessage,
     "Successfully updated to Aidiediepaste v%1.",
     "已成功更新至 Aidiediepaste v%1。"},
    {TextKey::UpdateTrayFailedTitle, "Update Failed", "更新失败"},
    {TextKey::UpdateTrayFailedMessage,
     "Could not replace application files; your previous version was restored safely.",
     "替换程序文件失败，已自动恢复原版本。"},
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

std::string formatTrayTooltip(std::string_view captureHotkey,
                              std::string_view pinClipboardHotkey,
                              ResolvedLanguage lang) {
    const auto trimWs = [](std::string_view sv) noexcept -> std::string_view {
        const auto isWs = [](char ch) noexcept {
            return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
        };
        while (!sv.empty() && isWs(sv.front())) {
            sv.remove_prefix(1);
        }
        while (!sv.empty() && isWs(sv.back())) {
            sv.remove_suffix(1);
        }
        return sv;
    };

    const std::string_view trimmedCapture = trimWs(captureHotkey);
    const std::string_view trimmedPin = trimWs(pinClipboardHotkey);
    const std::string_view placeholder = lookupText(TextKey::HotkeyInputPlaceholder, lang);
    const std::string_view captureDisplay = trimmedCapture.empty() ? placeholder : trimmedCapture;
    const std::string_view pinDisplay = trimmedPin.empty() ? placeholder : trimmedPin;

    return formatText(lookupText(TextKey::TrayTooltipFormat, lang), {captureDisplay, pinDisplay});
}

} // namespace aidiediepaste::core
