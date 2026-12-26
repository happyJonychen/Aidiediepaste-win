#include "core/translation/TranslationProtocol.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QString>
#include <QUrl>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

namespace aidiediepaste::core {
namespace {

constexpr std::size_t kMaxErrorSnippetBytes = 220;

std::string_view trimAscii(std::string_view sv) noexcept {
    while (!sv.empty() && static_cast<unsigned char>(sv.front()) <= 0x20U) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && static_cast<unsigned char>(sv.back()) <= 0x20U) {
        sv.remove_suffix(1);
    }
    return sv;
}

std::string toLowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

bool endsWithIgnoreCase(std::string_view text, std::string_view suffix) noexcept {
    if (text.size() < suffix.size()) {
        return false;
    }
    const std::size_t offset = text.size() - suffix.size();
    for (std::size_t i = 0; i < suffix.size(); ++i) {
        const auto a = static_cast<unsigned char>(text[offset + i]);
        const auto b = static_cast<unsigned char>(suffix[i]);
        if (std::tolower(a) != std::tolower(b)) {
            return false;
        }
    }
    return true;
}

struct ParsedEndpointUrl {
    bool valid = false;
    bool isHttps = false;
    std::string schemeLower;
    std::string authority;
    std::string host;
    std::string path;
    std::string query;
};

bool isValidDomainOrIpv4Host(std::string_view host) noexcept {
    if (host.empty() || host.front() == '.' || host.back() == '.' ||
        host.front() == '-' || host.back() == '-') {
        return false;
    }
    bool prevDot = false;
    for (char ch : host) {
        const auto u = static_cast<unsigned char>(ch);
        const bool ok = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') ||
                        (u >= '0' && u <= '9') || ch == '.' || ch == '-';
        if (!ok) {
            return false;
        }
        if (ch == '.') {
            if (prevDot) {
                return false;
            }
            prevDot = true;
        } else {
            prevDot = false;
        }
    }
    return true;
}

bool isValidPort(std::string_view portStr) noexcept {
    if (portStr.empty() || portStr.size() > 5) {
        return false;
    }
    unsigned int port = 0;
    for (char ch : portStr) {
        if (ch < '0' || ch > '9') {
            return false;
        }
        port = port * 10U + static_cast<unsigned int>(ch - '0');
    }
    return port >= 1U && port <= 65535U;
}

ParsedEndpointUrl parseEndpointUrl(std::string_view url) {
    ParsedEndpointUrl result;
    if (url.empty()) {
        return result;
    }

    // Reject control characters, whitespace, backslashes, and URL fragments.
    for (char ch : url) {
        const auto u = static_cast<unsigned char>(ch);
        if (u <= 0x20U || u == 0x7FU || ch == '\\' || ch == '#') {
            return result;
        }
    }

    const std::size_t schemePos = url.find("://");
    if (schemePos == std::string_view::npos || schemePos == 0) {
        return result;
    }

    result.schemeLower = toLowerAscii(url.substr(0, schemePos));
    if (result.schemeLower == "https") {
        result.isHttps = true;
    } else if (result.schemeLower == "http") {
        result.isHttps = false;
    } else {
        return result;
    }

    const std::string_view rest = url.substr(schemePos + 3);
    if (rest.empty()) {
        return result;
    }

    // Split optional query (?...) before splitting authority/path.
    std::string_view authAndPath = rest;
    const std::size_t queryPos = rest.find('?');
    if (queryPos != std::string_view::npos) {
        authAndPath = rest.substr(0, queryPos);
        result.query = std::string(rest.substr(queryPos));
    }

    std::string_view authorityView = authAndPath;
    const std::size_t slashPos = authAndPath.find('/');
    if (slashPos != std::string_view::npos) {
        authorityView = authAndPath.substr(0, slashPos);
        result.path = std::string(authAndPath.substr(slashPos));
    }

    if (authorityView.empty()) {
        return result;
    }

    // Strictly reject embedded userinfo credentials (e.g. user:pass@host).
    if (authorityView.find('@') != std::string_view::npos) {
        return result;
    }

    result.authority = std::string(authorityView);

    if (authorityView.front() == '[') {
        const std::size_t closeBracket = authorityView.find(']');
        if (closeBracket == std::string_view::npos || closeBracket <= 1) {
            return result;
        }
        const std::string_view inner = authorityView.substr(1, closeBracket - 1);
        for (char ch : inner) {
            const bool isHexOrColon = (ch >= '0' && ch <= '9') ||
                                      (ch >= 'a' && ch <= 'f') ||
                                      (ch >= 'A' && ch <= 'F') || ch == ':';
            if (!isHexOrColon) {
                return result;
            }
        }
        result.host = std::string(authorityView.substr(0, closeBracket + 1));

        const std::string_view trailing = authorityView.substr(closeBracket + 1);
        if (!trailing.empty()) {
            if (trailing.front() != ':' || !isValidPort(trailing.substr(1))) {
                return result;
            }
        }
    } else {
        const std::size_t firstColon = authorityView.find(':');
        std::string_view hostView = authorityView;
        if (firstColon != std::string_view::npos) {
            // Multiple colons without brackets is invalid.
            if (authorityView.find(':', firstColon + 1) != std::string_view::npos) {
                return result;
            }
            hostView = authorityView.substr(0, firstColon);
            if (!isValidPort(authorityView.substr(firstColon + 1))) {
                return result;
            }
        }
        if (!isValidDomainOrIpv4Host(hostView)) {
            return result;
        }
        result.host = std::string(hostView);
    }

    if (!result.isHttps && !isLoopbackTranslationHost(result.host)) {
        return result;
    }

    result.valid = true;
    return result;
}

// Decodes one UTF-8 scalar value starting at utf8[index], advancing index by 1..4 bytes.
char32_t decodeNextUtf8Codepoint(std::string_view utf8, std::size_t& index) noexcept {
    const auto b0 = static_cast<unsigned char>(utf8[index]);
    if (b0 < 0x80U) {
        ++index;
        return static_cast<char32_t>(b0);
    }
    if ((b0 & 0xE0U) == 0xC0U && index + 1 < utf8.size()) {
        const auto b1 = static_cast<unsigned char>(utf8[index + 1]);
        if ((b1 & 0xC0U) == 0x80U) {
            index += 2;
            return (static_cast<char32_t>(b0 & 0x1FU) << 6) |
                   static_cast<char32_t>(b1 & 0x3FU);
        }
    } else if ((b0 & 0xF0U) == 0xE0U && index + 2 < utf8.size()) {
        const auto b1 = static_cast<unsigned char>(utf8[index + 1]);
        const auto b2 = static_cast<unsigned char>(utf8[index + 2]);
        if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U) {
            index += 3;
            return (static_cast<char32_t>(b0 & 0x0FU) << 12) |
                   (static_cast<char32_t>(b1 & 0x3FU) << 6) |
                   static_cast<char32_t>(b2 & 0x3FU);
        }
    } else if ((b0 & 0xF8U) == 0xF0U && index + 3 < utf8.size()) {
        const auto b1 = static_cast<unsigned char>(utf8[index + 1]);
        const auto b2 = static_cast<unsigned char>(utf8[index + 2]);
        const auto b3 = static_cast<unsigned char>(utf8[index + 3]);
        if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U && (b3 & 0xC0U) == 0x80U) {
            index += 4;
            return (static_cast<char32_t>(b0 & 0x07U) << 18) |
                   (static_cast<char32_t>(b1 & 0x3FU) << 12) |
                   (static_cast<char32_t>(b2 & 0x3FU) << 6) |
                   static_cast<char32_t>(b3 & 0x3FU);
        }
    }
    ++index;
    return 0xFFFD;
}

std::string_view openAiTargetLanguagePromptName(TranslationTargetLanguage lang) noexcept {
    switch (lang) {
    case TranslationTargetLanguage::SimplifiedChinese:
    case TranslationTargetLanguage::AutoZhEn:
        return "Simplified Chinese";
    case TranslationTargetLanguage::English:
        return "English";
    case TranslationTargetLanguage::Japanese:
        return "Japanese";
    case TranslationTargetLanguage::Korean:
        return "Korean";
    case TranslationTargetLanguage::French:
        return "French";
    case TranslationTargetLanguage::German:
        return "German";
    }
    return "Simplified Chinese";
}

std::string percentEncodeFormValue(std::string_view value) {
    const QByteArray raw(value.data(), static_cast<qsizetype>(value.size()));
    const QByteArray encoded = QUrl::toPercentEncoding(raw);
    return std::string(encoded.constData(), static_cast<std::size_t>(encoded.size()));
}

std::string trimOuterWhitespaceUtf8(std::string_view text) {
    const QString qstr = QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
    const QByteArray trimmed = qstr.trimmed().toUtf8();
    return std::string(trimmed.constData(), static_cast<std::size_t>(trimmed.size()));
}

std::string_view stripOptionalMarkdownCodeFence(std::string_view text) noexcept {
    std::string_view sv = trimAscii(text);
    if (sv.size() < 6 || sv.substr(0, 3) != "```") {
        return sv;
    }
    const std::size_t firstNewline = sv.find('\n');
    if (firstNewline == std::string_view::npos) {
        return sv;
    }
    const std::size_t closingFence = sv.rfind("```");
    if (closingFence == std::string_view::npos || closingFence <= firstNewline) {
        return sv;
    }
    return trimAscii(sv.substr(firstNewline + 1, closingFence - (firstNewline + 1)));
}

bool tryExtractStringArrayFromJson(std::string_view jsonText,
                                   std::size_t expectedCount,
                                   std::vector<std::string>& outItems) {
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(
        QByteArray(jsonText.data(), static_cast<qsizetype>(jsonText.size())), &err);
    if (err.error != QJsonParseError::NoError) {
        return false;
    }

    QJsonArray arr;
    if (doc.isObject()) {
        const QJsonObject obj = doc.object();
        if (obj.value(QStringLiteral("translations")).isArray()) {
            arr = obj.value(QStringLiteral("translations")).toArray();
        } else if (obj.value(QStringLiteral("results")).isArray()) {
            arr = obj.value(QStringLiteral("results")).toArray();
        } else if (obj.value(QStringLiteral("items")).isArray()) {
            arr = obj.value(QStringLiteral("items")).toArray();
        } else {
            return false;
        }
    } else if (doc.isArray()) {
        arr = doc.array();
    } else {
        return false;
    }

    if (static_cast<std::size_t>(arr.size()) != expectedCount) {
        return false;
    }

    std::vector<std::string> items;
    items.reserve(expectedCount);
    for (const QJsonValue& v : arr) {
        if (v.isString()) {
            items.push_back(trimOuterWhitespaceUtf8(v.toString().toStdString()));
        } else if (v.isObject()) {
            const QJsonObject itemObj = v.toObject();
            if (itemObj.value(QStringLiteral("text")).isString()) {
                items.push_back(
                    trimOuterWhitespaceUtf8(itemObj.value(QStringLiteral("text")).toString().toStdString()));
            } else if (itemObj.value(QStringLiteral("translation")).isString()) {
                items.push_back(trimOuterWhitespaceUtf8(
                    itemObj.value(QStringLiteral("translation")).toString().toStdString()));
            } else {
                return false;
            }
        } else {
            return false;
        }
    }

    outItems = std::move(items);
    return true;
}

bool tryParseNumberedLinesFallback(std::string_view content,
                                   std::size_t expectedCount,
                                   std::vector<std::string>& outItems) {
    if (expectedCount == 0) {
        return false;
    }

    struct IndexedEntry {
        std::size_t index = 0;
        std::string text;
    };
    std::vector<IndexedEntry> parsed;
    parsed.reserve(expectedCount);

    std::size_t pos = 0;
    while (pos < content.size()) {
        std::size_t nl = content.find('\n', pos);
        if (nl == std::string_view::npos) {
            nl = content.size();
        }
        std::string_view line = trimAscii(content.substr(pos, nl - pos));
        pos = (nl < content.size()) ? (nl + 1) : content.size();
        if (line.empty()) {
            continue;
        }

        // Match "[0] text", "[1] text", "0. text", "1. text", "1) text", or "0: text".
        std::size_t cursor = 0;
        bool bracketed = false;
        if (line[cursor] == '[') {
            bracketed = true;
            ++cursor;
        }
        const std::size_t numStart = cursor;
        while (cursor < line.size() && line[cursor] >= '0' && line[cursor] <= '9') {
            ++cursor;
        }
        if (cursor == numStart || cursor - numStart > 4U || cursor >= line.size()) {
            return false;
        }

        std::size_t numVal = 0;
        for (std::size_t k = numStart; k < cursor; ++k) {
            numVal = numVal * 10U + static_cast<std::size_t>(line[k] - '0');
        }

        if (bracketed) {
            if (line[cursor] != ']') {
                return false;
            }
            ++cursor;
            if (cursor < line.size() && (line[cursor] == ':' || line[cursor] == '.' || line[cursor] == '-')) {
                ++cursor;
            }
        } else {
            if (line[cursor] != '.' && line[cursor] != ')' && line[cursor] != ':') {
                return false;
            }
            ++cursor;
        }

        const std::string_view body = trimAscii(line.substr(cursor));
        parsed.push_back(IndexedEntry{numVal, trimOuterWhitespaceUtf8(body)});
    }

    if (parsed.size() != expectedCount) {
        return false;
    }

    // Accept contiguous 0-based [0..N-1] or 1-based [1..N].
    bool zeroBased = true;
    bool oneBased = true;
    for (std::size_t i = 0; i < expectedCount; ++i) {
        if (parsed[i].index != i) {
            zeroBased = false;
        }
        if (parsed[i].index != i + 1U) {
            oneBased = false;
        }
    }
    if (!zeroBased && !oneBased) {
        return false;
    }

    outItems.clear();
    outItems.reserve(expectedCount);
    for (auto& entry : parsed) {
        outItems.push_back(std::move(entry.text));
    }
    return true;
}

} // namespace

TranslationTargetLanguage resolveAutoTargetLanguage(std::string_view sourceText) {
    std::size_t cjkCount = 0;
    std::size_t latinCount = 0;
    std::size_t kanaCount = 0;
    std::size_t hangulCount = 0;

    std::size_t i = 0;
    while (i < sourceText.size()) {
        const char32_t cp = decodeNextUtf8Codepoint(sourceText, i);
        if ((cp >= 0x4E00U && cp <= 0x9FFFU) || (cp >= 0x3400U && cp <= 0x4DBFU) ||
            (cp >= 0xF900U && cp <= 0xFAFFU) || (cp >= 0x20000U && cp <= 0x2CEAFU)) {
            ++cjkCount;
        } else if ((cp >= 0x3040U && cp <= 0x30FFU) || (cp >= 0x31F0U && cp <= 0x31FFU)) {
            ++kanaCount;
        } else if ((cp >= 0xAC00U && cp <= 0xD7AFU) || (cp >= 0x1100U && cp <= 0x11FFU) ||
                   (cp >= 0x3130U && cp <= 0x318FU)) {
            ++hangulCount;
        } else if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') ||
                   (cp >= 0x00C0U && cp <= 0x024FU && cp != 0x00D7U && cp != 0x00F7U)) {
            ++latinCount;
        }
    }

    // Japanese Kana or Korean Hangul text translates to Simplified Chinese.
    if ((kanaCount + hangulCount) > 0 && (kanaCount + hangulCount) * 4 >= cjkCount) {
        return TranslationTargetLanguage::SimplifiedChinese;
    }
    // Predominantly Chinese (including mixed code + Chinese) translates to English.
    if (cjkCount > 0 && cjkCount * 3 >= latinCount) {
        return TranslationTargetLanguage::English;
    }
    return TranslationTargetLanguage::SimplifiedChinese;
}

TranslationTargetLanguage resolveEffectiveTargetLanguage(TranslationTargetLanguage requested,
                                                         std::string_view sourceText) {
    if (requested == TranslationTargetLanguage::AutoZhEn) {
        return resolveAutoTargetLanguage(sourceText);
    }
    return requested;
}

TranslationTargetLanguage resolveEffectiveBatchTargetLanguage(
    TranslationTargetLanguage requested,
    std::span<const std::string> sourceBlocks) {
    if (requested != TranslationTargetLanguage::AutoZhEn) {
        return requested;
    }
    std::string combined;
    std::size_t totalBytes = 0;
    for (const auto& block : sourceBlocks) {
        totalBytes += block.size() + 1U;
    }
    combined.reserve(totalBytes);
    for (const auto& block : sourceBlocks) {
        if (!combined.empty()) {
            combined.push_back('\n');
        }
        combined.append(block);
    }
    return resolveAutoTargetLanguage(combined);
}

std::string prepareMultilineBatchPayload(std::span<const std::string> sourceBlocks) {
    std::string payload;
    for (std::size_t i = 0; i < sourceBlocks.size(); ++i) {
        if (i > 0U) {
            payload.push_back('\n');
        }
        std::string singleLine;
        singleLine.reserve(sourceBlocks[i].size());
        bool prevSpace = false;
        for (const char ch : sourceBlocks[i]) {
            if (ch == '\r' || ch == '\n') {
                if (!singleLine.empty() && !prevSpace) {
                    singleLine.push_back(' ');
                    prevSpace = true;
                }
            } else {
                singleLine.push_back(ch);
                prevSpace = (ch == ' ');
            }
        }
        const std::string trimmed = trimOuterWhitespaceUtf8(singleLine);
        payload.append(trimmed.empty() ? std::string(" ") : trimmed);
    }
    return payload;
}

bool isLoopbackTranslationHost(std::string_view host) {
    const std::string lower = toLowerAscii(trimAscii(host));
    return lower == "localhost" || lower == "127.0.0.1" || lower == "[::1]" || lower == "::1";
}

bool isAllowedTranslationEndpointUrl(std::string_view url) {
    return parseEndpointUrl(url).valid;
}

bool isLoopbackEndpointUrl(std::string_view url) {
    const ParsedEndpointUrl parsed = parseEndpointUrl(trimAscii(url));
    return parsed.valid && isLoopbackTranslationHost(parsed.host);
}

std::string buildOpenAiChatCompletionsUrl(std::string_view baseUrl) {
    const std::string_view trimmed = trimAscii(baseUrl);
    ParsedEndpointUrl parsed = parseEndpointUrl(trimmed);
    if (!parsed.valid) {
        return {};
    }

    std::string path = parsed.path;
    while (!path.empty() && path.back() == '/') {
        path.pop_back();
    }

    if (endsWithIgnoreCase(path, "/chat/completions")) {
        // Keep user-supplied full chat/completions endpoint as-is.
    } else if (endsWithIgnoreCase(path, "/models")) {
        path.resize(path.size() - std::string_view("/models").size());
        path += "/chat/completions";
    } else if (path.empty()) {
        path = "/v1/chat/completions";
    } else {
        path += "/chat/completions";
    }

    const std::string finalUrl =
        parsed.schemeLower + "://" + parsed.authority + path + parsed.query;
    return isAllowedTranslationEndpointUrl(finalUrl) ? finalUrl : std::string{};
}

std::string buildOpenAiModelsUrl(std::string_view baseUrl) {
    const std::string_view trimmed = trimAscii(baseUrl);
    ParsedEndpointUrl parsed = parseEndpointUrl(trimmed);
    if (!parsed.valid) {
        return {};
    }

    std::string path = parsed.path;
    while (!path.empty() && path.back() == '/') {
        path.pop_back();
    }

    if (endsWithIgnoreCase(path, "/models")) {
        // Keep user-supplied /models endpoint as-is.
    } else if (endsWithIgnoreCase(path, "/chat/completions")) {
        path.resize(path.size() - std::string_view("/chat/completions").size());
        path += "/models";
    } else if (path.empty()) {
        path = "/v1/models";
    } else {
        path += "/models";
    }

    const std::string finalUrl =
        parsed.schemeLower + "://" + parsed.authority + path + parsed.query;
    return isAllowedTranslationEndpointUrl(finalUrl) ? finalUrl : std::string{};
}

std::string buildOpenAiChatRequestJson(std::string_view model,
                                       std::string_view sourceText,
                                       TranslationTargetLanguage effectiveTarget) {
    const std::string_view langName = openAiTargetLanguagePromptName(effectiveTarget);
    const std::string systemPrompt =
        std::string("You are a precise translator. Translate the user text into ") +
        std::string(langName) +
        ". Preserve line breaks, list formatting, and inline code identifiers. "
        "Output only the translated text with no explanations or markdown wrappers.";

    QJsonObject sysMsg;
    sysMsg.insert(QStringLiteral("role"), QStringLiteral("system"));
    sysMsg.insert(QStringLiteral("content"), QString::fromUtf8(systemPrompt.c_str(),
                                                               static_cast<qsizetype>(systemPrompt.size())));

    QJsonObject userMsg;
    userMsg.insert(QStringLiteral("role"), QStringLiteral("user"));
    userMsg.insert(QStringLiteral("content"),
                   QString::fromUtf8(sourceText.data(), static_cast<qsizetype>(sourceText.size())));

    QJsonArray messages;
    messages.append(sysMsg);
    messages.append(userMsg);

    QJsonObject root;
    root.insert(QStringLiteral("model"),
                QString::fromUtf8(model.data(), static_cast<qsizetype>(model.size())).trimmed());
    root.insert(QStringLiteral("messages"), messages);
    root.insert(QStringLiteral("temperature"), 0.1);
    root.insert(QStringLiteral("stream"), false);

    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

TranslationProtocolParseResult parseOpenAiChatResponseJson(std::string_view bodyUtf8) {
    TranslationProtocolParseResult out;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(
        QByteArray(bodyUtf8.data(), static_cast<qsizetype>(bodyUtf8.size())), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        out.errorDetail = sanitizeProtocolErrorSnippet(bodyUtf8);
        return out;
    }

    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("error"))) {
        const QJsonValue errVal = root.value(QStringLiteral("error"));
        QString message;
        QString code;
        QString type;
        if (errVal.isObject()) {
            const QJsonObject errObj = errVal.toObject();
            message = errObj.value(QStringLiteral("message")).toString();
            code = errObj.value(QStringLiteral("code")).toString();
            type = errObj.value(QStringLiteral("type")).toString();
        } else if (errVal.isString()) {
            message = errVal.toString();
        }
        const QString lowerCode = (code + QLatin1Char(' ') + type).toLower();
        out.providerErrorCode = code.toStdString();
        out.errorDetail = sanitizeProtocolErrorSnippet(message.toStdString());
        out.isAuthError = lowerCode.contains(QStringLiteral("invalid_api_key")) ||
                          lowerCode.contains(QStringLiteral("authentication")) ||
                          lowerCode.contains(QStringLiteral("unauthorized"));
        out.isRateLimitError = lowerCode.contains(QStringLiteral("rate_limit")) ||
                               lowerCode.contains(QStringLiteral("insufficient_quota"));
        return out;
    }

    const QJsonArray choices = root.value(QStringLiteral("choices")).toArray();
    if (choices.isEmpty() || !choices.first().isObject()) {
        out.errorDetail = "Missing choices in response";
        return out;
    }

    const QJsonObject firstChoice = choices.first().toObject();
    const QJsonObject message = firstChoice.value(QStringLiteral("message")).toObject();
    const QJsonValue contentVal = message.value(QStringLiteral("content"));

    std::string combined;
    if (contentVal.isString()) {
        combined = contentVal.toString().toStdString();
    } else if (contentVal.isArray()) {
        const QJsonArray parts = contentVal.toArray();
        for (const QJsonValue& partVal : parts) {
            if (partVal.isString()) {
                combined += partVal.toString().toStdString();
            } else if (partVal.isObject()) {
                const QJsonObject partObj = partVal.toObject();
                const QJsonValue textVal = partObj.value(QStringLiteral("text"));
                if (textVal.isString()) {
                    combined += textVal.toString().toStdString();
                }
            }
        }
    }

    out.translatedText = trimOuterWhitespaceUtf8(combined);
    if (out.translatedText.empty()) {
        out.errorDetail = "Empty translation content";
        return out;
    }

    out.ok = true;
    return out;
}

std::string buildOpenAiBatchChatRequestJson(std::string_view model,
                                            std::span<const std::string> sourceBlocks,
                                            TranslationTargetLanguage effectiveTarget) {
    const std::string_view langName = openAiTargetLanguagePromptName(effectiveTarget);
    const std::string systemPrompt =
        std::string("You are a precise UI and document translator. Translate every string in the "
                    "input JSON \"texts\" array into ") +
        std::string(langName) +
        ". Preserve exact array length (" + std::to_string(sourceBlocks.size()) +
        ") and order, keep code identifiers and numbers accurate, and return ONLY a valid JSON "
        "object of the exact form {\"translations\":[...]} with no markdown fences or extra text.";

    QJsonArray textsArr;
    for (const auto& block : sourceBlocks) {
        textsArr.append(QString::fromUtf8(block.data(), static_cast<qsizetype>(block.size())));
    }
    QJsonObject userPayload;
    userPayload.insert(QStringLiteral("texts"), textsArr);
    const QByteArray userBytes = QJsonDocument(userPayload).toJson(QJsonDocument::Compact);

    QJsonObject sysMsg;
    sysMsg.insert(QStringLiteral("role"), QStringLiteral("system"));
    sysMsg.insert(QStringLiteral("content"),
                  QString::fromUtf8(systemPrompt.data(),
                                    static_cast<qsizetype>(systemPrompt.size())));

    QJsonObject userMsg;
    userMsg.insert(QStringLiteral("role"), QStringLiteral("user"));
    userMsg.insert(QStringLiteral("content"), QString::fromUtf8(userBytes));

    QJsonArray messages;
    messages.append(sysMsg);
    messages.append(userMsg);

    QJsonObject root;
    root.insert(QStringLiteral("model"),
                QString::fromUtf8(model.data(), static_cast<qsizetype>(model.size())).trimmed());
    root.insert(QStringLiteral("messages"), messages);
    root.insert(QStringLiteral("temperature"), 0.1);
    root.insert(QStringLiteral("stream"), false);

    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

BatchTranslationProtocolParseResult parseOpenAiBatchChatResponseJson(std::string_view bodyUtf8,
                                                                     std::size_t expectedCount) {
    BatchTranslationProtocolParseResult out;
    if (expectedCount == 0) {
        out.errorDetail = "Expected count must be positive";
        return out;
    }

    const TranslationProtocolParseResult chatRes = parseOpenAiChatResponseJson(bodyUtf8);
    if (!chatRes.ok) {
        out.providerErrorCode = chatRes.providerErrorCode;
        out.errorDetail = chatRes.errorDetail;
        out.isAuthError = chatRes.isAuthError;
        out.isRateLimitError = chatRes.isRateLimitError;
        return out;
    }

    const std::string_view stripped = stripOptionalMarkdownCodeFence(chatRes.translatedText);

    // Tier 1: Direct JSON object {"translations":[...]} or bare JSON array [...]
    if (tryExtractStringArrayFromJson(stripped, expectedCount, out.translations)) {
        out.ok = true;
        return out;
    }

    // Tier 2: Embedded JSON object/array inside conversational wrapper text
    const std::size_t objStart = stripped.find('{');
    const std::size_t objEnd = stripped.rfind('}');
    if (objStart != std::string_view::npos && objEnd != std::string_view::npos && objEnd > objStart) {
        if (tryExtractStringArrayFromJson(
                stripped.substr(objStart, objEnd - objStart + 1U), expectedCount, out.translations)) {
            out.ok = true;
            return out;
        }
    }
    const std::size_t arrStart = stripped.find('[');
    const std::size_t arrEnd = stripped.rfind(']');
    if (arrStart != std::string_view::npos && arrEnd != std::string_view::npos && arrEnd > arrStart) {
        if (tryExtractStringArrayFromJson(
                stripped.substr(arrStart, arrEnd - arrStart + 1U), expectedCount, out.translations)) {
            out.ok = true;
            return out;
        }
    }

    // Tier 3: Numbered-line fallback ("[0] ...", "1. ...", "1) ...") for small local Ollama models
    if (tryParseNumberedLinesFallback(stripped, expectedCount, out.translations)) {
        out.ok = true;
        return out;
    }

    // Single-block graceful fallback: if a small local model output plain text without JSON wrapper
    if (expectedCount == 1U && !stripped.empty() && stripped.front() != '{' && stripped.front() != '[') {
        out.translations.push_back(trimOuterWhitespaceUtf8(stripped));
        out.ok = true;
        return out;
    }

    out.errorDetail = "Could not parse expected " + std::to_string(expectedCount) +
                      " batch translations from OpenAI response";
    return out;
}

OpenAiModelsParseResult parseOpenAiModelsResponseJson(std::string_view bodyUtf8) {
    OpenAiModelsParseResult out;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(
        QByteArray(bodyUtf8.data(), static_cast<qsizetype>(bodyUtf8.size())), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        out.errorDetail = sanitizeProtocolErrorSnippet(bodyUtf8);
        return out;
    }

    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("error"))) {
        const QJsonValue errVal = root.value(QStringLiteral("error"));
        QString message;
        QString code;
        if (errVal.isObject()) {
            const QJsonObject errObj = errVal.toObject();
            message = errObj.value(QStringLiteral("message")).toString();
            code = errObj.value(QStringLiteral("code")).toString().toLower();
        } else if (errVal.isString()) {
            message = errVal.toString();
        }
        out.errorDetail = sanitizeProtocolErrorSnippet(message.toStdString());
        out.isAuthError = code.contains(QStringLiteral("invalid_api_key")) ||
                          code.contains(QStringLiteral("auth"));
        return out;
    }

    if (!root.contains(QStringLiteral("data")) || !root.value(QStringLiteral("data")).isArray()) {
        out.errorDetail = "Missing models data array";
        return out;
    }

    const QJsonArray data = root.value(QStringLiteral("data")).toArray();
    std::vector<std::string> ids;
    ids.reserve(static_cast<std::size_t>(data.size()));
    for (const QJsonValue& item : data) {
        if (!item.isObject()) {
            continue;
        }
        const QString id = item.toObject().value(QStringLiteral("id")).toString().trimmed();
        if (!id.isEmpty()) {
            ids.push_back(id.toStdString());
        }
    }

    std::sort(ids.begin(), ids.end(), [](const std::string& a, const std::string& b) {
        const std::string la = toLowerAscii(a);
        const std::string lb = toLowerAscii(b);
        return la == lb ? a < b : la < lb;
    });
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());

    out.models = std::move(ids);
    out.ok = true;
    return out;
}

std::string computeYoudaoInput(std::string_view utf8Text) {
    // Track byte start offset of each Unicode codepoint so truncation strictly uses
    // codepoint count (never UTF-8 byte length).
    std::vector<std::size_t> cpStarts;
    cpStarts.reserve(utf8Text.size());

    std::size_t idx = 0;
    while (idx < utf8Text.size()) {
        cpStarts.push_back(idx);
        (void)decodeNextUtf8Codepoint(utf8Text, idx);
    }

    const std::size_t cpCount = cpStarts.size();
    if (cpCount <= 20) {
        return std::string(utf8Text);
    }

    const std::size_t first10EndByte = cpStarts[10];
    const std::size_t last10StartByte = cpStarts[cpCount - 10];

    std::string out;
    out.reserve(first10EndByte + 16 + (utf8Text.size() - last10StartByte));
    out.append(utf8Text.substr(0, first10EndByte));
    out.append(std::to_string(cpCount));
    out.append(utf8Text.substr(last10StartByte));
    return out;
}

std::string buildYoudaoSignPlaintext(std::string_view appKey,
                                     std::string_view rawSourceTextUtf8,
                                     std::string_view salt,
                                     std::string_view curtimeSec,
                                     std::string_view appSecret) {
    // Safeguard 2: hash raw un-encoded UTF-8 text (never percent-encoded).
    const std::string input = computeYoudaoInput(rawSourceTextUtf8);
    std::string plaintext;
    plaintext.reserve(appKey.size() + input.size() + salt.size() + curtimeSec.size() +
                      appSecret.size());
    plaintext.append(appKey);
    plaintext.append(input);
    plaintext.append(salt);
    plaintext.append(curtimeSec);
    plaintext.append(appSecret);
    return plaintext;
}

std::string_view youdaoTargetLanguageCode(TranslationTargetLanguage effectiveTarget) {
    switch (effectiveTarget) {
    case TranslationTargetLanguage::SimplifiedChinese:
    case TranslationTargetLanguage::AutoZhEn:
        return "zh-CHS";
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
    return "zh-CHS";
}

std::string buildYoudaoFormBody(std::string_view rawSourceTextUtf8,
                                TranslationTargetLanguage effectiveTarget,
                                std::string_view appKey,
                                std::string_view salt,
                                std::string_view curtimeSec,
                                std::string_view signSha256Hex) {
    // Safeguard 2: percent-encoding applied strictly when assembling POST form body.
    std::string body;
    body.reserve(rawSourceTextUtf8.size() * 2 + 192);
    body += "q=";
    body += percentEncodeFormValue(rawSourceTextUtf8);
    body += "&from=auto&to=";
    body += percentEncodeFormValue(youdaoTargetLanguageCode(effectiveTarget));
    body += "&appKey=";
    body += percentEncodeFormValue(appKey);
    body += "&salt=";
    body += percentEncodeFormValue(salt);
    body += "&sign=";
    body += percentEncodeFormValue(signSha256Hex);
    body += "&signType=v3&curtime=";
    body += percentEncodeFormValue(curtimeSec);
    return body;
}

TranslationProtocolParseResult parseYoudaoResponseJson(std::string_view bodyUtf8) {
    TranslationProtocolParseResult out;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(
        QByteArray(bodyUtf8.data(), static_cast<qsizetype>(bodyUtf8.size())), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        out.errorDetail = sanitizeProtocolErrorSnippet(bodyUtf8);
        return out;
    }

    const QJsonObject root = doc.object();
    const QJsonValue codeVal = root.value(QStringLiteral("errorCode"));
    const QString errorCode = codeVal.isString()
                                  ? codeVal.toString().trimmed()
                                  : (codeVal.isDouble() ? QString::number(codeVal.toInt())
                                                        : QString());
    if (errorCode != QStringLiteral("0")) {
        out.providerErrorCode = errorCode.toStdString();
        out.isAuthError = (errorCode == QStringLiteral("108") ||
                           errorCode == QStringLiteral("110") ||
                           errorCode == QStringLiteral("111") ||
                           errorCode == QStringLiteral("202"));
        out.isRateLimitError = (errorCode == QStringLiteral("411") ||
                                errorCode == QStringLiteral("412"));
        out.errorDetail = out.providerErrorCode.empty()
                              ? std::string("Invalid Youdao response")
                              : ("Youdao errorCode " + out.providerErrorCode);
        return out;
    }

    const QJsonArray translations = root.value(QStringLiteral("translation")).toArray();
    std::string joined;
    for (qsizetype i = 0; i < translations.size(); ++i) {
        if (!translations.at(i).isString()) {
            continue;
        }
        if (!joined.empty()) {
            joined.push_back('\n');
        }
        joined += translations.at(i).toString().toStdString();
    }

    out.translatedText = trimOuterWhitespaceUtf8(joined);
    if (out.translatedText.empty()) {
        out.errorDetail = "Empty Youdao translation";
        return out;
    }

    out.ok = true;
    return out;
}

BatchTranslationProtocolParseResult parseYoudaoBatchResponseJson(std::string_view bodyUtf8,
                                                                 std::size_t expectedCount) {
    BatchTranslationProtocolParseResult out;
    if (expectedCount == 0) {
        out.errorDetail = "Expected count must be positive";
        return out;
    }

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(
        QByteArray(bodyUtf8.data(), static_cast<qsizetype>(bodyUtf8.size())), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        out.errorDetail = sanitizeProtocolErrorSnippet(bodyUtf8);
        return out;
    }

    const QJsonObject root = doc.object();
    const QJsonValue codeVal = root.value(QStringLiteral("errorCode"));
    const QString errorCode = codeVal.isString()
                                  ? codeVal.toString().trimmed()
                                  : (codeVal.isDouble() ? QString::number(codeVal.toInt())
                                                        : QString());
    if (errorCode != QStringLiteral("0")) {
        out.providerErrorCode = errorCode.toStdString();
        out.isAuthError = (errorCode == QStringLiteral("108") ||
                           errorCode == QStringLiteral("110") ||
                           errorCode == QStringLiteral("111") ||
                           errorCode == QStringLiteral("202"));
        out.isRateLimitError = (errorCode == QStringLiteral("411") ||
                                errorCode == QStringLiteral("412"));
        out.errorDetail = out.providerErrorCode.empty()
                              ? std::string("Invalid Youdao response")
                              : ("Youdao errorCode " + out.providerErrorCode);
        return out;
    }

    const QJsonArray translations = root.value(QStringLiteral("translation")).toArray();
    if (static_cast<std::size_t>(translations.size()) == expectedCount) {
        out.translations.reserve(expectedCount);
        for (qsizetype i = 0; i < translations.size(); ++i) {
            if (!translations.at(i).isString()) {
                out.translations.clear();
                out.errorDetail = "Non-string Youdao batch entry";
                return out;
            }
            out.translations.push_back(
                trimOuterWhitespaceUtf8(translations.at(i).toString().toStdString()));
        }
        out.ok = true;
        return out;
    }

    if (translations.size() == 1 && translations.first().isString()) {
        const std::string raw = translations.first().toString().toStdString();
        std::vector<std::string> lines;
        std::size_t start = 0;
        while (start <= raw.size()) {
            std::size_t nl = raw.find('\n', start);
            if (nl == std::string::npos) {
                nl = raw.size();
            }
            std::string_view piece(raw.data() + start, nl - start);
            if (!piece.empty() && piece.back() == '\r') {
                piece.remove_suffix(1);
            }
            lines.push_back(trimOuterWhitespaceUtf8(piece));
            if (nl == raw.size()) {
                break;
            }
            start = nl + 1U;
        }
        // Trim a single trailing empty line if provider appended a final newline.
        if (lines.size() == expectedCount + 1U && lines.back().empty()) {
            lines.pop_back();
        }
        if (lines.size() == expectedCount) {
            out.translations = std::move(lines);
            out.ok = true;
            return out;
        }
    }

    out.errorDetail = "Youdao batch line count mismatch (expected " +
                      std::to_string(expectedCount) + ")";
    return out;
}

std::string buildBaiduSignPlaintext(std::string_view appId,
                                    std::string_view rawSourceTextUtf8,
                                    std::string_view salt,
                                    std::string_view secretKey) {
    // Safeguard 2: hash raw un-encoded UTF-8 text (never percent-encoded).
    std::string plaintext;
    plaintext.reserve(appId.size() + rawSourceTextUtf8.size() + salt.size() + secretKey.size());
    plaintext.append(appId);
    plaintext.append(rawSourceTextUtf8);
    plaintext.append(salt);
    plaintext.append(secretKey);
    return plaintext;
}

std::string_view baiduTargetLanguageCode(TranslationTargetLanguage effectiveTarget) {
    switch (effectiveTarget) {
    case TranslationTargetLanguage::SimplifiedChinese:
    case TranslationTargetLanguage::AutoZhEn:
        return "zh";
    case TranslationTargetLanguage::English:
        return "en";
    case TranslationTargetLanguage::Japanese:
        return "jp";
    case TranslationTargetLanguage::Korean:
        return "kor";
    case TranslationTargetLanguage::French:
        return "fra";
    case TranslationTargetLanguage::German:
        return "de";
    }
    return "zh";
}

std::string buildBaiduFormBody(std::string_view rawSourceTextUtf8,
                               TranslationTargetLanguage effectiveTarget,
                               std::string_view appId,
                               std::string_view salt,
                               std::string_view signMd5Hex) {
    // Safeguard 2: percent-encoding applied strictly when assembling POST form body.
    std::string body;
    body.reserve(rawSourceTextUtf8.size() * 2 + 160);
    body += "q=";
    body += percentEncodeFormValue(rawSourceTextUtf8);
    body += "&from=auto&to=";
    body += percentEncodeFormValue(baiduTargetLanguageCode(effectiveTarget));
    body += "&appid=";
    body += percentEncodeFormValue(appId);
    body += "&salt=";
    body += percentEncodeFormValue(salt);
    body += "&sign=";
    body += percentEncodeFormValue(signMd5Hex);
    return body;
}

TranslationProtocolParseResult parseBaiduResponseJson(std::string_view bodyUtf8) {
    TranslationProtocolParseResult out;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(
        QByteArray(bodyUtf8.data(), static_cast<qsizetype>(bodyUtf8.size())), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        out.errorDetail = sanitizeProtocolErrorSnippet(bodyUtf8);
        return out;
    }

    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("error_code"))) {
        const QJsonValue codeVal = root.value(QStringLiteral("error_code"));
        const QString code = codeVal.isString()
                                 ? codeVal.toString().trimmed()
                                 : (codeVal.isDouble() ? QString::number(codeVal.toInt())
                                                       : QString());
        if (!code.isEmpty() && code != QStringLiteral("52000")) {
            out.providerErrorCode = code.toStdString();
            out.isAuthError = (code == QStringLiteral("52003") ||
                               code == QStringLiteral("54001"));
            out.isRateLimitError = (code == QStringLiteral("54003") ||
                                    code == QStringLiteral("54005"));
            const QString msg = root.value(QStringLiteral("error_msg")).toString().trimmed();
            if (!msg.isEmpty()) {
                out.errorDetail = sanitizeProtocolErrorSnippet(
                    code.toStdString() + ": " + msg.toStdString());
            } else {
                out.errorDetail = "Baidu error_code " + out.providerErrorCode;
            }
            return out;
        }
    }

    const QJsonArray results = root.value(QStringLiteral("trans_result")).toArray();
    std::string joined;
    for (qsizetype i = 0; i < results.size(); ++i) {
        if (!results.at(i).isObject()) {
            continue;
        }
        const QJsonValue dstVal = results.at(i).toObject().value(QStringLiteral("dst"));
        if (!dstVal.isString()) {
            continue;
        }
        if (i > 0) {
            joined.push_back('\n');
        }
        joined += dstVal.toString().toStdString();
    }

    out.translatedText = trimOuterWhitespaceUtf8(joined);
    if (out.translatedText.empty()) {
        out.errorDetail = "Empty Baidu translation";
        return out;
    }

    out.ok = true;
    return out;
}

BatchTranslationProtocolParseResult parseBaiduBatchResponseJson(std::string_view bodyUtf8,
                                                                std::size_t expectedCount) {
    BatchTranslationProtocolParseResult out;
    if (expectedCount == 0) {
        out.errorDetail = "Expected count must be positive";
        return out;
    }

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(
        QByteArray(bodyUtf8.data(), static_cast<qsizetype>(bodyUtf8.size())), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        out.errorDetail = sanitizeProtocolErrorSnippet(bodyUtf8);
        return out;
    }

    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("error_code"))) {
        const QJsonValue codeVal = root.value(QStringLiteral("error_code"));
        const QString code = codeVal.isString()
                                 ? codeVal.toString().trimmed()
                                 : (codeVal.isDouble() ? QString::number(codeVal.toInt())
                                                       : QString());
        if (!code.isEmpty() && code != QStringLiteral("52000")) {
            out.providerErrorCode = code.toStdString();
            out.isAuthError = (code == QStringLiteral("52003") ||
                               code == QStringLiteral("54001"));
            out.isRateLimitError = (code == QStringLiteral("54003") ||
                                    code == QStringLiteral("54005"));
            const QString msg = root.value(QStringLiteral("error_msg")).toString().trimmed();
            out.errorDetail = !msg.isEmpty()
                                  ? sanitizeProtocolErrorSnippet(
                                        code.toStdString() + ": " + msg.toStdString())
                                  : ("Baidu error_code " + out.providerErrorCode);
            return out;
        }
    }

    const QJsonArray results = root.value(QStringLiteral("trans_result")).toArray();
    if (static_cast<std::size_t>(results.size()) != expectedCount) {
        out.errorDetail = "Baidu batch trans_result count mismatch (expected " +
                          std::to_string(expectedCount) + ", got " +
                          std::to_string(results.size()) + ")";
        return out;
    }

    out.translations.reserve(expectedCount);
    for (qsizetype i = 0; i < results.size(); ++i) {
        if (!results.at(i).isObject()) {
            out.translations.clear();
            out.errorDetail = "Malformed Baidu trans_result item";
            return out;
        }
        const QJsonValue dstVal = results.at(i).toObject().value(QStringLiteral("dst"));
        if (!dstVal.isString()) {
            out.translations.clear();
            out.errorDetail = "Missing dst in Baidu trans_result";
            return out;
        }
        out.translations.push_back(trimOuterWhitespaceUtf8(dstVal.toString().toStdString()));
    }

    out.ok = true;
    return out;
}

std::string resolveDeepLEndpointUrl(std::string_view authKey) {
    const std::string_view trimmed = trimAscii(authKey);
    if (endsWithIgnoreCase(trimmed, ":fx")) {
        return std::string(kDeepLFreeEndpointUrl);
    }
    return std::string(kDeepLProEndpointUrl);
}

std::string_view deepLTargetLanguageCode(TranslationTargetLanguage effectiveTarget) {
    switch (effectiveTarget) {
    case TranslationTargetLanguage::SimplifiedChinese:
    case TranslationTargetLanguage::AutoZhEn:
        return "ZH-HANS";
    case TranslationTargetLanguage::English:
        return "EN";
    case TranslationTargetLanguage::Japanese:
        return "JA";
    case TranslationTargetLanguage::Korean:
        return "KO";
    case TranslationTargetLanguage::French:
        return "FR";
    case TranslationTargetLanguage::German:
        return "DE";
    }
    return "ZH-HANS";
}

std::string buildDeepLRequestJson(std::string_view sourceText,
                                  TranslationTargetLanguage effectiveTarget) {
    QJsonArray texts;
    texts.append(QString::fromUtf8(sourceText.data(), static_cast<qsizetype>(sourceText.size())));

    const std::string_view langCode = deepLTargetLanguageCode(effectiveTarget);
    QJsonObject root;
    root.insert(QStringLiteral("text"), texts);
    root.insert(QStringLiteral("target_lang"),
                QString::fromLatin1(langCode.data(), static_cast<qsizetype>(langCode.size())));

    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

TranslationProtocolParseResult parseDeepLResponseJson(std::string_view bodyUtf8) {
    TranslationProtocolParseResult out;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(
        QByteArray(bodyUtf8.data(), static_cast<qsizetype>(bodyUtf8.size())), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        out.errorDetail = sanitizeProtocolErrorSnippet(bodyUtf8);
        return out;
    }

    const QJsonObject root = doc.object();
    const QJsonArray translations = root.value(QStringLiteral("translations")).toArray();
    if (translations.isEmpty()) {
        const QString msg = root.value(QStringLiteral("message")).toString().trimmed();
        out.errorDetail = sanitizeProtocolErrorSnippet(
            msg.isEmpty() ? std::string("Empty DeepL translation") : msg.toStdString());
        return out;
    }

    std::string joined;
    for (qsizetype i = 0; i < translations.size(); ++i) {
        if (!translations.at(i).isObject()) {
            continue;
        }
        const QJsonValue textVal = translations.at(i).toObject().value(QStringLiteral("text"));
        if (!textVal.isString()) {
            continue;
        }
        if (!joined.empty()) {
            joined.push_back('\n');
        }
        joined += textVal.toString().toStdString();
    }

    out.translatedText = trimOuterWhitespaceUtf8(joined);
    if (out.translatedText.empty()) {
        out.errorDetail = "Empty DeepL translation";
        return out;
    }

    out.ok = true;
    return out;
}

std::string buildDeepLBatchRequestJson(std::span<const std::string> sourceBlocks,
                                       TranslationTargetLanguage effectiveTarget) {
    QJsonArray texts;
    for (const auto& block : sourceBlocks) {
        texts.append(QString::fromUtf8(block.data(), static_cast<qsizetype>(block.size())));
    }

    const std::string_view langCode = deepLTargetLanguageCode(effectiveTarget);
    QJsonObject root;
    root.insert(QStringLiteral("text"), texts);
    root.insert(QStringLiteral("target_lang"),
                QString::fromLatin1(langCode.data(), static_cast<qsizetype>(langCode.size())));

    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

BatchTranslationProtocolParseResult parseDeepLBatchResponseJson(std::string_view bodyUtf8,
                                                                std::size_t expectedCount) {
    BatchTranslationProtocolParseResult out;
    if (expectedCount == 0) {
        out.errorDetail = "Expected count must be positive";
        return out;
    }

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(
        QByteArray(bodyUtf8.data(), static_cast<qsizetype>(bodyUtf8.size())), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        out.errorDetail = sanitizeProtocolErrorSnippet(bodyUtf8);
        return out;
    }

    const QJsonObject root = doc.object();
    const QJsonArray translations = root.value(QStringLiteral("translations")).toArray();
    if (static_cast<std::size_t>(translations.size()) != expectedCount) {
        const QString msg = root.value(QStringLiteral("message")).toString().trimmed();
        out.errorDetail = !msg.isEmpty()
                              ? sanitizeProtocolErrorSnippet(msg.toStdString())
                              : ("DeepL batch count mismatch (expected " +
                                 std::to_string(expectedCount) + ", got " +
                                 std::to_string(translations.size()) + ")");
        return out;
    }

    out.translations.reserve(expectedCount);
    for (qsizetype i = 0; i < translations.size(); ++i) {
        if (!translations.at(i).isObject()) {
            out.translations.clear();
            out.errorDetail = "Malformed DeepL translation item";
            return out;
        }
        const QJsonValue textVal = translations.at(i).toObject().value(QStringLiteral("text"));
        if (!textVal.isString()) {
            out.translations.clear();
            out.errorDetail = "Missing text in DeepL batch item";
            return out;
        }
        out.translations.push_back(trimOuterWhitespaceUtf8(textVal.toString().toStdString()));
    }

    out.ok = true;
    return out;
}

std::string sanitizeProtocolErrorSnippet(std::string_view text) {
    std::string out;
    out.reserve(std::min(text.size(), kMaxErrorSnippetBytes));
    bool prevSpace = false;
    for (char ch : text) {
        const auto u = static_cast<unsigned char>(ch);
        if (u < 0x20U || u == 0x7FU) {
            if (!out.empty() && !prevSpace) {
                out.push_back(' ');
                prevSpace = true;
            }
            continue;
        }
        if (ch == ' ') {
            if (!out.empty() && !prevSpace) {
                out.push_back(' ');
                prevSpace = true;
            }
            continue;
        }
        if (out.size() >= kMaxErrorSnippetBytes) {
            // Avoid splitting a multi-byte UTF-8 sequence at the truncation boundary.
            while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0U) == 0x80U) {
                out.pop_back();
            }
            if (!out.empty() && (static_cast<unsigned char>(out.back()) & 0x80U) != 0U) {
                out.pop_back();
            }
            out += "...";
            break;
        }
        out.push_back(ch);
        prevSpace = false;
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

} // namespace aidiediepaste::core
