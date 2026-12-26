#pragma once

#include "core/ocr/OcrOverlayLayout.h"
#include "core/translation/TranslationTypes.h"
#include "platform/IOcrService.h"
#include "platform/ITranslationService.h"
#include "ui/OverlayTranslationRenderer.h"

#include <QDialog>
#include <QImage>
#include <QRect>

#include <cstddef>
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
class IClipboardService;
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
                    platform::IClipboardService& clipboard,
                    QWidget* parent = nullptr);
    ~OcrResultDialog() override;

    void startRecognition(QImage image,
                          const QRect& anchorLogicalRect = QRect(),
                          QScreen* targetScreen = nullptr);

    void onTranslationSettingsUpdated();

signals:
    void openTranslationSettingsRequested();
    void pinImageReady(const QImage& image,
                       const QRect& selectionLogicalDesktop,
                       QScreen* targetScreen);
    void statusNotification(const QString& title, const QString& message, bool isError);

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
        OverlayReady,
        Copied,
        ImageCopied,
        NoOverlayRegions,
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
    void onOverlayButtonClicked(bool checked);
    void handleBatchTranslationFinished(std::uint64_t generation,
                                        platform::BatchTranslationResult result);
    void copyOverlayImage();
    void saveOverlayImage();
    void pinOverlayImage();
    void cancelTranslation();
    void clearTranslation(bool collapseSection);
    void clearOverlayState(bool clearCache);
    void copyTranslatedText();
    void ensureExpandedHeight(int minExpandedHeight = 560);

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
    platform::IClipboardService& clipboard_;

    QLabel* languageLabel_ = nullptr;
    QComboBox* languageCombo_ = nullptr;
    QLabel* engineBadge_ = nullptr;
    QPlainTextEdit* textEdit_ = nullptr;

    QLabel* targetLangLabel_ = nullptr;
    QComboBox* targetLangCombo_ = nullptr;
    QPushButton* translateButton_ = nullptr;
    QPushButton* overlayButton_ = nullptr;
    QPushButton* translationSettingsButton_ = nullptr;
    QWidget* overlayPreviewSection_ = nullptr;
    QLabel* overlayTitleLabel_ = nullptr;
    QPushButton* copyOverlayImageButton_ = nullptr;
    QPushButton* saveOverlayImageButton_ = nullptr;
    QPushButton* pinOverlayImageButton_ = nullptr;
    QWidget* overlayPreviewWidget_ = nullptr;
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
    bool isOverlayTranslating_ = false;
    bool overlayActive_ = false;
    bool translationInFlight_ = false;
    bool hasResolvedTarget_ = false;
    core::TranslationTargetLanguage resolvedTargetLanguage_ =
        core::TranslationTargetLanguage::SimplifiedChinese;
    std::uint64_t translationRequestGeneration_ = 0;
    std::uint64_t lastCompletedOcrGen_ = 0;
    std::vector<core::OcrTextLineBox> lastTextLines_;
    std::vector<core::OverlayParagraphBlock> overlayPendingBlocks_;
    core::TranslationTargetLanguage overlayPendingTargetLang_ =
        core::TranslationTargetLanguage::AutoZhEn;
    std::vector<OverlayTranslatedPatch> overlayPatches_;
    QImage translatedPreviewImage_;
    std::uint64_t overlayCacheOcrGen_ = 0;
    core::TranslationTargetLanguage overlayCacheTargetLang_ =
        core::TranslationTargetLanguage::AutoZhEn;
    core::TranslationTargetLanguage overlayCacheResolvedTarget_ =
        core::TranslationTargetLanguage::SimplifiedChinese;
    QString overlayCacheCombinedText_;
    TranslationStatusKind translationStatusKind_ = TranslationStatusKind::Idle;
    platform::TranslationResult lastTranslationError_;
};

} // namespace aidiediepaste::ui
