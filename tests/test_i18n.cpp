#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"
#include "core/hotkeys/HotkeyBinding.h"
#include "core/i18n/AppLanguage.h"
#include "core/i18n/TranslationCatalog.h"

#include <QCoreApplication>
#include <QString>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace aidiediepaste::core;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

// Strict RFC 3629 UTF-8 validator (rejects truncated sequences, overlongs, and surrogates).
bool isValidUtf8(std::string_view sv) {
    std::size_t i = 0;
    while (i < sv.size()) {
        const auto b0 = static_cast<unsigned char>(sv[i]);
        if (b0 <= 0x7FU) {
            ++i;
            continue;
        }
        if (b0 >= 0xC2U && b0 <= 0xDFU) {
            if (i + 1U >= sv.size()) {
                return false;
            }
            const auto b1 = static_cast<unsigned char>(sv[i + 1U]);
            if ((b1 & 0xC0U) != 0x80U) {
                return false;
            }
            i += 2U;
            continue;
        }
        if (b0 >= 0xE0U && b0 <= 0xEFU) {
            if (i + 2U >= sv.size()) {
                return false;
            }
            const auto b1 = static_cast<unsigned char>(sv[i + 1U]);
            const auto b2 = static_cast<unsigned char>(sv[i + 2U]);
            if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U) {
                return false;
            }
            if (b0 == 0xE0U && b1 < 0xA0U) {
                return false; // overlong
            }
            if (b0 == 0xEDU && b1 >= 0xA0U) {
                return false; // UTF-16 surrogate
            }
            i += 3U;
            continue;
        }
        if (b0 >= 0xF0U && b0 <= 0xF4U) {
            if (i + 3U >= sv.size()) {
                return false;
            }
            const auto b1 = static_cast<unsigned char>(sv[i + 1U]);
            const auto b2 = static_cast<unsigned char>(sv[i + 2U]);
            const auto b3 = static_cast<unsigned char>(sv[i + 3U]);
            if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U || (b3 & 0xC0U) != 0x80U) {
                return false;
            }
            if (b0 == 0xF0U && b1 < 0x90U) {
                return false; // overlong
            }
            if (b0 == 0xF4U && b1 > 0x8FU) {
                return false; // > U+10FFFF
            }
            i += 4U;
            continue;
        }
        return false;
    }
    return true;
}

std::array<int, 9> countPlaceholders(std::string_view sv) {
    std::array<int, 9> counts{};
    for (std::size_t i = 0; i + 1U < sv.size(); ++i) {
        if (sv[i] == '%' && sv[i + 1U] >= '1' && sv[i + 1U] <= '9') {
            ++counts[static_cast<std::size_t>(sv[i + 1U] - '1')];
            ++i;
        }
    }
    return counts;
}

bool containsNonAscii(std::string_view sv) {
    for (const char ch : sv) {
        if (static_cast<unsigned char>(ch) >= 0x80U) {
            return true;
        }
    }
    return false;
}

bool testLanguageResolution() {
    bool ok = true;

    for (const char* zhLocale :
         {"zh_CN", "zh-CN", "zh_Hans_CN", "zh-Hans-CN", "zh_SG", "zh_TW", "ZH-CN", "zh", " zh_CN"}) {
        ok &= expect(resolveLanguage(LanguagePreference::Auto, zhLocale) ==
                         ResolvedLanguage::SimplifiedChinese,
                     "Auto must resolve Chinese locales to SimplifiedChinese");
    }

    for (const char* nonZhLocale : {"en_US", "en-GB", "ja_JP", "ko_KR", "fr_FR", "zhx_CN", ""}) {
        ok &= expect(resolveLanguage(LanguagePreference::Auto, nonZhLocale) ==
                         ResolvedLanguage::English,
                     "Auto must resolve non-Chinese/empty locales to English");
    }

    ok &= expect(resolveLanguage(LanguagePreference::English, "zh_CN") ==
                     ResolvedLanguage::English,
                 "Explicit English preference must override Chinese locale");
    ok &= expect(resolveLanguage(LanguagePreference::SimplifiedChinese, "en_US") ==
                     ResolvedLanguage::SimplifiedChinese,
                 "Explicit SimplifiedChinese preference must override English locale");

    return ok;
}

bool testLanguageKeyRoundTrip() {
    bool ok = true;

    ok &= expect(languagePreferenceToKey(LanguagePreference::Auto) == "auto",
                 "Auto key must be 'auto'");
    ok &= expect(languagePreferenceToKey(LanguagePreference::English) == "en",
                 "English key must be 'en'");
    ok &= expect(languagePreferenceToKey(LanguagePreference::SimplifiedChinese) == "zh_CN",
                 "SimplifiedChinese key must be 'zh_CN'");

    ok &= expect(languagePreferenceFromKey("auto") == LanguagePreference::Auto, "parse 'auto'");
    ok &= expect(languagePreferenceFromKey("AUTO") == LanguagePreference::Auto, "parse 'AUTO'");
    ok &= expect(languagePreferenceFromKey("en") == LanguagePreference::English, "parse 'en'");
    ok &= expect(languagePreferenceFromKey("en-US") == LanguagePreference::English, "parse 'en-US'");
    ok &= expect(languagePreferenceFromKey("English") == LanguagePreference::English,
                 "parse 'English'");
    ok &= expect(languagePreferenceFromKey("zh_CN") == LanguagePreference::SimplifiedChinese,
                 "parse 'zh_CN'");
    ok &= expect(languagePreferenceFromKey("zh-CN") == LanguagePreference::SimplifiedChinese,
                 "parse 'zh-CN'");
    ok &= expect(languagePreferenceFromKey("zh") == LanguagePreference::SimplifiedChinese,
                 "parse 'zh'");
    ok &= expect(languagePreferenceFromKey("zh-Hans") == LanguagePreference::SimplifiedChinese,
                 "parse 'zh-Hans'");
    ok &= expect(languagePreferenceFromKey("  zh_Hans_CN  ") ==
                     LanguagePreference::SimplifiedChinese,
                 "parse trimmed 'zh_Hans_CN'");

    // Unknown/empty falls back cleanly to Auto
    ok &= expect(languagePreferenceFromKey("") == LanguagePreference::Auto,
                 "Empty language key must fall back to Auto");
    ok &= expect(languagePreferenceFromKey("fr_FR") == LanguagePreference::Auto,
                 "Unknown language key must fall back to Auto");
    ok &= expect(languagePreferenceFromKey("invalid") == LanguagePreference::Auto,
                 "Invalid language key must fall back to Auto");

    return ok;
}

bool testTranslationCatalogCompletenessAndParity() {
    bool ok = true;

    const auto entries = allTranslations();
    ok &= expect(entries.size() == textKeyCount(),
                 "Translation catalog size must equal TextKey::Count");

    std::vector<int> seen(textKeyCount(), 0);
    for (const auto& entry : entries) {
        const std::size_t idx = static_cast<std::size_t>(entry.key);
        ok &= expect(idx < textKeyCount(), "Translation entry key index must be in range");
        if (idx < textKeyCount()) {
            ++seen[idx];
        }

        ok &= expect(!entry.en.empty(), "English translation string must be non-empty");
        ok &= expect(!entry.zhCn.empty(), "Simplified Chinese translation string must be non-empty");
        ok &= expect(isValidUtf8(entry.en), "English string must be valid UTF-8");
        ok &= expect(isValidUtf8(entry.zhCn), "Simplified Chinese string must be valid UTF-8");

        const auto enPlaceholders = countPlaceholders(entry.en);
        const auto zhPlaceholders = countPlaceholders(entry.zhCn);
        if (enPlaceholders != zhPlaceholders) {
            std::cerr << "FAIL: Placeholder parity mismatch for TextKey index " << idx
                      << " (en='" << entry.en << "')\n";
            ok = false;
        }

        ok &= expect(lookupText(entry.key, ResolvedLanguage::English) == entry.en,
                     "lookupText(English) must match catalog en");
        ok &= expect(lookupText(entry.key, ResolvedLanguage::SimplifiedChinese) == entry.zhCn,
                     "lookupText(SimplifiedChinese) must match catalog zhCn");
    }

    for (std::size_t idx = 0; idx < seen.size(); ++idx) {
        if (seen[idx] != 1) {
            std::cerr << "FAIL: TextKey index " << idx << " appeared " << seen[idx]
                      << " times (expected 1)\n";
            ok = false;
        }
    }

    // Native language names never lock users out
    ok &= expect(lookupText(TextKey::LanguageOptionEnglish, ResolvedLanguage::English) == "English" &&
                     lookupText(TextKey::LanguageOptionEnglish, ResolvedLanguage::SimplifiedChinese) ==
                         "English",
                 "English option must always display 'English'");
    const auto zhOptionEn = lookupText(TextKey::LanguageOptionChinese, ResolvedLanguage::English);
    const auto zhOptionZh =
        lookupText(TextKey::LanguageOptionChinese, ResolvedLanguage::SimplifiedChinese);
    ok &= expect(zhOptionEn == zhOptionZh && containsNonAscii(zhOptionEn),
                 "Chinese option must display native Chinese name in both languages");

    // Universal shortcut tokens remain intact in Chinese tooltips
    const auto checkToken = [&](TextKey key, std::string_view token) {
        const auto en = lookupText(key, ResolvedLanguage::English);
        const auto zh = lookupText(key, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(en.find(token) != std::string_view::npos &&
                         zh.find(token) != std::string_view::npos,
                     "Universal shortcut token must be preserved in both English and Chinese");
    };
    checkToken(TextKey::ToolUndoTooltip, "Ctrl+Z");
    checkToken(TextKey::ToolRedoTooltip, "Ctrl+Y");
    checkToken(TextKey::ToolPinTooltip, "Ctrl+T");
    checkToken(TextKey::ToolOcrTooltip, "Ctrl+O");
    checkToken(TextKey::ToolSaveTooltip, "Ctrl+S");
    checkToken(TextKey::ToolCopyAsFileTooltip, "Ctrl+Shift+C");
    checkToken(TextKey::ToolCancelTooltip, "Esc");
    checkToken(TextKey::ToolCopyTooltip, "Ctrl+C / Enter");
    checkToken(TextKey::PinMenuCopy, "Ctrl+C");
    checkToken(TextKey::PinMenuCopyAsFile, "Ctrl+Shift+C");
    checkToken(TextKey::PinMenuOcr, "Ctrl+O");
    checkToken(TextKey::PinMenuSaveAs, "Ctrl+S");
    checkToken(TextKey::PinMenuClose, "Esc");
    checkToken(TextKey::DelayHudCancelTooltip, "Esc");

    // P2 Text Format & Font Size catalog spot checks
    for (const TextKey key : {
             TextKey::StyleTextFormatTooltip,
             TextKey::StyleTextFormatActiveTooltip,
             TextKey::FormatBold,
             TextKey::FormatItalic,
             TextKey::FormatUnderline,
             TextKey::FormatStrikethrough,
             TextKey::StyleFontSizeInputTooltip,
             TextKey::StyleFontSizePresetsTooltip,
         }) {
        const auto en = lookupText(key, ResolvedLanguage::English);
        const auto zh = lookupText(key, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(!en.empty() && !zh.empty() && containsNonAscii(zh),
                     "P2 Text Format & Font Size keys must have non-empty EN and ZH-CN strings");
    }

    // V0.6.0 P2 Delayed Capture catalog spot checks
    for (const TextKey key : {
             TextKey::ActionDelayedCapture,
             TextKey::TrayDelayedCapture,
             TextKey::TrayDelayedSeconds,
             TextKey::TrayDelayedDefaultSeconds,
             TextKey::TrayCancelDelayedCapture,
             TextKey::SettingsLabelDelayedCapture,
             TextKey::SettingsLabelCaptureDelay,
             TextKey::SettingsDelaySuffix,
             TextKey::SettingsStatusAppliedDelay,
             TextKey::DelayHudCounting,
             TextKey::DelayHudCancelTooltip,
         }) {
        const auto en = lookupText(key, ResolvedLanguage::English);
        const auto zh = lookupText(key, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(!en.empty() && !zh.empty() && containsNonAscii(zh),
                     "V0.6.0 P2 Delayed Capture keys must have non-empty EN and ZH-CN strings");
    }

    // V0.6.0 P3 First-Run User Guide catalog spot checks
    for (const TextKey key : {
             TextKey::TrayUserGuide,
             TextKey::AboutButtonUserGuide,
             TextKey::GuideWindowTitle,
             TextKey::GuideLanguageLabel,
             TextKey::GuideButtonSkip,
             TextKey::GuideButtonPrevious,
             TextKey::GuideButtonNext,
             TextKey::GuideButtonTryCapture,
             TextKey::GuideButtonFinish,
             TextKey::GuidePage1Title,
             TextKey::GuidePage1BodyHtml,
             TextKey::GuidePage2Title,
             TextKey::GuidePage2BodyHtml,
             TextKey::GuidePage3Title,
             TextKey::GuidePage3BodyHtml,
             TextKey::GuidePage4Title,
             TextKey::GuidePage4BodyHtml,
             TextKey::GuidePage5Title,
             TextKey::GuidePage5BodyHtml,
         }) {
        const auto en = lookupText(key, ResolvedLanguage::English);
        const auto zh = lookupText(key, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(!en.empty() && !zh.empty() && containsNonAscii(zh),
                     "V0.6.0 P3 User Guide keys must have non-empty EN and ZH-CN strings");
    }

    // Step counter stays numeric "%1 / %2" in both languages
    ok &= expect(lookupText(TextKey::GuideStepCounter, ResolvedLanguage::English) == "%1 / %2" &&
                     lookupText(TextKey::GuideStepCounter, ResolvedLanguage::SimplifiedChinese) ==
                         "%1 / %2",
                 "GuideStepCounter must be '%1 / %2' in both languages");

    // User Guide body HTML stays semantic-only (no hardcoded inline style= CSS)
    for (const TextKey bodyKey : {
             TextKey::GuidePage1BodyHtml,
             TextKey::GuidePage2BodyHtml,
             TextKey::GuidePage3BodyHtml,
             TextKey::GuidePage4BodyHtml,
             TextKey::GuidePage5BodyHtml,
         }) {
        const auto en = lookupText(bodyKey, ResolvedLanguage::English);
        const auto zh = lookupText(bodyKey, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(en.find("style=") == std::string_view::npos &&
                         zh.find("style=") == std::string_view::npos,
                     "User Guide catalog body HTML must not hardcode inline CSS styles");
    }

    // Universal shortcut & path tokens in User Guide pages
    checkToken(TextKey::GuidePage1BodyHtml, "Tab");
    checkToken(TextKey::GuidePage2BodyHtml, "Enter");
    checkToken(TextKey::GuidePage2BodyHtml, "Ctrl+Enter");
    checkToken(TextKey::GuidePage2BodyHtml, "Delete");
    checkToken(TextKey::GuidePage2BodyHtml, "Ctrl+Z");
    checkToken(TextKey::GuidePage2BodyHtml, "Ctrl+Y");
    checkToken(TextKey::GuidePage3BodyHtml, "Ctrl+T");
    checkToken(TextKey::GuidePage3BodyHtml, "Ctrl+Wheel");
    checkToken(TextKey::GuidePage3BodyHtml, "Esc");
    checkToken(TextKey::GuidePage3BodyHtml, "Ctrl+Shift+C");
    checkToken(TextKey::GuidePage3BodyHtml, "Ctrl+O");
    checkToken(TextKey::GuidePage3BodyHtml, "Ctrl+S");
    checkToken(TextKey::GuidePage4BodyHtml, "Ctrl+O");
    checkToken(TextKey::GuidePage4BodyHtml, "Esc");
    checkToken(TextKey::GuidePage4BodyHtml, "Ctrl+L");
    checkToken(TextKey::GuidePage5BodyHtml, "config/settings.ini");

    // V0.6.0 P4 Check for Updates & Self-Updater catalog spot checks
    for (const TextKey key : {
             TextKey::TrayCheckForUpdates,
             TextKey::AboutButtonCheckForUpdates,
             TextKey::SettingsCheckboxAutoUpdate,
             TextKey::SettingsButtonCheckNow,
             TextKey::SettingsStatusAppliedUpdate,
             TextKey::UpdateWindowTitle,
             TextKey::UpdateCheckingStatus,
             TextKey::UpdateUpToDateTitle,
             TextKey::UpdateUpToDateMessage,
             TextKey::UpdateAvailableTitle,
             TextKey::UpdateVersionSummary,
             TextKey::UpdateReleaseNotesLabel,
             TextKey::UpdateNoReleaseNotes,
             TextKey::UpdateReadOnlyWarning,
             TextKey::UpdateButtonDownloadAndUpdate,
             TextKey::UpdateButtonOpenReleasePage,
             TextKey::UpdateButtonSkipVersion,
             TextKey::UpdateButtonLater,
             TextKey::UpdateButtonRetry,
             TextKey::UpdateButtonOpenReleasesBrowser,
             TextKey::UpdateStageFetchingChecksums,
             TextKey::UpdateStageDownloading,
             TextKey::UpdateStageDownloadingUnknown,
             TextKey::UpdateStageVerifying,
             TextKey::UpdateStageExtracting,
             TextKey::UpdateStageRestarting,
             TextKey::UpdateErrorTitle,
             TextKey::UpdateErrNetwork,
             TextKey::UpdateErrTimeout,
             TextKey::UpdateErrRateLimited,
             TextKey::UpdateErrHttp,
             TextKey::UpdateErrDisallowedUrl,
             TextKey::UpdateErrParse,
             TextKey::UpdateErrMissingAsset,
             TextKey::UpdateErrSha256Mismatch,
             TextKey::UpdateErrExtract,
             TextKey::UpdateErrReadOnly,
             TextKey::UpdateErrLaunchHelper,
             TextKey::UpdateTrayAvailableTitle,
             TextKey::UpdateTrayAvailableMessage,
             TextKey::UpdateTrayCompletedTitle,
             TextKey::UpdateTrayCompletedMessage,
             TextKey::UpdateTrayFailedTitle,
             TextKey::UpdateTrayFailedMessage,
         }) {
        const auto en = lookupText(key, ResolvedLanguage::English);
        const auto zh = lookupText(key, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(!en.empty() && !zh.empty() && containsNonAscii(zh),
                     "V0.6.0 P4 Update keys must have non-empty EN and ZH-CN strings");
    }
    checkToken(TextKey::UpdateStageFetchingChecksums, "SHA256SUMS.txt");
    checkToken(TextKey::UpdateErrSha256Mismatch, "SHA-256");

    // V0.8.0 P2 Brush & Mouse-Wheel Thickness catalog spot checks
    for (const TextKey key : {
             TextKey::ToolBrushName,
             TextKey::ToolBrushTooltip,
             TextKey::StyleStrokeWidthReadoutTooltip,
             TextKey::StyleBlockSizeReadoutTooltip,
             TextKey::StyleBrushWidthReadoutTooltip,
         }) {
        const auto en = lookupText(key, ResolvedLanguage::English);
        const auto zh = lookupText(key, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(!en.empty() && !zh.empty() && containsNonAscii(zh),
                     "V0.8.0 P2 Brush & Wheel keys must have non-empty EN and ZH-CN strings");
    }

    // V0.8.0 P3 Sidebar Translation & Tabbed Settings catalog spot checks
    for (const TextKey key : {
             TextKey::SettingsTabGeneralHotkeys,
             TextKey::SettingsTabTranslation,
             TextKey::SettingsStatusAppliedTranslation,
             TextKey::TranslationProviderOpenAi,
             TextKey::TranslationProviderYoudao,
             TextKey::TranslationProviderBaidu,
             TextKey::TranslationPresetQwen,
             TextKey::TranslationPresetZhipuGlm,
             TextKey::TranslationPresetOllamaLocal,
             TextKey::TranslationPresetLmStudioLocal,
             TextKey::TranslationPresetCustom,
             TextKey::TranslationTargetAutoZhEn,
             TextKey::TranslationTargetZhCn,
             TextKey::TranslationTargetEn,
             TextKey::TranslationTargetJa,
             TextKey::TranslationTargetKo,
             TextKey::TranslationTargetFr,
             TextKey::TranslationTargetDe,
             TextKey::SettingsGroupTranslationEngine,
             TextKey::SettingsGroupTranslationCredentials,
             TextKey::SettingsLabelTranslationProvider,
             TextKey::SettingsLabelTranslationTargetLang,
             TextKey::SettingsLabelOpenAiPreset,
             TextKey::SettingsLabelOpenAiBaseUrl,
             TextKey::SettingsLabelOpenAiApiKey,
             TextKey::SettingsLabelOpenAiModel,
             TextKey::SettingsButtonShowSecret,
             TextKey::SettingsButtonHideSecret,
             TextKey::SettingsButtonRefreshModels,
             TextKey::SettingsButtonTestConnection,
             TextKey::SettingsDpapiSecurityNote,
             TextKey::SettingsTranslationModelsLoaded,
             TextKey::SettingsTranslationTestSuccess,
             TextKey::SettingsTranslationErrInvalidUrl,
             TextKey::TranslationTargetLabel,
             TextKey::TranslationButtonTranslate,
             TextKey::TranslationButtonTranslating,
             TextKey::TranslationButtonCopy,
             TextKey::TranslationButtonSettings,
             TextKey::TranslationPaneTitle,
             TextKey::TranslationPaneTitlePlain,
             TextKey::TranslationStatusTranslating,
             TextKey::TranslationStatusDone,
             TextKey::TranslationStatusCopied,
             TextKey::TranslationStatusCopiedShort,
             TextKey::TranslationErrNotConfiguredCapture,
             TextKey::TranslationErrNotConfiguredDialog,
             TextKey::TranslationErrInvalidUrl,
             TextKey::TranslationErrNetwork,
             TextKey::TranslationErrTimeout,
             TextKey::TranslationErrAuth,
             TextKey::TranslationErrRateLimited,
             TextKey::TranslationErrHttp,
             TextKey::TranslationErrParse,
             TextKey::TranslationErrProvider,
         }) {
        const auto en = lookupText(key, ResolvedLanguage::English);
        const auto zh = lookupText(key, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(!en.empty() && !zh.empty() && containsNonAscii(zh),
                     "V0.8.0 P3 Sidebar Translation & Tabbed Settings keys must have non-empty EN and ZH-CN strings");
    }
    checkToken(TextKey::SettingsDpapiSecurityNote, "DPAPI");
    checkToken(TextKey::SettingsDpapiSecurityNote, "config/settings.ini");
    checkToken(TextKey::SettingsHintDeepL, ":fx");

    // V0.9.0 P2 Smart Hybrid Vector Eraser catalog spot checks
    for (const TextKey key : {
             TextKey::ToolEraserName,
             TextKey::ToolEraserTooltip,
             TextKey::StyleSectionEraserSize,
             TextKey::StyleEraserSizeTooltip,
             TextKey::StyleEraserSizeReadoutTooltip,
         }) {
        const auto en = lookupText(key, ResolvedLanguage::English);
        const auto zh = lookupText(key, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(!en.empty() && !zh.empty() && containsNonAscii(zh),
                     "V0.9.0 P2 Eraser keys must have non-empty EN and ZH-CN strings");
    }
    {
        const auto guideEn = lookupText(TextKey::GuidePage2BodyHtml, ResolvedLanguage::English);
        const auto guideZh =
            lookupText(TextKey::GuidePage2BodyHtml, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(guideEn.find("Eraser") != std::string_view::npos && containsNonAscii(guideZh),
                     "GuidePage2BodyHtml must describe the Smart Eraser in both EN and ZH-CN");
    }

    // V0.9.0 P3 Form B In-Image Overlay Translation catalog spot checks
    for (const TextKey key : {
             TextKey::TranslationButtonOverlay,
             TextKey::TranslationButtonOverlayTooltip,
             TextKey::TranslationOverlayPaneTitle,
             TextKey::TranslationOverlayPaneTitlePlain,
             TextKey::TranslationButtonCopyImage,
             TextKey::TranslationButtonSaveImage,
             TextKey::TranslationButtonPinImage,
             TextKey::TranslationStatusOverlayReady,
             TextKey::TranslationStatusImageCopied,
             TextKey::TranslationErrNoOverlayRegions,
         }) {
        const auto en = lookupText(key, ResolvedLanguage::English);
        const auto zh = lookupText(key, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(!en.empty() && !zh.empty() && containsNonAscii(zh),
                     "V0.9.0 P3 Form B Overlay keys must have non-empty EN and ZH-CN strings");
    }
    {
        const auto guide4En = lookupText(TextKey::GuidePage4BodyHtml, ResolvedLanguage::English);
        const auto guide4Zh =
            lookupText(TextKey::GuidePage4BodyHtml, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(guide4En.find("Overlay") != std::string_view::npos &&
                         containsNonAscii(guide4Zh),
                     "GuidePage4BodyHtml must mention Form B Overlay translation in EN and ZH-CN");
    }

    // V0.10.0 P1 Tray Hotkey Tooltip catalog spot check
    {
        const auto tipEn = lookupText(TextKey::TrayTooltipFormat, ResolvedLanguage::English);
        const auto tipZh =
            lookupText(TextKey::TrayTooltipFormat, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(tipEn.find("Aidiediepaste") != std::string_view::npos &&
                         tipZh.find("Aidiediepaste") != std::string_view::npos &&
                         containsNonAscii(tipZh),
                     "TrayTooltipFormat must have Aidiediepaste header and localized EN/ZH labels");
    }

    // V0.10.0 P2 Custom HSV Color Palette catalog spot checks
    for (const TextKey key : {
             TextKey::StyleCustomColorTooltip,
             TextKey::StyleCustomColorActiveTooltip,
             TextKey::StyleCustomColorHexTooltip,
             TextKey::StyleCustomColorRecentLabel,
         }) {
        const auto en = lookupText(key, ResolvedLanguage::English);
        const auto zh = lookupText(key, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(!en.empty() && !zh.empty() && containsNonAscii(zh),
                     "V0.10.0 P2 Custom Color Palette keys must have non-empty EN and ZH-CN strings");
    }
    checkToken(TextKey::StyleCustomColorHexTooltip, "#FF6B4A");

    return ok;
}

bool testTrayTooltipFormatting() {
    bool ok = true;

    const auto utf16Len = [](const std::string& utf8) -> qsizetype {
        return QString::fromUtf8(utf8.data(), static_cast<qsizetype>(utf8.size())).size();
    };

    // Bound hotkeys (EN & ZH-CN)
    const std::string enBound = formatTrayTooltip("F1", "F3", ResolvedLanguage::English);
    ok &= expect(enBound == "Aidiediepaste\nCapture: F1\nPin: F3",
                 "English tray tooltip with bound hotkeys must match exact format");
    ok &= expect(utf16Len(enBound) < 128, "English bound tray tooltip must be < 128 UTF-16 units");

    const std::string zhBound = formatTrayTooltip("F1", "F3", ResolvedLanguage::SimplifiedChinese);
    ok &= expect(isValidUtf8(zhBound) && containsNonAscii(zhBound) &&
                     zhBound.find("Aidiediepaste\n") == 0U &&
                     zhBound.find("F1") != std::string::npos &&
                     zhBound.find("F3") != std::string::npos,
                 "Chinese tray tooltip with bound hotkeys must be valid UTF-8 containing F1 & F3");
    ok &= expect(utf16Len(zhBound) < 128, "Chinese bound tray tooltip must be < 128 UTF-16 units");

    // Unbound / whitespace hotkeys -> localized placeholder ("Not set" / localized Chinese)
    const std::string enUnbound = formatTrayTooltip("", "   ", ResolvedLanguage::English);
    ok &= expect(enUnbound == "Aidiediepaste\nCapture: Not set\nPin: Not set",
                 "English unbound tray tooltip must substitute 'Not set'");
    ok &= expect(utf16Len(enUnbound) < 128,
                 "English unbound tray tooltip must be < 128 UTF-16 units");

    const std::string zhUnbound = formatTrayTooltip("", " \t ", ResolvedLanguage::SimplifiedChinese);
    const std::string_view zhPlaceholder =
        lookupText(TextKey::HotkeyInputPlaceholder, ResolvedLanguage::SimplifiedChinese);
    const std::size_t firstPh = zhUnbound.find(zhPlaceholder);
    const std::size_t secondPh =
        (firstPh == std::string::npos) ? std::string::npos
                                       : zhUnbound.find(zhPlaceholder, firstPh + zhPlaceholder.size());
    ok &= expect(isValidUtf8(zhUnbound) && firstPh != std::string::npos &&
                     secondPh != std::string::npos,
                 "Chinese unbound tray tooltip must substitute localized placeholder for both slots");
    ok &= expect(utf16Len(zhUnbound) < 128,
                 "Chinese unbound tray tooltip must be < 128 UTF-16 units");

    // Partially bound + trimmed whitespace
    const std::string enPartial =
        formatTrayTooltip("  Ctrl+Shift+A  ", "", ResolvedLanguage::English);
    ok &= expect(enPartial == "Aidiediepaste\nCapture: Ctrl+Shift+A\nPin: Not set",
                 "Partially bound tray tooltip must trim bound hotkey and show Not set for unbound");

    // Worst-case longest canonical hotkeys still stay strictly < 128 UTF-16 code units
    // (Win32 NOTIFYICONDATAW::szTip limit)
    const std::string enWorst = formatTrayTooltip(
        "Ctrl+Alt+Shift+Win+PrintScreen",
        "Ctrl+Alt+Shift+Win+PrintScreen",
        ResolvedLanguage::English);
    const std::string zhWorst = formatTrayTooltip(
        "Ctrl+Alt+Shift+Win+PrintScreen",
        "Ctrl+Alt+Shift+Win+PrintScreen",
        ResolvedLanguage::SimplifiedChinese);
    ok &= expect(utf16Len(enWorst) < 128 && utf16Len(zhWorst) < 128,
                 "Worst-case tray tooltips must remain strictly < 128 UTF-16 code units");

    return ok;
}

bool testFormatTextSinglePassAndLocalizedValidators() {
    bool ok = true;

    // Single-pass safety: `%20` and `%2` inside arg 1 must NEVER be re-scanned when expanding `%2`
    const std::string safeFormatted =
        formatText("Path: %1 | Status: %2", {"C:/Users/my%20folder/file%2.png", "OK"});
    ok &= expect(safeFormatted == "Path: C:/Users/my%20folder/file%2.png | Status: OK",
                 "formatText must be single-pass and never re-scan substituted arguments");

    // Repeated & reordered placeholders
    ok &= expect(formatText("<a href=\"%2\">%2</a> (%1)", {"6.12", "https://example.com"}) ==
                     "<a href=\"https://example.com\">https://example.com</a> (6.12)",
                 "formatText must support repeated and reordered placeholders");
    ok &= expect(formatText("Keep %5 literal: %1", {"val"}) == "Keep %5 literal: val",
                 "formatText must preserve out-of-range placeholders literally");

    // Localized validation & history badge hints
    const auto dupZh = validateHotkeySet(
        HotkeyBindingSet{"F1", "F1", "Shift+F3"}, ResolvedLanguage::SimplifiedChinese);
    ok &= expect(!dupZh.ok && isValidUtf8(dupZh.errorMessage) &&
                     containsNonAscii(dupZh.errorMessage) &&
                     dupZh.errorMessage.find("F1") != std::string::npos,
                 "Chinese global hotkey duplicate error must be localized UTF-8 preserving 'F1'");

    const auto reservedZh = validateCaptureShortcutSet(
        CaptureShortcutSet{"Ctrl+O", "."}, ResolvedLanguage::SimplifiedChinese);
    ok &= expect(!reservedZh.ok && isValidUtf8(reservedZh.errorMessage) &&
                     containsNonAscii(reservedZh.errorMessage) &&
                     reservedZh.errorMessage.find("Ctrl+O") != std::string::npos,
                 "Chinese capture shortcut reserved error must be localized UTF-8 preserving 'Ctrl+O'");

    ok &= expect(formatHistoryBadgeHint(",", ".", ResolvedLanguage::SimplifiedChinese) == "(, / .)",
                 "Dual history badge hint stays universal '(, / .)' in Chinese");
    const std::string prevOnlyZh =
        formatHistoryBadgeHint(",", "", ResolvedLanguage::SimplifiedChinese);
    ok &= expect(isValidUtf8(prevOnlyZh) && containsNonAscii(prevOnlyZh) &&
                     prevOnlyZh.find(',') != std::string::npos,
                 "Single-sided Prev history badge hint must localize in Chinese");
    const std::string nextOnlyZh =
        formatHistoryBadgeHint("", ".", ResolvedLanguage::SimplifiedChinese);
    ok &= expect(isValidUtf8(nextOnlyZh) && containsNonAscii(nextOnlyZh) &&
                     nextOnlyZh.find('.') != std::string::npos,
                 "Single-sided Next history badge hint must localize in Chinese");

    return ok;
}

bool testAppSettingsLanguagePersistence() {
    const auto uniqueSuffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto tempRoot =
        std::filesystem::temp_directory_path() / ("aidiediepaste_p2_i18n_" + uniqueSuffix);

    bool ok = true;
    try {
        std::filesystem::create_directories(tempRoot);
        const auto exeDir = tempRoot / "app";
        const auto fallbackRoot = tempRoot / "fallback";
        std::filesystem::create_directories(exeDir);

        const auto loc = resolveConfigLocation(exeDir, fallbackRoot);

        // 1. Default is Auto and written under [General]\nlanguage=auto (NOT [%General])
        {
            AppSettings settings(loc);
            ok &= expect(settings.uiLanguage() == LanguagePreference::Auto,
                         "Fresh AppSettings must default uiLanguage to Auto");
        }
        {
            std::ifstream in(loc.settingsFile, std::ios::binary);
            std::ostringstream ss;
            ss << in.rdbuf();
            const std::string iniText = ss.str();
            ok &= expect(iniText.find("[General]") != std::string::npos,
                         "settings.ini must contain [General] section");
            ok &= expect(iniText.find("[%General]") == std::string::npos,
                         "settings.ini must NOT contain escaped [%General] section");
            ok &= expect(iniText.find("language=auto") != std::string::npos,
                         "settings.ini must persist default language=auto under [General]");
        }

        // 2. Round-trip English -> SimplifiedChinese -> Auto
        {
            AppSettings s(loc);
            s.setUiLanguage(LanguagePreference::English);
        }
        {
            AppSettings reloaded(loc);
            ok &= expect(reloaded.uiLanguage() == LanguagePreference::English,
                         "Reloaded uiLanguage must be English");
            reloaded.setUiLanguage(LanguagePreference::SimplifiedChinese);
        }
        {
            AppSettings reloaded(loc);
            ok &= expect(reloaded.uiLanguage() == LanguagePreference::SimplifiedChinese,
                         "Reloaded uiLanguage must be SimplifiedChinese");
            reloaded.setUiLanguage(LanguagePreference::Auto);
        }
        {
            AppSettings reloaded(loc);
            ok &= expect(reloaded.uiLanguage() == LanguagePreference::Auto,
                         "Reloaded uiLanguage must be Auto");
        }
    } catch (const std::exception& ex) {
        std::cerr << "Exception during testAppSettingsLanguagePersistence: " << ex.what() << '\n';
        ok = false;
    }

    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
    return ok;
}

bool testColorPickerI18nEntries() {
    bool ok = true;

    const std::array<TextKey, 8> p3Keys = {{
        TextKey::TrayColorPicker,
        TextKey::CaptureReservedColorPicker,
        TextKey::StyleCustomColorEyedropperTooltip,
        TextKey::ColorPickerHintCapture,
        TextKey::ColorPickerHintStandalone,
        TextKey::ColorPickerHintEyedropper,
        TextKey::ColorPickerCopiedTitle,
        TextKey::ColorPickerCopiedMessage,
    }};
    for (const TextKey key : p3Keys) {
        const auto en = lookupText(key, ResolvedLanguage::English);
        const auto zh = lookupText(key, ResolvedLanguage::SimplifiedChinese);
        ok &= expect(!en.empty() && !zh.empty() && containsNonAscii(zh),
                     "Every P3 Color Picker TextKey must have non-empty EN and Simplified Chinese strings");
    }

    const std::string copiedEn = formatText(
        lookupText(TextKey::ColorPickerCopiedMessage, ResolvedLanguage::English), {"#2563EB"});
    ok &= expect(copiedEn == "Copied #2563EB to clipboard.",
                 "EN ColorPickerCopiedMessage must substitute %1 cleanly");

    const std::string copiedZh = formatText(
        lookupText(TextKey::ColorPickerCopiedMessage, ResolvedLanguage::SimplifiedChinese),
        {"37, 99, 235"});
    ok &= expect(copiedZh.find("37, 99, 235") != std::string::npos &&
                     copiedZh.find("%1") == std::string::npos,
                 "ZH ColorPickerCopiedMessage must substitute %1 cleanly");

    // GuidePage1BodyHtml must preserve exact %1..%5 placeholders in both languages
    const auto g1En = countPlaceholders(lookupText(TextKey::GuidePage1BodyHtml, ResolvedLanguage::English));
    const auto g1Zh = countPlaceholders(
        lookupText(TextKey::GuidePage1BodyHtml, ResolvedLanguage::SimplifiedChinese));
    ok &= expect(g1En == g1Zh && g1En[0] == 1 && g1En[1] == 1 && g1En[2] == 1 && g1En[3] == 1 &&
                     g1En[4] == 1,
                 "GuidePage1BodyHtml must keep exact %1..%5 placeholder parity in EN and ZH");

    return ok;
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    bool ok = true;
    ok &= testLanguageResolution();
    ok &= testLanguageKeyRoundTrip();
    ok &= testTranslationCatalogCompletenessAndParity();
    ok &= testTrayTooltipFormatting();
    ok &= testFormatTextSinglePassAndLocalizedValidators();
    ok &= testAppSettingsLanguagePersistence();
    ok &= testColorPickerI18nEntries();

    if (!ok) {
        return EXIT_FAILURE;
    }

    std::cout << "All i18n tests passed (" << textKeyCount() << " catalog entries audited).\n";
    return EXIT_SUCCESS;
}
