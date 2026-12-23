#pragma once

#include "platform/IOcrService.h"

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

namespace aidiediepaste::ui {

class LocalizationManager;

// Modeless, single-instance reusable offline OCR result window.
// - Retains the cropped QImage strictly while visible; clears it immediately on close/hide.
// - Supports live OCR language switching persisted to portable settings.ini ([Ocr]/language).
// - Updates all captions and status feedback live on LocalizationManager::languageChanged.
class OcrResultDialog final : public QDialog {
    Q_OBJECT

public:
    OcrResultDialog(core::AppSettings& settings,
                    LocalizationManager& localization,
                    platform::IOcrService& ocrService,
                    QWidget* parent = nullptr);
    ~OcrResultDialog() override;

    void startRecognition(QImage image,
                          const QRect& anchorLogicalRect = QRect(),
                          QScreen* targetScreen = nullptr);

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

    void runOcrForCurrentImage();
    void handleRecognitionFinished(std::uint64_t generation, platform::OcrResultData result);
    void onLanguageActivated(int index);
    void populateLanguageCombo();
    void copyAllText();
    void copyAllAndClose();
    void updateActionButtons();
    void updateEngineTag();
    void updateStatusLabel();
    void retranslateUi();
    void releaseResources();
    void positionForAnchorOrScreen(const QRect& anchorLogicalRect, QScreen* targetScreen);

    core::AppSettings& settings_;
    LocalizationManager& localization_;
    platform::IOcrService& ocrService_;

    QLabel* languageLabel_ = nullptr;
    QComboBox* languageCombo_ = nullptr;
    QLabel* engineBadge_ = nullptr;
    QPlainTextEdit* textEdit_ = nullptr;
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
};

} // namespace aidiediepaste::ui
