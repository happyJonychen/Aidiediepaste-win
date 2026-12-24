#pragma once

#include "core/translation/TranslationTypes.h"
#include "platform/IOcrService.h"
#include "platform/ITranslationService.h"

#include <QDialog>
#include <QImage>

#include <cstdint>
#include <string>
#include <vector>

class QCloseEvent;
class QComboBox;
class QHideEvent;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QScreen;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::platform {
class ISecretProtector;
}

namespace aidiediepaste::ui {

class LocalizationManager;

// Modeless, single-instance reusable offline OCR + Form A sidebar translation window.
// - Retains the cropped QImage & text strictly while visible; clears all buffers immediately on close/hide.
// - Supports live OCR language switching and BYOK / local sidebar translation.
// - Updates all captions and status feedback live on LocalizationManager::languageChanged.
class OcrResultDialog final : public QDialog {
    Q_OBJECT

public:
    OcrResultDialog(core::AppSettings& settings,
                    LocalizationManager& localization,
                    platform::IOcrService& ocrService,
                    platform::ISecretProtector& secretProtector,
                    platform::ITranslationService& translationService,
                    QWidget* parent = nullptr);
    ~OcrResultDialog() override;

    void startRecognition(QImage image,
                          const QRect& anchorLogicalRect = QRect(),
                          QScreen* targetScreen = nullptr);

    void onTranslationSettingsUpdated();

signals:
    void openTranslationSettingsRequested();

protected:
    void closeEvent(QCloseEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    enum class StatusKind {
        Idle,
        Recognizing,
        RecognizedCount,
        NoText,
        Copied,
        Error,
    };

    enum class TranslationStatusKind {
        Idle,
        Translating,
        Done,
        Copied,
        Error,
    };

    void runOcrForCurrentImage();
    void handleRecognitionFinished(std::uint64_t generation, platform::OcrResultData result);
    void onLanguageActivated(int index);
    void populateLanguageCombo();
    void copyAllText();
    void copyAllAndClose();

    void onTargetLanguageActivated(int index);
    void startTranslation();
    void handleTranslationFinished(std::uint64_t generation, platform::TranslationResult result);
    void cancelTranslation();
    void clearTranslation(bool collapseSection);
    void copyTranslatedText();
    void ensureExpandedHeight();

    void updateActionButtons();
    void updateEngineTag();
    void updateStatusLabel();
    void updateTranslationLabels();
    void retranslateUi();
    void releaseResources();
    void positionForAnchorOrScreen(const QRect& anchorLogicalRect, QScreen* targetScreen);

    core::AppSettings& settings_;
    LocalizationManager& localization_;
    platform::IOcrService& ocrService_;
    platform::ISecretProtector& secretProtector_;
    platform::ITranslationService& translationService_;

    QLabel* languageLabel_ = nullptr;
    QComboBox* languageCombo_ = nullptr;
    QLabel* engineBadge_ = nullptr;
    QPlainTextEdit* textEdit_ = nullptr;

    QLabel* targetLangLabel_ = nullptr;
    QComboBox* targetLangCombo_ = nullptr;
    QPushButton* translateButton_ = nullptr;
    QPushButton* translationSettingsButton_ = nullptr;
    QWidget* translationSection_ = nullptr;
    QLabel* translationTitleLabel_ = nullptr;
    QPushButton* copyTranslationButton_ = nullptr;
    QPlainTextEdit* translationEdit_ = nullptr;
    QLabel* translationStatusLabel_ = nullptr;

    QLabel* statusLabel_ = nullptr;
    QPushButton* copyAllButton_ = nullptr;
    QPushButton* copyAndCloseButton_ = nullptr;
    QPushButton* closeButton_ = nullptr;

    QImage sourceImage_;
    std::string selectedLanguageTag_;
    std::vector<platform::OcrLanguageInfo> availableLanguages_;
    bool languagesLoaded_ = false;
    bool isRecognizing_ = false;
    bool ocrInFlight_ = false;
    bool hasBeenPositioned_ = false;
    std::uint64_t requestGeneration_ = 0;

    StatusKind statusKind_ = StatusKind::Idle;
    int recognizedCharCount_ = 0;
    platform::OcrEngineKind activeEngine_ = platform::OcrEngineKind::None;
    platform::OcrErrorKind lastErrorKind_ = platform::OcrErrorKind::None;
    std::string lastErrorTag_;

    core::TranslationTargetLanguage targetLanguage_ = core::TranslationTargetLanguage::AutoZhEn;
    bool isTranslating_ = false;
    bool translationInFlight_ = false;
    bool hasResolvedTarget_ = false;
    core::TranslationTargetLanguage resolvedTargetLanguage_ =
        core::TranslationTargetLanguage::SimplifiedChinese;
    std::uint64_t translationRequestGeneration_ = 0;
    TranslationStatusKind translationStatusKind_ = TranslationStatusKind::Idle;
    platform::TranslationResult lastTranslationError_;
};

} // namespace aidiediepaste::ui
