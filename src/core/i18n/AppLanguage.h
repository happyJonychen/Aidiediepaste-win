#pragma once

#include <cctype>
#include <string>
#include <string_view>

namespace aidiediepaste::core {

enum class LanguagePreference {
    Auto,
    English,
    SimplifiedChinese,
};

enum class ResolvedLanguage {
    English,
    SimplifiedChinese,
};

[[nodiscard]] constexpr std::string_view languagePreferenceToKey(
    LanguagePreference pref) noexcept {
    switch (pref) {
    case LanguagePreference::Auto:
        return "auto";
    case LanguagePreference::English:
        return "en";
    case LanguagePreference::SimplifiedChinese:
        return "zh_CN";
    }
    return "auto";
}

[[nodiscard]] inline LanguagePreference languagePreferenceFromKey(std::string_view key) noexcept {
    std::size_t start = 0;
    while (start < key.size() && std::isspace(static_cast<unsigned char>(key[start])) != 0) {
        ++start;
    }
    std::size_t end = key.size();
    while (end > start && std::isspace(static_cast<unsigned char>(key[end - 1])) != 0) {
        --end;
    }

    std::string lower;
    lower.reserve(end - start);
    for (std::size_t i = start; i < end; ++i) {
        char ch = static_cast<char>(std::tolower(static_cast<unsigned char>(key[i])));
        if (ch == '-') {
            ch = '_';
        }
        lower.push_back(ch);
    }

    if (lower == "en" || lower == "en_us" || lower == "en_gb" || lower == "english") {
        return LanguagePreference::English;
    }
    if (lower == "zh" || lower == "zh_cn" || lower == "zh_hans" || lower == "zh_hans_cn" ||
        lower == "zh_sg" || lower == "zh_hans_sg") {
        return LanguagePreference::SimplifiedChinese;
    }
    return LanguagePreference::Auto;
}

[[nodiscard]] inline ResolvedLanguage resolveLanguage(LanguagePreference pref,
                                                      std::string_view systemLocaleName) noexcept {
    if (pref == LanguagePreference::English) {
        return ResolvedLanguage::English;
    }
    if (pref == LanguagePreference::SimplifiedChinese) {
        return ResolvedLanguage::SimplifiedChinese;
    }

    std::size_t start = 0;
    while (start < systemLocaleName.size() &&
           std::isspace(static_cast<unsigned char>(systemLocaleName[start])) != 0) {
        ++start;
    }
    const std::string_view trimmed = systemLocaleName.substr(start);
    if (trimmed.size() >= 2 &&
        (trimmed[0] == 'z' || trimmed[0] == 'Z') &&
        (trimmed[1] == 'h' || trimmed[1] == 'H') &&
        (trimmed.size() == 2 || trimmed[2] == '_' || trimmed[2] == '-')) {
        return ResolvedLanguage::SimplifiedChinese;
    }
    return ResolvedLanguage::English;
}

} // namespace aidiediepaste::core
