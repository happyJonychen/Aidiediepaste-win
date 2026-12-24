#include "ui/TranslationUiHelper.h"

#include "core/i18n/TranslationCatalog.h"
#include "core/translation/TranslationProtocol.h"
#include "platform/ISecretProtector.h"
#include "ui/LocalizationManager.h"

#include <QComboBox>
#include <QSignalBlocker>

#include <array>
#include <utility>

namespace aidiediepaste::ui {
namespace {

std::string_view trimAscii(std::string_view sv) noexcept {
    while (!sv.empty() && static_cast<unsigned char>(sv.front()) <= 0x20U) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && static_cast<unsigned char>(sv.back()) <= 0x20U) {
        sv.remove_suffix(1);
    }
    return sv;
}

QString utf8ToQString(std::string_view sv) {
    return QString::fromUtf8(sv.data(), static_cast<qsizetype>(sv.size()));
}

} // namespace

QString targetLanguageDisplayName(LocalizationManager& localization,
                                  core::TranslationTargetLanguage language) {
    switch (language) {
    case core::TranslationTargetLanguage::AutoZhEn:
        return localization.tr(core::TextKey::TranslationTargetAutoZhEn);
    case core::TranslationTargetLanguage::SimplifiedChinese:
        return localization.tr(core::TextKey::TranslationTargetZhCn);
    case core::TranslationTargetLanguage::English:
        return localization.tr(core::TextKey::TranslationTargetEn);
    case core::TranslationTargetLanguage::Japanese:
        return localization.tr(core::TextKey::TranslationTargetJa);
    case core::TranslationTargetLanguage::Korean:
        return localization.tr(core::TextKey::TranslationTargetKo);
    case core::TranslationTargetLanguage::French:
        return localization.tr(core::TextKey::TranslationTargetFr);
    case core::TranslationTargetLanguage::German:
        return localization.tr(core::TextKey::TranslationTargetDe);
    }
    return localization.tr(core::TextKey::TranslationTargetAutoZhEn);
}

QString providerDisplayName(LocalizationManager& localization,
                            core::TranslationProvider provider) {
    switch (provider) {
    case core::TranslationProvider::OpenAiCompatible:
        return localization.tr(core::TextKey::TranslationProviderOpenAi);
    case core::TranslationProvider::Youdao:
        return localization.tr(core::TextKey::TranslationProviderYoudao);
    case core::TranslationProvider::Baidu:
        return localization.tr(core::TextKey::TranslationProviderBaidu);
    case core::TranslationProvider::DeepL:
        return localization.tr(core::TextKey::TranslationProviderDeepL);
    }
    return localization.tr(core::TextKey::TranslationProviderOpenAi);
}

QString openAiPresetDisplayName(LocalizationManager& localization, core::OpenAiPreset preset) {
    switch (preset) {
    case core::OpenAiPreset::DeepSeek:
        return localization.tr(core::TextKey::TranslationPresetDeepSeek);
    case core::OpenAiPreset::Qwen:
        return localization.tr(core::TextKey::TranslationPresetQwen);
    case core::OpenAiPreset::ZhipuGlm:
        return localization.tr(core::TextKey::TranslationPresetZhipuGlm);
    case core::OpenAiPreset::OpenAi:
        return localization.tr(core::TextKey::TranslationPresetOpenAi);
    case core::OpenAiPreset::OllamaLocal:
        return localization.tr(core::TextKey::TranslationPresetOllamaLocal);
    case core::OpenAiPreset::LmStudioLocal:
        return localization.tr(core::TextKey::TranslationPresetLmStudioLocal);
    case core::OpenAiPreset::Custom:
        return localization.tr(core::TextKey::TranslationPresetCustom);
    }
    return localization.tr(core::TextKey::TranslationPresetDeepSeek);
}

void populateTargetLanguageCombo(QComboBox* combo,
                                 LocalizationManager& localization,
                                 core::TranslationTargetLanguage selected) {
    if (combo == nullptr) {
        return;
    }

    static constexpr std::array<core::TranslationTargetLanguage, 7> kTargets = {{
        core::TranslationTargetLanguage::AutoZhEn,
        core::TranslationTargetLanguage::SimplifiedChinese,
        core::TranslationTargetLanguage::English,
        core::TranslationTargetLanguage::Japanese,
        core::TranslationTargetLanguage::Korean,
        core::TranslationTargetLanguage::French,
        core::TranslationTargetLanguage::German,
    }};

    const QSignalBlocker blocker(combo);
    combo->clear();
    int selectedIdx = 0;
    for (std::size_t i = 0; i < kTargets.size(); ++i) {
        combo->addItem(targetLanguageDisplayName(localization, kTargets[i]),
                       static_cast<int>(kTargets[i]));
        if (kTargets[i] == selected) {
            selectedIdx = static_cast<int>(i);
        }
    }
    combo->setCurrentIndex(selectedIdx);
}

platform::TranslationRequest buildTranslationRequestFromSettings(
    const core::TranslationStoredSettings& stored,
    const platform::ISecretProtector& protector,
    std::string sourceText,
    core::TranslationTargetLanguage targetLang,
    std::uint64_t generation,
    bool& outConfigured) {
    platform::TranslationRequest req;
    req.requestGeneration = generation;
    req.provider = stored.provider;
    req.targetLanguage = targetLang;
    req.sourceText = std::move(sourceText);

    outConfigured = false;

    switch (stored.provider) {
    case core::TranslationProvider::OpenAiCompatible: {
        req.openAiBaseUrl = std::string(trimAscii(stored.openAiBaseUrl));
        req.openAiModel = std::string(trimAscii(stored.openAiModel));
        req.openAiApiKey = stored.openAiApiKeyEnc.empty()
                               ? std::string{}
                               : protector.unprotectSecret(stored.openAiApiKeyEnc);
        req.openAiApiKeyOptional = core::openAiPresetInfo(stored.openAiPreset).apiKeyOptional ||
                                   core::isLoopbackEndpointUrl(req.openAiBaseUrl);
        outConfigured = !req.openAiBaseUrl.empty() && !req.openAiModel.empty() &&
                        (req.openAiApiKeyOptional || !trimAscii(req.openAiApiKey).empty());
        break;
    }
    case core::TranslationProvider::Youdao: {
        req.youdaoAppKey = std::string(trimAscii(stored.youdaoAppKey));
        req.youdaoAppSecret = stored.youdaoAppSecretEnc.empty()
                                  ? std::string{}
                                  : protector.unprotectSecret(stored.youdaoAppSecretEnc);
        outConfigured = !req.youdaoAppKey.empty() && !trimAscii(req.youdaoAppSecret).empty();
        break;
    }
    case core::TranslationProvider::Baidu: {
        req.baiduAppId = std::string(trimAscii(stored.baiduAppId));
        req.baiduSecretKey = stored.baiduSecretKeyEnc.empty()
                                 ? std::string{}
                                 : protector.unprotectSecret(stored.baiduSecretKeyEnc);
        outConfigured = !req.baiduAppId.empty() && !trimAscii(req.baiduSecretKey).empty();
        break;
    }
    case core::TranslationProvider::DeepL: {
        req.deepLAuthKey = stored.deepLAuthKeyEnc.empty()
                               ? std::string{}
                               : protector.unprotectSecret(stored.deepLAuthKeyEnc);
        outConfigured = !trimAscii(req.deepLAuthKey).empty();
        break;
    }
    }

    return req;
}

QString formatTranslationError(LocalizationManager& localization,
                               const platform::TranslationResult& result,
                               bool inCaptureContext) {
    switch (result.errorKind) {
    case platform::TranslationErrorKind::None:
    case platform::TranslationErrorKind::Cancelled:
        return {};
    case platform::TranslationErrorKind::NotConfigured:
        return localization.tr(inCaptureContext
                                   ? core::TextKey::TranslationErrNotConfiguredCapture
                                   : core::TextKey::TranslationErrNotConfiguredDialog);
    case platform::TranslationErrorKind::EmptyText:
        return localization.tr(core::TextKey::TranslationErrEmptyText);
    case platform::TranslationErrorKind::InvalidEndpointUrl:
        return localization.tr(core::TextKey::TranslationErrInvalidUrl);
    case platform::TranslationErrorKind::NetworkUnavailable:
        return localization.tr(core::TextKey::TranslationErrNetwork);
    case platform::TranslationErrorKind::Timeout:
        return localization.tr(core::TextKey::TranslationErrTimeout);
    case platform::TranslationErrorKind::AuthFailed:
        return localization.tr(core::TextKey::TranslationErrAuth);
    case platform::TranslationErrorKind::RateLimited:
        return localization.tr(core::TextKey::TranslationErrRateLimited);
    case platform::TranslationErrorKind::HttpError: {
        QString msg =
            localization.tr(core::TextKey::TranslationErrHttp).arg(result.httpStatus);
        if (!result.errorDetail.empty()) {
            msg += QStringLiteral(" (%1)").arg(utf8ToQString(result.errorDetail));
        }
        return msg;
    }
    case platform::TranslationErrorKind::ParseError:
        return localization.tr(core::TextKey::TranslationErrParse);
    case platform::TranslationErrorKind::ProviderError: {
        if (!result.errorDetail.empty()) {
            return localization.tr(core::TextKey::TranslationErrProvider)
                .arg(utf8ToQString(result.errorDetail));
        }
        return localization.tr(core::TextKey::TranslationErrProviderGeneric);
    }
    }
    return localization.tr(core::TextKey::TranslationErrProviderGeneric);
}

QString formatModelsFetchError(LocalizationManager& localization,
                               const platform::ModelsFetchResult& result) {
    platform::TranslationResult adapted;
    adapted.ok = result.ok;
    adapted.errorKind = result.errorKind;
    adapted.httpStatus = result.httpStatus;
    adapted.errorDetail = result.errorDetail;
    return formatTranslationError(localization, adapted, false);
}

} // namespace aidiediepaste::ui
