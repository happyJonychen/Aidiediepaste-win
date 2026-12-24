#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"
#include "core/translation/TranslationProtocol.h"
#include "core/translation/TranslationTypes.h"
#include "platform/windows/WinSecretProtector.h"
#include "platform/windows/WinTranslationService.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <sstream>
#include <string>

namespace {

using namespace aidiediepaste::core;
using namespace aidiediepaste::platform;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

bool testAutoTargetLanguageResolution() {
    bool ok = true;

    ok &= expect(resolveAutoTargetLanguage("你好世界，这是一段测试文本") ==
                     TranslationTargetLanguage::English,
                 "Pure Chinese text must auto-target English");
    ok &= expect(resolveAutoTargetLanguage("Hello world, this is a test sentence.") ==
                     TranslationTargetLanguage::SimplifiedChinese,
                 "Pure English text must auto-target Simplified Chinese");
    ok &= expect(resolveAutoTargetLanguage("调用 fetchData() 获取最新配置") ==
                     TranslationTargetLanguage::English,
                 "Mixed code + Chinese must auto-target English");
    ok &= expect(resolveAutoTargetLanguage(
                     "This is an English paragraph mentioning 中 only once.") ==
                     TranslationTargetLanguage::SimplifiedChinese,
                 "English prose with a stray Chinese character must auto-target Simplified Chinese");
    ok &= expect(resolveAutoTargetLanguage("日本語のテスト文章です") ==
                     TranslationTargetLanguage::SimplifiedChinese,
                 "Japanese Kana + Kanji must auto-target Simplified Chinese");
    ok &= expect(resolveAutoTargetLanguage("안녕하세요 세계입니다") ==
                     TranslationTargetLanguage::SimplifiedChinese,
                 "Korean Hangul must auto-target Simplified Chinese");
    ok &= expect(resolveAutoTargetLanguage("12345 + 67890 = 80235") ==
                     TranslationTargetLanguage::SimplifiedChinese,
                 "Digits and symbols must auto-target Simplified Chinese");

    ok &= expect(resolveEffectiveTargetLanguage(TranslationTargetLanguage::Japanese, "你好") ==
                     TranslationTargetLanguage::Japanese,
                 "Explicit target language must override auto detection");
    ok &= expect(resolveEffectiveTargetLanguage(TranslationTargetLanguage::AutoZhEn, "你好") ==
                     TranslationTargetLanguage::English,
                 "AutoZhEn must delegate to resolveAutoTargetLanguage");

    return ok;
}

bool testEndpointUrlSecurityAndOpenAiNormalization() {
    bool ok = true;

    // Allowed remote HTTPS endpoints
    ok &= expect(isAllowedTranslationEndpointUrl("https://api.deepseek.com/v1"),
                 "Remote HTTPS must be allowed");
    ok &= expect(isAllowedTranslationEndpointUrl("https://api.openai.com/v1/chat/completions"),
                 "Remote HTTPS full chat/completions URL must be allowed");
    ok &= expect(isAllowedTranslationEndpointUrl(
                     "https://my-resource.openai.azure.com/openai/deployments/gpt4?api-version=2024-02-01"),
                 "Remote HTTPS with query parameters must be allowed");

    // Allowed local loopback HTTP endpoints
    ok &= expect(isAllowedTranslationEndpointUrl("http://127.0.0.1:11434/v1"),
                 "Loopback 127.0.0.1 HTTP must be allowed");
    ok &= expect(isAllowedTranslationEndpointUrl("http://localhost:1234/v1"),
                 "Loopback localhost HTTP must be allowed");
    ok &= expect(isAllowedTranslationEndpointUrl("http://[::1]:11434/v1"),
                 "Loopback IPv6 [::1] HTTP must be allowed");
    ok &= expect(isLoopbackEndpointUrl("http://127.0.0.1:11434/v1"),
                 "127.0.0.1 must be classified as loopback");
    ok &= expect(isLoopbackEndpointUrl("http://localhost:1234/v1"),
                 "localhost must be classified as loopback");
    ok &= expect(isLoopbackEndpointUrl("http://[::1]:11434/v1"),
                 "[::1] must be classified as loopback");
    ok &= expect(!isLoopbackEndpointUrl("https://api.deepseek.com/v1"),
                 "Remote host must not be classified as loopback");

    // Rejected insecure or malformed endpoints
    ok &= expect(!isAllowedTranslationEndpointUrl("http://api.openai.com/v1"),
                 "Remote plaintext HTTP must be rejected");
    ok &= expect(!isAllowedTranslationEndpointUrl("http://127.0.0.1.evil.com/v1"),
                 "Spoofed loopback prefix domain over HTTP must be rejected");
    ok &= expect(!isAllowedTranslationEndpointUrl("http://localhost.evil.com/v1"),
                 "Spoofed localhost subdomain over HTTP must be rejected");
    ok &= expect(!isAllowedTranslationEndpointUrl("http://192.168.1.50:11434/v1"),
                 "Non-loopback LAN HTTP must be rejected");
    ok &= expect(!isAllowedTranslationEndpointUrl("https://user:pass@api.openai.com/v1"),
                 "HTTPS with embedded userinfo credentials must be rejected");
    ok &= expect(!isAllowedTranslationEndpointUrl("http://user:pass@127.0.0.1:11434/v1"),
                 "Loopback HTTP with embedded userinfo credentials must be rejected");
    ok &= expect(!isAllowedTranslationEndpointUrl("ftp://api.openai.com/v1"),
                 "Non-HTTP(S) scheme must be rejected");
    ok &= expect(!isAllowedTranslationEndpointUrl("https://api.openai.com/v1#frag"),
                 "URL fragment must be rejected");
    ok &= expect(!isAllowedTranslationEndpointUrl("https://api.openai.com/v1 bad"),
                 "URL with whitespace must be rejected");

    // OpenAI URL normalization for /chat/completions and /models
    ok &= expect(buildOpenAiChatCompletionsUrl("https://api.deepseek.com/v1/") ==
                     "https://api.deepseek.com/v1/chat/completions",
                 "Trailing slash must normalize cleanly for chat/completions");
    ok &= expect(buildOpenAiModelsUrl("https://api.deepseek.com/v1/") ==
                     "https://api.deepseek.com/v1/models",
                 "Trailing slash must normalize cleanly for /models");
    ok &= expect(buildOpenAiChatCompletionsUrl("https://open.bigmodel.cn/api/paas/v4") ==
                     "https://open.bigmodel.cn/api/paas/v4/chat/completions",
                 "Non-/v1 API path (/api/paas/v4) must not duplicate /v1");
    ok &= expect(buildOpenAiModelsUrl("https://open.bigmodel.cn/api/paas/v4") ==
                     "https://open.bigmodel.cn/api/paas/v4/models",
                 "Non-/v1 API path must resolve /models cleanly");
    ok &= expect(buildOpenAiChatCompletionsUrl("http://127.0.0.1:11434") ==
                     "http://127.0.0.1:11434/v1/chat/completions",
                 "Bare origin must append /v1/chat/completions");
    ok &= expect(buildOpenAiModelsUrl("http://127.0.0.1:11434") ==
                     "http://127.0.0.1:11434/v1/models",
                 "Bare origin must append /v1/models");
    ok &= expect(buildOpenAiChatCompletionsUrl("http://127.0.0.1:11434/v1/chat/completions") ==
                     "http://127.0.0.1:11434/v1/chat/completions",
                 "Full chat/completions URL must not duplicate suffix");
    ok &= expect(buildOpenAiModelsUrl("http://127.0.0.1:11434/v1/chat/completions") ==
                     "http://127.0.0.1:11434/v1/models",
                 "Models URL from full chat/completions URL must swap suffix cleanly");

    // Safeguard 3: preserve query parameters (e.g. ?api-version=...) across normalization
    ok &= expect(buildOpenAiChatCompletionsUrl(
                     "https://my-resource.openai.azure.com/openai/deployments/gpt4?api-version=2024-02-01") ==
                     "https://my-resource.openai.azure.com/openai/deployments/gpt4/chat/completions?api-version=2024-02-01",
                 "Query parameters must be preserved when building chat/completions URL");
    ok &= expect(buildOpenAiModelsUrl(
                     "https://my-resource.openai.azure.com/openai/deployments/gpt4?api-version=2024-02-01") ==
                     "https://my-resource.openai.azure.com/openai/deployments/gpt4/models?api-version=2024-02-01",
                 "Query parameters must be preserved when building /models URL");
    ok &= expect(buildOpenAiChatCompletionsUrl("http://example.com/v1").empty(),
                 "Disallowed remote HTTP must fail normalization");

    return ok;
}

bool testOpenAiProtocolBuildAndParse() {
    bool ok = true;

    const std::string reqJson = buildOpenAiChatRequestJson(
        "deepseek-chat", "Hello\nWorld", TranslationTargetLanguage::SimplifiedChinese);
    const QJsonDocument reqDoc =
        QJsonDocument::fromJson(QByteArray(reqJson.data(), static_cast<qsizetype>(reqJson.size())));
    ok &= expect(reqDoc.isObject(), "OpenAI request must be valid JSON object");
    const QJsonObject reqObj = reqDoc.object();
    ok &= expect(reqObj.value(QStringLiteral("model")).toString() == QStringLiteral("deepseek-chat"),
                 "OpenAI request must set model");
    ok &= expect(reqObj.value(QStringLiteral("stream")).toBool(true) == false,
                 "OpenAI request must set stream=false");
    const QJsonArray messages = reqObj.value(QStringLiteral("messages")).toArray();
    ok &= expect(messages.size() == 2, "OpenAI request must include system and user messages");
    ok &= expect(messages.at(1).toObject().value(QStringLiteral("content")).toString() ==
                     QStringLiteral("Hello\nWorld"),
                 "OpenAI user message must preserve source text and newlines");

    // String content response with outer whitespace trimming & internal newline preservation
    const auto parsedOk = parseOpenAiChatResponseJson(
        R"({"choices":[{"message":{"role":"assistant","content":"  你好\n世界  \n"}}]})");
    ok &= expect(parsedOk.ok && parsedOk.translatedText == "你好\n世界",
                 "OpenAI chat response must trim outer whitespace and preserve internal newlines");

    // Content-parts array response
    const auto parsedParts = parseOpenAiChatResponseJson(
        R"({"choices":[{"message":{"content":[{"type":"text","text":"Hello "},{"type":"text","text":"World"}]}}]})");
    ok &= expect(parsedParts.ok && parsedParts.translatedText == "Hello World",
                 "OpenAI content-parts array response must parse cleanly");

    // Structured auth error
    const auto parsedAuthErr = parseOpenAiChatResponseJson(
        R"({"error":{"message":"Incorrect API key provided","code":"invalid_api_key"}})");
    ok &= expect(!parsedAuthErr.ok && parsedAuthErr.isAuthError &&
                     parsedAuthErr.errorDetail.find("Incorrect API key") != std::string::npos,
                 "OpenAI invalid_api_key error must classify as auth error");

    // /models list parsing: deduplicated and sorted case-insensitively
    const auto modelsRes = parseOpenAiModelsResponseJson(
        R"({"data":[{"id":"qwen2.5:7b"},{"id":"DeepSeek-R1"},{"id":"qwen2.5:7b"},{"id":"llama3.2:latest"}]})");
    ok &= expect(modelsRes.ok && modelsRes.models.size() == 3 &&
                     modelsRes.models[0] == "DeepSeek-R1" &&
                     modelsRes.models[1] == "llama3.2:latest" &&
                     modelsRes.models[2] == "qwen2.5:7b",
                 "OpenAI /models response must deduplicate and sort case-insensitively");

    return ok;
}

bool testYoudaoProtocolAndBcryptSha256() {
    bool ok = true;

    // 1. <= 20 ASCII chars unchanged
    ok &= expect(computeYoudaoInput("12345678901234567890") == "12345678901234567890",
                 "20 ASCII chars must remain unchanged in Youdao input");

    // 2. Exact 20 CJK chars (60 UTF-8 bytes!) MUST remain unchanged — proves codepoint count, not byte count!
    const std::string cjk20 = "一二三四五六七八九十甲乙丙丁戊己庚辛壬癸";
    ok &= expect(cjk20.size() == 60, "Sanity: 20 CJK chars must be 60 UTF-8 bytes");
    ok &= expect(computeYoudaoInput(cjk20) == cjk20,
                 "20 CJK codepoints (60 UTF-8 bytes) must NOT be truncated in Youdao v3");

    // 3. 21 CJK chars -> first10 + "21" + last10
    const std::string cjk21 = "一二三四五六七八九十中甲乙丙丁戊己庚辛壬癸";
    ok &= expect(computeYoudaoInput(cjk21) == "一二三四五六七八九十21甲乙丙丁戊己庚辛壬癸",
                 "21 CJK codepoints must truncate to first10 + '21' + last10");

    // 4. 22 supplementary 4-byte emoji codepoints
    std::string emoji22;
    std::string emoji10;
    for (int i = 0; i < 22; ++i) {
        emoji22 += "\xF0\x9F\x98\x80"; // U+1F600
        if (i < 10) {
            emoji10 += "\xF0\x9F\x98\x80";
        }
    }
    ok &= expect(computeYoudaoInput(emoji22) == (emoji10 + "22" + emoji10),
                 "22 4-byte emoji codepoints must truncate to first10 + '22' + last10");

    // 5. Real Windows CNG BCrypt SHA-256 verification against NIST vectors
    ok &= expect(WinTranslationService::computeSha256Hex("") ==
                     "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
                 "BCrypt SHA-256 of empty string must match NIST vector");
    ok &= expect(WinTranslationService::computeSha256Hex("abc") ==
                     "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
                 "BCrypt SHA-256 of 'abc' must match NIST vector");

    // 6. Safeguard 2: raw un-encoded UTF-8 in signing plaintext vs percent-encoded in form body
    const std::string rawText = "hello 世界&a=b";
    const std::string signPlain =
        buildYoudaoSignPlaintext("myAppKey", rawText, "salt123", "1700000000", "mySecret");
    ok &= expect(signPlain == "myAppKeyhello 世界&a=bsalt1231700000000mySecret",
                 "Youdao sign plaintext must use raw un-encoded UTF-8 text");
    const std::string signHex = WinTranslationService::computeSha256Hex(signPlain);
    ok &= expect(signHex.size() == 64, "Youdao SHA-256 signature must be 64 lowercase hex chars");

    const std::string formBody = buildYoudaoFormBody(
        rawText, TranslationTargetLanguage::English, "myAppKey", "salt123", "1700000000", signHex);
    ok &= expect(formBody.find("q=hello%20%E4%B8%96%E7%95%8C%26a%3Db&") != std::string::npos,
                 "Youdao form body must percent-encode q parameter");
    ok &= expect(formBody.find("&signType=v3&curtime=1700000000") != std::string::npos,
                 "Youdao form body must include signType=v3 and curtime");

    // 7. Response & error parsing
    const auto okRes = parseYoudaoResponseJson(R"({"errorCode":"0","translation":["Hello world"]})");
    ok &= expect(okRes.ok && okRes.translatedText == "Hello world",
                 "Youdao errorCode=0 response must parse cleanly");
    const auto authRes = parseYoudaoResponseJson(R"({"errorCode":"108"})");
    ok &= expect(!authRes.ok && authRes.isAuthError && authRes.providerErrorCode == "108",
                 "Youdao errorCode=108 must classify as auth error");
    const auto rateRes = parseYoudaoResponseJson(R"({"errorCode":"411"})");
    ok &= expect(!rateRes.ok && rateRes.isRateLimitError,
                 "Youdao errorCode=411 must classify as rate-limit error");

    return ok;
}

bool testBaiduProtocolAndBcryptMd5() {
    bool ok = true;

    // 1. RFC 1321 empty MD5 vector
    ok &= expect(WinTranslationService::computeMd5Hex("") ==
                     "d41d8cd98f00b204e9800998ecf8427e",
                 "BCrypt MD5 of empty string must match RFC 1321 vector");

    // 2. Official Baidu Translate API documentation vector:
    //    appid=2015063000000001, q=apple, salt=1435660288, secret=12345678
    //    -> md5("2015063000000001apple143566028812345678") = f89f9594663708c1605f3d736d01d2d4
    const std::string officialSignPlain =
        buildBaiduSignPlaintext("2015063000000001", "apple", "1435660288", "12345678");
    ok &= expect(WinTranslationService::computeMd5Hex(officialSignPlain) ==
                     "f89f9594663708c1605f3d736d01d2d4",
                 "BCrypt MD5 must match official Baidu Translate documentation vector");

    // 3. Safeguard 2: raw un-encoded UTF-8 in signing plaintext vs percent-encoded in form body
    const std::string rawText = "你好&world";
    const std::string signPlain =
        buildBaiduSignPlaintext("app1", rawText, "999", "sec1");
    ok &= expect(signPlain == "app1你好&world999sec1",
                 "Baidu sign plaintext must use raw un-encoded UTF-8 text");
    const std::string formBody = buildBaiduFormBody(
        rawText,
        TranslationTargetLanguage::SimplifiedChinese,
        "app1",
        "999",
        WinTranslationService::computeMd5Hex(signPlain));
    ok &= expect(formBody.find("q=%E4%BD%A0%E5%A5%BD%26world&from=auto&to=zh&") != std::string::npos,
                 "Baidu form body must percent-encode q parameter");

    // 4. Multiline trans_result joining & error classification
    const auto multiRes = parseBaiduResponseJson(
        R"({"from":"en","to":"zh","trans_result":[{"src":"Line 1","dst":"第一行"},{"src":"Line 2","dst":"第二行"}]})");
    ok &= expect(multiRes.ok && multiRes.translatedText == "第一行\n第二行",
                 "Baidu parser must join trans_result[].dst with newline");
    const auto authRes =
        parseBaiduResponseJson(R"({"error_code":"52003","error_msg":"UNAUTHORIZED USER"})");
    ok &= expect(!authRes.ok && authRes.isAuthError && authRes.providerErrorCode == "52003",
                 "Baidu error_code 52003 must classify as auth error");
    const auto rateRes =
        parseBaiduResponseJson(R"({"error_code":"54003","error_msg":"Invalid Access Limit"})");
    ok &= expect(!rateRes.ok && rateRes.isRateLimitError,
                 "Baidu error_code 54003 must classify as rate limit");

    return ok;
}

bool testDeepLProtocolRoutingAndParse() {
    bool ok = true;

    ok &= expect(resolveDeepLEndpointUrl("12345678-abcd-ef00:fx") == kDeepLFreeEndpointUrl,
                 "DeepL key ending in :fx must route to api-free.deepl.com");
    ok &= expect(resolveDeepLEndpointUrl("12345678-abcd-ef00:FX ") == kDeepLFreeEndpointUrl,
                 "DeepL key ending in :FX (case-insensitive, trimmed) must route to Free endpoint");
    ok &= expect(resolveDeepLEndpointUrl("12345678-abcd-ef00-pro") == kDeepLProEndpointUrl,
                 "DeepL Pro key must route to api.deepl.com");

    const std::string reqJson =
        buildDeepLRequestJson("Good morning", TranslationTargetLanguage::SimplifiedChinese);
    const QJsonDocument doc =
        QJsonDocument::fromJson(QByteArray(reqJson.data(), static_cast<qsizetype>(reqJson.size())));
    ok &= expect(doc.isObject() &&
                     doc.object().value(QStringLiteral("target_lang")).toString() ==
                         QStringLiteral("ZH-HANS") &&
                     doc.object().value(QStringLiteral("text")).toArray().first().toString() ==
                         QStringLiteral("Good morning"),
                 "DeepL JSON request must set text array and ZH-HANS target_lang");

    const auto parsed = parseDeepLResponseJson(
        R"({"translations":[{"detected_source_language":"EN","text":"早上好"}]})");
    ok &= expect(parsed.ok && parsed.translatedText == "早上好",
                 "DeepL response must parse translations[0].text");

    return ok;
}

bool testWinSecretProtectorDpapiRoundTrip() {
    bool ok = true;
    WinSecretProtector protector;

    // Empty plaintext -> literal empty string (never a DPAPI blob)
    ok &= expect(protector.protectSecret("").empty(),
                 "Empty secret must protect to literal empty string");
    ok &= expect(protector.unprotectSecret("").empty(),
                 "Empty blob must unprotect to empty string");

    // ASCII secret round-trip + zero plaintext leakage
    const std::string asciiSecret = "sk-test-SecretKey_9876543210!";
    const std::string asciiBlob = protector.protectSecret(asciiSecret);
    ok &= expect(asciiBlob.rfind(kDpapiBlobPrefix, 0) == 0,
                 "Protected secret must start with 'dpapi:v1:'");
    ok &= expect(asciiBlob.find(asciiSecret) == std::string::npos,
                 "Protected blob must never contain plaintext secret");
    ok &= expect(protector.unprotectSecret(asciiBlob) == asciiSecret,
                 "DPAPI unprotect must recover exact ASCII secret");

    // Unicode secret round-trip
    const std::string unicodeSecret = "密钥-テスト-🔑-2026";
    const std::string unicodeBlob = protector.protectSecret(unicodeSecret);
    ok &= expect(unicodeBlob.rfind(kDpapiBlobPrefix, 0) == 0,
                 "Protected Unicode secret must start with 'dpapi:v1:'");
    ok &= expect(protector.unprotectSecret(unicodeBlob) == unicodeSecret,
                 "DPAPI unprotect must recover exact UTF-8 Unicode secret");

    // Tampered / corrupted / unprefixed blobs must gracefully return empty string
    std::string tampered = asciiBlob;
    tampered.back() = (tampered.back() == 'A') ? 'B' : 'A';
    ok &= expect(protector.unprotectSecret(tampered).empty(),
                 "Tampered DPAPI blob must gracefully return empty string");
    ok &= expect(protector.unprotectSecret("dpapi:v1:!!!not-base64!!!").empty(),
                 "Malformed base64 DPAPI blob must gracefully return empty string");
    ok &= expect(protector.unprotectSecret("sk-plaintext-not-prefixed").empty(),
                 "Unprefixed string must gracefully return empty string");

    return ok;
}

bool testAppSettingsTranslationPersistenceAndIsolation() {
    const auto uniqueSuffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto tempRoot =
        std::filesystem::temp_directory_path() / ("aidiediepaste_p3_trans_" + uniqueSuffix);

    bool ok = true;
    try {
        std::filesystem::create_directories(tempRoot);
        const auto exeDir = tempRoot / "app";
        const auto fallbackRoot = tempRoot / "fallback";
        std::filesystem::create_directories(exeDir);
        const auto loc = resolveConfigLocation(exeDir, fallbackRoot);

        WinSecretProtector protector;

        const std::string openAiPlain = "sk-openai-secret-111";
        const std::string youdaoPlain = "youdao-secret-222";
        const std::string baiduPlain = "baidu-secret-333";
        const std::string deepLPlain = "deepl-secret-444:fx";

        // Persist all 4 providers simultaneously with DPAPI-encrypted blobs
        {
            AppSettings settings(loc);
            TranslationStoredSettings cfg;
            cfg.provider = TranslationProvider::Youdao;
            cfg.targetLanguage = TranslationTargetLanguage::Japanese;
            cfg.openAiPreset = OpenAiPreset::OllamaLocal;
            cfg.openAiBaseUrl = "http://127.0.0.1:11434/v1";
            cfg.openAiModel = "qwen2.5:7b";
            cfg.openAiApiKeyEnc = protector.protectSecret(openAiPlain);
            cfg.youdaoAppKey = "yd-app-key";
            cfg.youdaoAppSecretEnc = protector.protectSecret(youdaoPlain);
            cfg.baiduAppId = "bd-app-id";
            cfg.baiduSecretKeyEnc = protector.protectSecret(baiduPlain);
            cfg.deepLAuthKeyEnc = protector.protectSecret(deepLPlain);
            settings.setTranslationSettings(cfg);

            // Switch active provider to DeepL while keeping all other providers intact
            cfg.provider = TranslationProvider::DeepL;
            settings.setTranslationSettings(cfg);
        }

        // Verify raw settings.ini on disk has [Translation] + dpapi:v1: and ZERO plaintext secrets
        {
            std::ifstream in(loc.settingsFile, std::ios::binary);
            std::ostringstream ss;
            ss << in.rdbuf();
            const std::string iniText = ss.str();
            ok &= expect(iniText.find("[Translation]") != std::string::npos,
                         "settings.ini must contain [Translation] section");
            ok &= expect(iniText.find("dpapi:v1:") != std::string::npos,
                         "settings.ini must store DPAPI-prefixed blobs");
            ok &= expect(iniText.find(openAiPlain) == std::string::npos &&
                             iniText.find(youdaoPlain) == std::string::npos &&
                             iniText.find(baiduPlain) == std::string::npos &&
                             iniText.find(deepLPlain) == std::string::npos,
                         "settings.ini must NEVER contain any plaintext secret");
        }

        // Reload fresh AppSettings and verify every provider's fields survived independently
        {
            AppSettings reloaded(loc);
            const TranslationStoredSettings cfg = reloaded.translationSettings();
            ok &= expect(cfg.provider == TranslationProvider::DeepL,
                         "Reloaded active provider must be DeepL");
            ok &= expect(cfg.targetLanguage == TranslationTargetLanguage::Japanese,
                         "Reloaded target language must be Japanese");
            ok &= expect(cfg.openAiPreset == OpenAiPreset::OllamaLocal,
                         "Reloaded OpenAI preset must be OllamaLocal");
            ok &= expect(cfg.openAiBaseUrl == "http://127.0.0.1:11434/v1" &&
                             cfg.openAiModel == "qwen2.5:7b",
                         "Reloaded OpenAI Base URL and model must match");
            ok &= expect(cfg.youdaoAppKey == "yd-app-key" && cfg.baiduAppId == "bd-app-id",
                         "Reloaded Youdao App Key and Baidu App ID must match");
            ok &= expect(protector.unprotectSecret(cfg.openAiApiKeyEnc) == openAiPlain,
                         "Reloaded OpenAI DPAPI secret must decrypt cleanly");
            ok &= expect(protector.unprotectSecret(cfg.youdaoAppSecretEnc) == youdaoPlain,
                         "Reloaded Youdao DPAPI secret must decrypt cleanly");
            ok &= expect(protector.unprotectSecret(cfg.baiduSecretKeyEnc) == baiduPlain,
                         "Reloaded Baidu DPAPI secret must decrypt cleanly");
            ok &= expect(protector.unprotectSecret(cfg.deepLAuthKeyEnc) == deepLPlain,
                         "Reloaded DeepL DPAPI secret must decrypt cleanly");
        }
    } catch (const std::exception& ex) {
        std::cerr << "Exception during testAppSettingsTranslationPersistenceAndIsolation: "
                  << ex.what() << '\n';
        ok = false;
    }

    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
    return ok;
}

bool testTranslationServiceOfflineValidationAndLifecycle() {
    bool ok = true;
    WinTranslationService svc;

    const std::uint64_t g1 = svc.nextRequestGeneration();
    const std::uint64_t g2 = svc.nextRequestGeneration();
    const std::uint64_t g3 = svc.nextRequestGeneration();
    ok &= expect(g1 >= 1 && g2 == g1 + 1 && g3 == g2 + 1,
                 "nextRequestGeneration() must be strictly monotonic");

    // 1. Offline EmptyText validation (zero network I/O)
    {
        std::promise<TranslationResult> prom;
        auto fut = prom.get_future();
        TranslationRequest req;
        req.requestGeneration = g1;
        req.provider = TranslationProvider::OpenAiCompatible;
        req.sourceText = "   \n\t  ";
        svc.translateAsync(std::move(req), [&](std::uint64_t gen, TranslationResult res) {
            if (gen == g1) {
                prom.set_value(std::move(res));
            }
        });
        ok &= expect(fut.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
                     "EmptyText callback must arrive promptly");
        const TranslationResult res = fut.get();
        ok &= expect(!res.ok && res.errorKind == TranslationErrorKind::EmptyText,
                     "Whitespace-only source must return EmptyText offline");
    }

    // 2. Offline NotConfigured validation (cloud preset without API key)
    {
        std::promise<TranslationResult> prom;
        auto fut = prom.get_future();
        TranslationRequest req;
        req.requestGeneration = g2;
        req.provider = TranslationProvider::OpenAiCompatible;
        req.sourceText = "Hello";
        req.openAiBaseUrl = "https://api.deepseek.com/v1";
        req.openAiModel = "deepseek-chat";
        req.openAiApiKey = "";
        req.openAiApiKeyOptional = false;
        svc.translateAsync(std::move(req), [&](std::uint64_t gen, TranslationResult res) {
            if (gen == g2) {
                prom.set_value(std::move(res));
            }
        });
        ok &= expect(fut.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
                     "NotConfigured callback must arrive promptly");
        const TranslationResult res = fut.get();
        ok &= expect(!res.ok && res.errorKind == TranslationErrorKind::NotConfigured,
                     "Missing required API key must return NotConfigured offline");
    }

    // 3. Offline InvalidEndpointUrl validation (remote HTTP rejected with zero network I/O)
    {
        std::promise<TranslationResult> prom;
        auto fut = prom.get_future();
        TranslationRequest req;
        req.requestGeneration = g3;
        req.provider = TranslationProvider::OpenAiCompatible;
        req.sourceText = "Hello";
        req.openAiBaseUrl = "http://example.com/v1";
        req.openAiModel = "gpt-4o-mini";
        req.openAiApiKey = "sk-dummy";
        svc.translateAsync(std::move(req), [&](std::uint64_t gen, TranslationResult res) {
            if (gen == g3) {
                prom.set_value(std::move(res));
            }
        });
        ok &= expect(fut.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
                     "InvalidEndpointUrl callback must arrive promptly");
        const TranslationResult res = fut.get();
        ok &= expect(!res.ok && res.errorKind == TranslationErrorKind::InvalidEndpointUrl,
                     "Remote plaintext HTTP must return InvalidEndpointUrl offline");
    }

    // 4. Offline fetchOpenAiModelsAsync InvalidEndpointUrl validation
    {
        const std::uint64_t g4 = svc.nextRequestGeneration();
        std::promise<ModelsFetchResult> prom;
        auto fut = prom.get_future();
        svc.fetchOpenAiModelsAsync(
            g4, "http://remote.example.com/v1", "", [&](std::uint64_t gen, ModelsFetchResult res) {
                if (gen == g4) {
                    prom.set_value(std::move(res));
                }
            });
        ok &= expect(fut.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
                     "Models InvalidEndpointUrl callback must arrive promptly");
        const ModelsFetchResult res = fut.get();
        ok &= expect(!res.ok && res.errorKind == TranslationErrorKind::InvalidEndpointUrl,
                     "fetchOpenAiModelsAsync must reject remote HTTP offline");
    }

    svc.shutdown();
    return ok;
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    bool ok = true;
    ok &= testAutoTargetLanguageResolution();
    ok &= testEndpointUrlSecurityAndOpenAiNormalization();
    ok &= testOpenAiProtocolBuildAndParse();
    ok &= testYoudaoProtocolAndBcryptSha256();
    ok &= testBaiduProtocolAndBcryptMd5();
    ok &= testDeepLProtocolRoutingAndParse();
    ok &= testWinSecretProtectorDpapiRoundTrip();
    ok &= testAppSettingsTranslationPersistenceAndIsolation();
    ok &= testTranslationServiceOfflineValidationAndLifecycle();

    if (!ok) {
        return EXIT_FAILURE;
    }

    std::cout << "All translation tests passed.\n";
    return EXIT_SUCCESS;
}
