#pragma once

#include "platform/IOcrService.h"

#include <QPointer>
#include <QRect>
#include <QTimer>
#include <QWidget>

#include <string>

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QScreen;

namespace aidiediepaste::ui {

class ActionTooltip;
class LocalizationManager;

// Theme-independent fixed-light external floating side panel for in-capture offline OCR.
// - Positioned strictly outside the capture selection rectangle via core::computeOcrSidePanelRect().
// - Focusable (NO WS_EX_NOACTIVATE) so users can select partial text and press Ctrl+C natively.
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

    // Matches both Pass-1 QWidgetWindow* (`windowHandle()`) and Pass-2 QWidget* / descendants.
    [[nodiscard]] bool isPanelObject(const QObject* watched) const noexcept;

signals:
    void rerecognizeRequested();
    void closeRequested();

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

    void copyAllText();
    void updateActionButtons();
    void updateEngineTag();
    void updateStatusLabel();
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

    bool isRecognizing_ = false;
    StatusKind statusKind_ = StatusKind::Idle;
    StatusKind statusBeforeCopied_ = StatusKind::Idle;
    int recognizedCharCount_ = 0;
    platform::OcrEngineKind activeEngine_ = platform::OcrEngineKind::None;
    platform::OcrErrorKind lastErrorKind_ = platform::OcrErrorKind::None;
    std::string lastErrorTag_;
    QTimer copiedFeedbackTimer_;
};

} // namespace aidiediepaste::ui
