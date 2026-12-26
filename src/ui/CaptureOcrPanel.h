#pragma once

#include "core/translation/TranslationTypes.h"
#include "platform/IOcrService.h"
#include "platform/ITranslationService.h"

#include <QPointer>
#include <QRect>
#include <QTimer>
#include <QWidget>

#include <string>

class QComboBox;
class QFrame;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QScreen;

namespace aidiediepaste::ui {

class ActionTooltip;
class LocalizationManager;

// Theme-independent fixed-light external floating side panel for in-capture offline OCR
// and Form A sidebar translation (Original OCR + Translated comparison).
// - Positioned strictly outside the capture selection rectangle via core::computeOcrSidePanelRect().
// - Focusable (NO WS_EX_NOACTIVATE) so users can select partial text and press Ctrl+C natively
//   in both the Original OCR and Translation panes.
// - Closing via X or Esc closes ONLY this panel while keeping the capture session open.
class CaptureOcrPanel final : public QWidget {
    Q_OBJECT

public:
    CaptureOcrPanel(LocalizationManager& localization,
                    ActionTooltip* tooltip = nullptr,
                    QWidget* parent = nullptr);
    ~CaptureOcrPanel() override = default;

    void setActionTooltip(ActionTooltip* tooltip) noexcept { tooltip_ = tooltip; }

    void positionOutsideSelection(const QRect& selectionLogicalDesktop,
                                  const QRect& avoidToolbarLogicalDesktop,
                                  const QRect& monitorLogicalBounds,
                                  QScreen* targetScreen);

    void setRecognizing(bool rapidAvailableHint);
    void setRecognitionResult(const platform::OcrResultData& result);
    void focusEditor();

    void setTargetLanguage(core::TranslationTargetLanguage language);
    void setTranslating();
    void setTranslationResult(const platform::TranslationResult& result);
    void clearTranslation(bool collapseSection);

    void setOverlayAvailable(bool available);
    void setOverlayActive(bool active);
    void setOverlayTranslating();
    void setOverlayResult(const QString& combinedText,
                          core::TranslationTargetLanguage resolvedTarget,
                          std::size_t patchCount);
    void setOverlayError(const platform::TranslationResult& error);
    void setOverlayNoRegions();

    // Matches Pass-1 QWidgetWindow*, Pass-2 QWidget*/descendants, and Target Language combo popup.
    [[nodiscard]] bool isPanelObject(const QObject* watched) const noexcept;
    [[nodiscard]] bool hasOpenComboPopup() const noexcept;

signals:
    void rerecognizeRequested();
    void closeRequested();
    void targetLanguageChanged(core::TranslationTargetLanguage language);
    void translateRequested(const QString& sourceText, core::TranslationTargetLanguage targetLang);
    void overlayToggled(bool enabled, core::TranslationTargetLanguage targetLang);
    void panelSizeChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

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
        NoOverlayRegions,
        Error,
    };

    void copyAllText();
    void copyTranslatedText();
    void onTargetLanguageActivated(int index);
    void onTranslateButtonClicked();
    void onOverlayButtonClicked(bool checked);
    void setTranslationExpanded(bool expanded);
    void updateActionButtons();
    void updateEngineTag();
    void updateStatusLabel();
    void updateTranslationLabels();
    void retranslateUi();

    LocalizationManager& localization_;
    QPointer<ActionTooltip> tooltip_;

    QLabel* titleLabel_ = nullptr;
    QLabel* engineBadge_ = nullptr;
    QWidget* rerecognizeButton_ = nullptr;
    QWidget* closeButton_ = nullptr;
    QPlainTextEdit* textEdit_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QPushButton* copyAllButton_ = nullptr;

    QFrame* translationDivider_ = nullptr;
    QComboBox* targetLangCombo_ = nullptr;
    QPushButton* translateButton_ = nullptr;
    QPushButton* overlayButton_ = nullptr;
    QWidget* translationSection_ = nullptr;
    QLabel* translationTitleLabel_ = nullptr;
    QPushButton* copyTranslationButton_ = nullptr;
    QPlainTextEdit* translationEdit_ = nullptr;
    QLabel* translationStatusLabel_ = nullptr;

    bool isRecognizing_ = false;
    StatusKind statusKind_ = StatusKind::Idle;
    StatusKind statusBeforeCopied_ = StatusKind::Idle;
    int recognizedCharCount_ = 0;
    platform::OcrEngineKind activeEngine_ = platform::OcrEngineKind::None;
    platform::OcrErrorKind lastErrorKind_ = platform::OcrErrorKind::None;
    std::string lastErrorTag_;
    QTimer copiedFeedbackTimer_;

    core::TranslationTargetLanguage targetLanguage_ = core::TranslationTargetLanguage::AutoZhEn;
    bool translationExpanded_ = false;
    bool isTranslating_ = false;
    bool hasOverlayBoxes_ = false;
    bool overlayActive_ = false;
    bool isOverlayTranslating_ = false;
    std::size_t overlayBlockCount_ = 0;
    bool hasResolvedTarget_ = false;
    core::TranslationTargetLanguage resolvedTargetLanguage_ =
        core::TranslationTargetLanguage::SimplifiedChinese;
    TranslationStatusKind translationStatusKind_ = TranslationStatusKind::Idle;
    TranslationStatusKind translationStatusBeforeCopied_ = TranslationStatusKind::Idle;
    platform::TranslationResult lastTranslationError_;
    QTimer translationCopiedTimer_;
};

} // namespace aidiediepaste::ui
