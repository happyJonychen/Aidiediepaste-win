#pragma once

#include <array>
#include <string>
#include <string_view>

namespace aidiediepaste::core {

enum class TranslationProvider {
    OpenAiCompatible,
    Youdao,
    Baidu,
    DeepL,
};

enum class OpenAiPreset {
    DeepSeek,
    Qwen,
    ZhipuGlm,
    OpenAi,
    OllamaLocal,
    LmStudioLocal,
    Custom,
};

enum class TranslationTargetLanguage {
    AutoZhEn,
    SimplifiedChinese,
    English,
    Japanese,
    Korean,
    French,
    German,
};

struct OpenAiPresetInfo {
    OpenAiPreset preset = OpenAiPreset::DeepSeek;
    std::string_view key = "deepseek";
    std::string_view defaultBaseUrl = "https://api.deepseek.com/v1";
    std::string_view defaultModel = "deepseek-chat";
    bool apiKeyOptional = false;
};

inline constexpr std::array<OpenAiPresetInfo, 7> kOpenAiPresetTable = {{
    {OpenAiPreset::DeepSeek,
     "deepseek",
     "https://api.deepseek.com/v1",
     "deepseek-chat",
     false},
    {OpenAiPreset::Qwen,
     "qwen",
     "https://dashscope.aliyuncs.com/compatible-mode/v1",
     "qwen-plus",
     false},
    {OpenAiPreset::ZhipuGlm,
     "zhipu_glm",
     "https://open.bigmodel.cn/api/paas/v4",
     "glm-4-flash",
     false},
    {OpenAiPreset::OpenAi,
     "openai",
     "https://api.openai.com/v1",
     "gpt-4o-mini",
     false},
    {OpenAiPreset::OllamaLocal,
     "ollama_local",
     "http://127.0.0.1:11434/v1",
     "",
     true},
    {OpenAiPreset::LmStudioLocal,
     "lmstudio_local",
     "http://127.0.0.1:1234/v1",
     "",
     true},
    {OpenAiPreset::Custom,
     "custom",
     "",
     "",
     true},
}};

[[nodiscard]] constexpr OpenAiPresetInfo openAiPresetInfo(OpenAiPreset preset) noexcept {
    for (const auto& info : kOpenAiPresetTable) {
        if (info.preset == preset) {
            return info;
        }
    }
    return kOpenAiPresetTable.front();
}

[[nodiscard]] constexpr std::string_view translationProviderToKey(
    TranslationProvider provider) noexcept {
    switch (provider) {
    case TranslationProvider::OpenAiCompatible:
        return "openai_compatible";
    case TranslationProvider::Youdao:
        return "youdao";
    case TranslationProvider::Baidu:
        return "baidu";
    case TranslationProvider::DeepL:
        return "deepl";
    }
    return "openai_compatible";
}

[[nodiscard]] constexpr TranslationProvider translationProviderFromKey(
    std::string_view key) noexcept {
    if (key == "youdao") {
        return TranslationProvider::Youdao;
    }
    if (key == "baidu") {
        return TranslationProvider::Baidu;
    }
    if (key == "deepl") {
        return TranslationProvider::DeepL;
    }
    return TranslationProvider::OpenAiCompatible;
}

[[nodiscard]] constexpr std::string_view openAiPresetToKey(OpenAiPreset preset) noexcept {
    return openAiPresetInfo(preset).key;
}

[[nodiscard]] constexpr OpenAiPreset openAiPresetFromKey(std::string_view key) noexcept {
    for (const auto& info : kOpenAiPresetTable) {
        if (info.key == key) {
            return info.preset;
        }
    }
    return OpenAiPreset::DeepSeek;
}

[[nodiscard]] constexpr std::string_view translationTargetLanguageToKey(
    TranslationTargetLanguage lang) noexcept {
    switch (lang) {
    case TranslationTargetLanguage::AutoZhEn:
        return "auto_zh_en";
    case TranslationTargetLanguage::SimplifiedChinese:
        return "zh_CN";
    case TranslationTargetLanguage::English:
        return "en";
    case TranslationTargetLanguage::Japanese:
        return "ja";
    case TranslationTargetLanguage::Korean:
        return "ko";
    case TranslationTargetLanguage::French:
        return "fr";
    case TranslationTargetLanguage::German:
        return "de";
    }
    return "auto_zh_en";
}

[[nodiscard]] constexpr TranslationTargetLanguage translationTargetLanguageFromKey(
    std::string_view key) noexcept {
    if (key == "zh_CN" || key == "zh-CN" || key == "zh") {
        return TranslationTargetLanguage::SimplifiedChinese;
    }
    if (key == "en" || key == "EN") {
        return TranslationTargetLanguage::English;
    }
    if (key == "ja" || key == "JA") {
        return TranslationTargetLanguage::Japanese;
    }
    if (key == "ko" || key == "KO") {
        return TranslationTargetLanguage::Korean;
    }
    if (key == "fr" || key == "FR") {
        return TranslationTargetLanguage::French;
    }
    if (key == "de" || key == "DE") {
        return TranslationTargetLanguage::German;
    }
    return TranslationTargetLanguage::AutoZhEn;
}

// Portable stored translation settings under [Translation] in settings.ini.
// All *_Enc fields hold DPAPI-encrypted blobs ("dpapi:v1:<base64>") or empty string;
// plaintext secrets are NEVER stored in this struct or written to disk.
struct TranslationStoredSettings {
    TranslationProvider provider = TranslationProvider::OpenAiCompatible;
    TranslationTargetLanguage targetLanguage = TranslationTargetLanguage::AutoZhEn;

    OpenAiPreset openAiPreset = OpenAiPreset::DeepSeek;
    std::string openAiBaseUrl = std::string(openAiPresetInfo(OpenAiPreset::DeepSeek).defaultBaseUrl);
    std::string openAiModel = std::string(openAiPresetInfo(OpenAiPreset::DeepSeek).defaultModel);
    std::string openAiApiKeyEnc;

    std::string youdaoAppKey;
    std::string youdaoAppSecretEnc;

    std::string baiduAppId;
    std::string baiduSecretKeyEnc;

    std::string deepLAuthKeyEnc;

    [[nodiscard]] bool operator==(const TranslationStoredSettings&) const = default;
};

} // namespace aidiediepaste::core
