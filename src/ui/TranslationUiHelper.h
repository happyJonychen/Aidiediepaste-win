#pragma once

#include "core/ocr/OcrOverlayLayout.h"
#include "core/translation/TranslationTypes.h"
#include "platform/ITranslationService.h"
#include "ui/OverlayTranslationRenderer.h"

#include <QImage>
#include <QString>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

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

// Builds a single-call BatchTranslationRequest by decrypting ONLY the active provider's secret blob.
[[nodiscard]] platform::BatchTranslationRequest buildBatchTranslationRequestFromSettings(
    const core::TranslationStoredSettings& stored,
    const platform::ISecretProtector& protector,
    std::vector<std::string> sourceBlocks,
    core::TranslationTargetLanguage targetLang,
    std::uint64_t generation,
    bool& outConfigured);

// Formats a safe, localized error string for TranslationResult (never exposes secrets).
[[nodiscard]] QString formatTranslationError(LocalizationManager& localization,
                                             const platform::TranslationResult& result,
                                             bool inCaptureContext);

// Adapts a BatchTranslationResult into a TranslationResult error structure for UI panels.
[[nodiscard]] platform::TranslationResult adaptBatchErrorToTranslationResult(
    const platform::BatchTranslationResult& result);

// Formats a safe, localized error string for BatchTranslationResult (never exposes secrets).
[[nodiscard]] QString formatBatchTranslationError(LocalizationManager& localization,
                                                  const platform::BatchTranslationResult& result,
                                                  bool inCaptureContext);

// Samples noise-immune border-median background & WCAG foreground colors from baseImage
// for every translated paragraph block and constructs ready-to-render Form B overlay patches.
[[nodiscard]] std::vector<OverlayTranslatedPatch> buildOverlayTranslatedPatches(
    const QImage& baseImage,
    std::span<const core::OverlayParagraphBlock> blocks,
    std::span<const std::string> translatedBlocks);

// Joins translated blocks cleanly with newlines for synchronizing Form A text comparison panes.
[[nodiscard]] QString joinOverlayTranslatedBlocks(std::span<const std::string> translatedBlocks);

// Formats a safe, localized error string for ModelsFetchResult (never exposes secrets).
[[nodiscard]] QString formatModelsFetchError(LocalizationManager& localization,
                                             const platform::ModelsFetchResult& result);

} // namespace aidiediepaste::ui
