#pragma once

#include "core/translation/TranslationTypes.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aidiediepaste::core {

struct TranslationProtocolParseResult {
    bool ok = false;
    std::string translatedText;
    std::string providerErrorCode;
    std::string errorDetail;
    bool isAuthError = false;
    bool isRateLimitError = false;
};

struct BatchTranslationProtocolParseResult {
    bool ok = false;
    std::vector<std::string> translations;
    std::string providerErrorCode;
    std::string errorDetail;
    bool isAuthError = false;
    bool isRateLimitError = false;
};

struct OpenAiModelsParseResult {
    bool ok = false;
    std::vector<std::string> models;
    std::string errorDetail;
    bool isAuthError = false;
};

// Auto target language detection: predominantly Chinese -> English;
// English, Japanese, Korean, other languages, or digits/symbols -> Simplified Chinese.
[[nodiscard]] TranslationTargetLanguage resolveAutoTargetLanguage(std::string_view sourceText);

[[nodiscard]] TranslationTargetLanguage resolveEffectiveTargetLanguage(
    TranslationTargetLanguage requested,
    std::string_view sourceText);

// Resolves AutoZhEn ONCE across the combined text of all blocks so every overlay block
// translates into one consistent target language.
[[nodiscard]] TranslationTargetLanguage resolveEffectiveBatchTargetLanguage(
    TranslationTargetLanguage requested,
    std::span<const std::string> sourceBlocks);

// Normalizes internal newlines inside each block to a single space and joins all blocks with '\n'
// for single-call multiline batch APIs (Baidu Translate & Youdao AI Cloud v3).
[[nodiscard]] std::string prepareMultilineBatchPayload(std::span<const std::string> sourceBlocks);

// Transport security & OpenAI-compatible URL normalization.
[[nodiscard]] bool isLoopbackTranslationHost(std::string_view host);
[[nodiscard]] bool isAllowedTranslationEndpointUrl(std::string_view url);
[[nodiscard]] bool isLoopbackEndpointUrl(std::string_view url);

// Normalizes an OpenAI-compatible baseUrl into .../chat/completions or .../models
// while preserving any optional query string (e.g. ?api-version=...) and enforcing
// isAllowedTranslationEndpointUrl(). Returns empty string on invalid URL.
[[nodiscard]] std::string buildOpenAiChatCompletionsUrl(std::string_view baseUrl);
[[nodiscard]] std::string buildOpenAiModelsUrl(std::string_view baseUrl);

// OpenAI-compatible request/response protocol.
[[nodiscard]] std::string buildOpenAiChatRequestJson(std::string_view model,
                                                     std::string_view sourceText,
                                                     TranslationTargetLanguage effectiveTarget);
[[nodiscard]] TranslationProtocolParseResult parseOpenAiChatResponseJson(std::string_view bodyUtf8);
[[nodiscard]] std::string buildOpenAiBatchChatRequestJson(
    std::string_view model,
    std::span<const std::string> sourceBlocks,
    TranslationTargetLanguage effectiveTarget);
[[nodiscard]] BatchTranslationProtocolParseResult parseOpenAiBatchChatResponseJson(
    std::string_view bodyUtf8,
    std::size_t expectedCount);
[[nodiscard]] OpenAiModelsParseResult parseOpenAiModelsResponseJson(std::string_view bodyUtf8);

// Youdao AI Cloud v3 protocol (exact Unicode codepoint truncation; raw UTF-8 signing).
inline constexpr std::string_view kYoudaoTranslateEndpointUrl =
    "https://openapi.youdao.com/api";

[[nodiscard]] std::string computeYoudaoInput(std::string_view utf8Text);
[[nodiscard]] std::string buildYoudaoSignPlaintext(std::string_view appKey,
                                                   std::string_view rawSourceTextUtf8,
                                                   std::string_view salt,
                                                   std::string_view curtimeSec,
                                                   std::string_view appSecret);
[[nodiscard]] std::string_view youdaoTargetLanguageCode(TranslationTargetLanguage effectiveTarget);
[[nodiscard]] std::string buildYoudaoFormBody(std::string_view rawSourceTextUtf8,
                                              TranslationTargetLanguage effectiveTarget,
                                              std::string_view appKey,
                                              std::string_view salt,
                                              std::string_view curtimeSec,
                                              std::string_view signSha256Hex);
[[nodiscard]] TranslationProtocolParseResult parseYoudaoResponseJson(std::string_view bodyUtf8);
[[nodiscard]] BatchTranslationProtocolParseResult parseYoudaoBatchResponseJson(
    std::string_view bodyUtf8,
    std::size_t expectedCount);

// Baidu Translate protocol (raw UTF-8 MD5 signing; multiline trans_result joining).
inline constexpr std::string_view kBaiduTranslateEndpointUrl =
    "https://fanyi-api.baidu.com/api/trans/vip/translate";

[[nodiscard]] std::string buildBaiduSignPlaintext(std::string_view appId,
                                                  std::string_view rawSourceTextUtf8,
                                                  std::string_view salt,
                                                  std::string_view secretKey);
[[nodiscard]] std::string_view baiduTargetLanguageCode(TranslationTargetLanguage effectiveTarget);
[[nodiscard]] std::string buildBaiduFormBody(std::string_view rawSourceTextUtf8,
                                             TranslationTargetLanguage effectiveTarget,
                                             std::string_view appId,
                                             std::string_view salt,
                                             std::string_view signMd5Hex);
[[nodiscard]] TranslationProtocolParseResult parseBaiduResponseJson(std::string_view bodyUtf8);
[[nodiscard]] BatchTranslationProtocolParseResult parseBaiduBatchResponseJson(
    std::string_view bodyUtf8,
    std::size_t expectedCount);

// DeepL API v2 protocol (Free ":fx" vs Pro auto-routing).
inline constexpr std::string_view kDeepLFreeEndpointUrl =
    "https://api-free.deepl.com/v2/translate";
inline constexpr std::string_view kDeepLProEndpointUrl =
    "https://api.deepl.com/v2/translate";

[[nodiscard]] std::string resolveDeepLEndpointUrl(std::string_view authKey);
[[nodiscard]] std::string_view deepLTargetLanguageCode(TranslationTargetLanguage effectiveTarget);
[[nodiscard]] std::string buildDeepLRequestJson(std::string_view sourceText,
                                                TranslationTargetLanguage effectiveTarget);
[[nodiscard]] TranslationProtocolParseResult parseDeepLResponseJson(std::string_view bodyUtf8);
[[nodiscard]] std::string buildDeepLBatchRequestJson(std::span<const std::string> sourceBlocks,
                                                     TranslationTargetLanguage effectiveTarget);
[[nodiscard]] BatchTranslationProtocolParseResult parseDeepLBatchResponseJson(
    std::string_view bodyUtf8,
    std::size_t expectedCount);

// Sanitizes error snippets (single-line, bounded length) for safe UI display.
[[nodiscard]] std::string sanitizeProtocolErrorSnippet(std::string_view text);

} // namespace aidiediepaste::core
