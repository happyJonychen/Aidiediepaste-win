#pragma once

#include "core/translation/TranslationTypes.h"
#include "platform/ITranslationService.h"

#include <QString>

#include <cstdint>
#include <string>

class QComboBox;

namespace aidiediepaste::platform {
class ISecretProtector;
}

namespace aidiediepaste::ui {

class LocalizationManager;

[[nodiscard]] QString targetLanguageDisplayName(LocalizationManager& localization,
                                                core::TranslationTargetLanguage language);

[[nodiscard]] QString providerDisplayName(LocalizationManager& localization,
                                          core::TranslationProvider provider);

[[nodiscard]] QString openAiPresetDisplayName(LocalizationManager& localization,
                                              core::OpenAiPreset preset);

// Populates a QComboBox with all supported TranslationTargetLanguage options while blocking signals.
void populateTargetLanguageCombo(QComboBox* combo,
                                 LocalizationManager& localization,
                                 core::TranslationTargetLanguage selected);

// Builds a TranslationRequest by decrypting ONLY the active provider's secret blob in-memory.
// Sets outConfigured = false if required endpoint/model/credentials are missing.
[[nodiscard]] platform::TranslationRequest buildTranslationRequestFromSettings(
    const core::TranslationStoredSettings& stored,
    const platform::ISecretProtector& protector,
    std::string sourceText,
    core::TranslationTargetLanguage targetLang,
    std::uint64_t generation,
    bool& outConfigured);

// Formats a safe, localized error string for TranslationResult (never exposes secrets).
[[nodiscard]] QString formatTranslationError(LocalizationManager& localization,
                                             const platform::TranslationResult& result,
                                             bool inCaptureContext);

// Formats a safe, localized error string for ModelsFetchResult (never exposes secrets).
[[nodiscard]] QString formatModelsFetchError(LocalizationManager& localization,
                                             const platform::ModelsFetchResult& result);

} // namespace aidiediepaste::ui
