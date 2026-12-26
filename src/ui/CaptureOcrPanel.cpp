#include "ui/CaptureOcrPanel.h"

#include "core/capture/FloatingUiPlacement.h"
#include "core/i18n/TranslationCatalog.h"
#include "ui/ActionTooltip.h"
#include "ui/CaptureToolbarTheme.h"
#include "ui/ClipboardFileHelper.h"
#include "ui/LocalizationManager.h"
#include "ui/TranslationUiHelper.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QClipboard>
#include <QComboBox>
#include <QEnterEvent>
#include <QEvent>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <cmath>

namespace aidiediepaste::ui {
namespace {

constexpr int kCompactPanelWidthPx = 368;
constexpr int kCompactPanelHeightPx = 312;
constexpr int kExpandedPanelWidthPx = 384;
constexpr int kExpandedPanelHeightPx = 472;
constexpr int kHeaderIconButtonSize = 26;
constexpr int kCopiedFeedbackDurationMs = 2200;

int countUnicodeCodePoints(const QString& text) noexcept {
    int count = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        if (ch.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) {
            ++i;
        }
        ++count;
    }
    return count;
}

class OcrHeaderIconButton final : public QAbstractButton {
public:
    enum class IconType {
        Refresh,
        Close,
    };

    OcrHeaderIconButton(IconType type, QWidget* parent = nullptr)
        : QAbstractButton(parent), type_(type) {
        setFixedSize(kHeaderIconButtonSize, kHeaderIconButtonSize);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setMouseTracking(true);
    }

    void setTooltipText(const QString& text) {
        tooltipText_ = text;
        setAccessibleName(text);
    }
    [[nodiscard]] const QString& tooltipText() const noexcept { return tooltipText_; }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QColor bg = Qt::transparent;
        QColor fg = isEnabled() ? toolbar_theme::iconDefault() : toolbar_theme::iconDisabled();

        if (isEnabled()) {
            if (type_ == IconType::Close) {
                if (isDown()) {
                    bg = toolbar_theme::dangerPressedBg();
                    fg = toolbar_theme::dangerFg();
                } else if (hovered_) {
                    bg = toolbar_theme::dangerHoverBg();
                    fg = toolbar_theme::dangerFg();
                }
            } else {
                if (isDown()) {
                    bg = toolbar_theme::pressedBg();
                    fg = toolbar_theme::iconHover();
                } else if (hovered_) {
                    bg = toolbar_theme::hoverBg();
                    fg = toolbar_theme::iconHover();
                }
            }
        }

        if (bg.alpha() > 0) {
            p.setPen(Qt::NoPen);
            p.setBrush(bg);
            p.drawRoundedRect(r, 7.0, 7.0);
        }

        QPen pen(fg, 1.55, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        const QPointF c = rect().center() + QPointF(0.5, 0.5);
        if (type_ == IconType::Close) {
            constexpr qreal d = 4.5;
            p.drawLine(QPointF(c.x() - d, c.y() - d), QPointF(c.x() + d, c.y() + d));
            p.drawLine(QPointF(c.x() + d, c.y() - d), QPointF(c.x() - d, c.y() + d));
        } else {
            constexpr qreal rad = 5.5;
            const QRectF arcRect(c.x() - rad, c.y() - rad, rad * 2.0, rad * 2.0);
            p.drawArc(arcRect, 35 * 16, 285 * 16);

            const qreal angleRad = 35.0 * 3.14159265358979323846 / 180.0;
            const QPointF tip(c.x() + rad * std::cos(angleRad),
                              c.y() - rad * std::sin(angleRad));
            p.drawLine(tip, tip + QPointF(-3.8, -0.3));
            p.drawLine(tip, tip + QPointF(0.2, -3.8));
        }
    }

    void enterEvent(QEnterEvent* event) override {
        hovered_ = true;
        update();
        QAbstractButton::enterEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        hovered_ = false;
        update();
        QAbstractButton::leaveEvent(event);
    }

    void hideEvent(QHideEvent* event) override {
        hovered_ = false;
        QAbstractButton::hideEvent(event);
    }

private:
    IconType type_;
    QString tooltipText_;
    bool hovered_ = false;
};

class OcrPanelTextEdit final : public QPlainTextEdit {
public:
    explicit OcrPanelTextEdit(QWidget* parent = nullptr)
        : QPlainTextEdit(parent) {}

protected:
    void keyPressEvent(QKeyEvent* event) override {
        if (event != nullptr &&
            (event->matches(QKeySequence::Copy) || event->matches(QKeySequence::Cut))) {
            (void)ClipboardFileHelper::advanceClipboardGeneration();
        }
        QPlainTextEdit::keyPressEvent(event);
    }
};

} // namespace

CaptureOcrPanel::CaptureOcrPanel(LocalizationManager& localization,
                                 ActionTooltip* tooltip,
                                 QWidget* parent)
    : QWidget(parent),
      localization_(localization),
      tooltip_(tooltip) {
    // Focusable frameless floating tool window (NO WS_EX_NOACTIVATE) so users can select
    // partial text and press Ctrl+C natively inside both OCR and Translation boxes.
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setAutoFillBackground(false);
    resize(kCompactPanelWidthPx, kCompactPanelHeightPx);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 9, 10, 9);
    root->setSpacing(6);

    // Header row: [Title] [Engine Badge] [stretch] [Re-recognize] [Close]
    auto* headerRow = new QHBoxLayout();
    headerRow->setContentsMargins(2, 0, 0, 0);
    headerRow->setSpacing(6);

    titleLabel_ = new QLabel(this);
    titleLabel_->setFont(toolbar_theme::uiFont(13, QFont::DemiBold));
    titleLabel_->setStyleSheet(QStringLiteral("QLabel { color: #252348; background: transparent; }"));
    headerRow->addWidget(titleLabel_);

    engineBadge_ = new QLabel(this);
    engineBadge_->setFont(toolbar_theme::uiFont(10, QFont::Medium));
    engineBadge_->setVisible(false);
    headerRow->addWidget(engineBadge_);

    headerRow->addStretch(1);

    auto* refreshBtn = new OcrHeaderIconButton(OcrHeaderIconButton::IconType::Refresh, this);
    connect(refreshBtn, &QAbstractButton::clicked, this, &CaptureOcrPanel::rerecognizeRequested);
    refreshBtn->installEventFilter(this);
    rerecognizeButton_ = refreshBtn;
    headerRow->addWidget(refreshBtn);

    auto* closeBtn = new OcrHeaderIconButton(OcrHeaderIconButton::IconType::Close, this);
    connect(closeBtn, &QAbstractButton::clicked, this, &CaptureOcrPanel::closeRequested);
    closeBtn->installEventFilter(this);
    closeButton_ = closeBtn;
    headerRow->addWidget(closeBtn);

    root->addLayout(headerRow);

    // Body: fixed-light editable Original OCR text area immune to Windows Dark Mode
    textEdit_ = new OcrPanelTextEdit(this);
    textEdit_->setReadOnly(false);
    textEdit_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    textEdit_->setFont(toolbar_theme::uiFont(13, QFont::Normal));
    textEdit_->setStyleSheet(QStringLiteral(
        "QPlainTextEdit {"
        "  background-color: #F7F8FC;"
        "  color: #252348;"
        "  border: 1px solid #E3E5F0;"
        "  border-radius: 7px;"
        "  padding: 6px 7px;"
        "  selection-background-color: #DFE3FC;"
        "  selection-color: #252348;"
        "}"
        "QPlainTextEdit:focus {"
        "  border: 1px solid #4C45B8;"
        "  background-color: #FFFFFF;"
        "}"
        "QScrollBar:vertical {"
        "  background: transparent;"
        "  width: 7px;"
        "  margin: 2px 1px 2px 0px;"
        "}"
        "QScrollBar::handle:vertical {"
        "  background: #D2D5E3;"
        "  border-radius: 3px;"
        "  min-height: 24px;"
        "}"
        "QScrollBar::handle:vertical:hover {"
        "  background: #9CA0B8;"
        "}"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {"
        "  height: 0px;"
        "}"));
    connect(textEdit_, &QPlainTextEdit::textChanged, this, &CaptureOcrPanel::updateActionButtons);
    root->addWidget(textEdit_, 1);

    // OCR Footer row: [Status label] [stretch] [Copy All]
    auto* footerRow = new QHBoxLayout();
    footerRow->setContentsMargins(2, 0, 0, 0);
    footerRow->setSpacing(8);

    statusLabel_ = new QLabel(this);
    statusLabel_->setFont(toolbar_theme::uiFont(11, QFont::Normal));
    statusLabel_->setWordWrap(true);
    statusLabel_->setStyleSheet(QStringLiteral("QLabel { color: #6D708C; background: transparent; }"));
    footerRow->addWidget(statusLabel_, 1);

    copyAllButton_ = new QPushButton(this);
    copyAllButton_->setCursor(Qt::PointingHandCursor);
    copyAllButton_->setFocusPolicy(Qt::NoFocus);
    copyAllButton_->setFont(toolbar_theme::uiFont(12, QFont::DemiBold));
    copyAllButton_->setFixedHeight(26);
    copyAllButton_->setStyleSheet(QStringLiteral(
        "QPushButton {"
        "  background-color: #F25C3B;"
        "  color: #FFFFFF;"
        "  border: none;"
        "  border-radius: 7px;"
        "  padding: 0px 11px;"
        "}"
        "QPushButton:hover {"
        "  background-color: #E34625;"
        "}"
        "QPushButton:pressed {"
        "  background-color: #CC3A1B;"
        "}"
        "QPushButton:disabled {"
        "  background-color: #E7E9F5;"
        "  color: #A0A4BC;"
        "}"));
    connect(copyAllButton_, &QPushButton::clicked, this, &CaptureOcrPanel::copyAllText);
    footerRow->addWidget(copyAllButton_, 0, Qt::AlignRight);

    root->addLayout(footerRow);

    // Subtle divider between OCR footer and Form A translation bar
    translationDivider_ = new QFrame(this);
    translationDivider_->setFrameShape(QFrame::HLine);
    translationDivider_->setFixedHeight(1);
    translationDivider_->setStyleSheet(QStringLiteral("QFrame { background-color: #E7E9F2; border: none; }"));
    root->addWidget(translationDivider_);

    // Compact Form A translation bar: [Target Language Combo] [Translate]
    auto* translateBar = new QHBoxLayout();
    translateBar->setContentsMargins(0, 0, 0, 0);
    translateBar->setSpacing(6);

    targetLangCombo_ = new QComboBox(this);
    targetLangCombo_->setFont(toolbar_theme::uiFont(11, QFont::Medium));
    targetLangCombo_->setFixedHeight(26);
    targetLangCombo_->setCursor(Qt::PointingHandCursor);
    targetLangCombo_->setStyleSheet(QStringLiteral(
        "QComboBox {"
        "  background-color: #F5F6FB;"
        "  color: #252348;"
        "  border: 1px solid #E1E3EE;"
        "  border-radius: 6px;"
        "  padding: 2px 8px;"
        "}"
        "QComboBox:hover {"
        "  border-color: #C7CBE4;"
        "  background-color: #FFFFFF;"
        "}"
        "QComboBox::drop-down {"
        "  border: none;"
        "  width: 18px;"
        "}"
        "QComboBox QAbstractItemView {"
        "  background-color: #FFFFFF;"
        "  color: #252348;"
        "  border: 1px solid #D8DBEA;"
        "  selection-background-color: #ECEEFE;"
        "  selection-color: #312B8A;"
        "  outline: none;"
        "}"));
    connect(targetLangCombo_,
            QOverload<int>::of(&QComboBox::activated),
            this,
            &CaptureOcrPanel::onTargetLanguageActivated);
    translateBar->addWidget(targetLangCombo_, 1);

    translateButton_ = new QPushButton(this);
    translateButton_->setCursor(Qt::PointingHandCursor);
    translateButton_->setFocusPolicy(Qt::NoFocus);
    translateButton_->setFont(toolbar_theme::uiFont(12, QFont::DemiBold));
    translateButton_->setFixedHeight(26);
    translateButton_->setStyleSheet(QStringLiteral(
        "QPushButton {"
        "  background-color: #4C45B8;"
        "  color: #FFFFFF;"
        "  border: none;"
        "  border-radius: 7px;"
        "  padding: 0px 12px;"
        "}"
        "QPushButton:hover {"
        "  background-color: #3F38A6;"
        "}"
        "QPushButton:pressed {"
        "  background-color: #312B8A;"
        "}"
        "QPushButton:disabled {"
        "  background-color: #E7E9F5;"
        "  color: #A0A4BC;"
        "}"));
    connect(translateButton_,
            &QPushButton::clicked,
            this,
            &CaptureOcrPanel::onTranslateButtonClicked);
    translateBar->addWidget(translateButton_, 0, Qt::AlignRight);

    overlayButton_ = new QPushButton(this);
    overlayButton_->setCheckable(true);
    overlayButton_->setCursor(Qt::PointingHandCursor);
    overlayButton_->setFocusPolicy(Qt::NoFocus);
    overlayButton_->setFont(toolbar_theme::uiFont(12, QFont::DemiBold));
    overlayButton_->setFixedHeight(26);
    overlayButton_->setStyleSheet(QStringLiteral(
        "QPushButton {"
        "  background-color: #ECEEFE;"
        "  color: #312B8A;"
        "  border: 1px solid #CFD3F8;"
        "  border-radius: 7px;"
        "  padding: 0px 10px;"
        "}"
        "QPushButton:hover {"
        "  background-color: #E0E3FD;"
        "}"
        "QPushButton:pressed {"
        "  background-color: #D2D6FA;"
        "}"
        "QPushButton:checked {"
        "  background-color: #2563EB;"
        "  color: #FFFFFF;"
        "  border-color: #1D4ED8;"
        "}"
        "QPushButton:checked:hover {"
        "  background-color: #1D4ED8;"
        "}"
        "QPushButton:disabled {"
        "  background-color: #F1F2F8;"
        "  color: #A0A4BC;"
        "  border-color: #E5E7F0;"
        "}"));
    overlayButton_->installEventFilter(this);
    connect(overlayButton_,
            &QPushButton::clicked,
            this,
            &CaptureOcrPanel::onOverlayButtonClicked);
    translateBar->addWidget(overlayButton_, 0, Qt::AlignRight);

    root->addLayout(translateBar);

    // Expandable Form A Translation Section (hidden until Translate is triggered)
    translationSection_ = new QWidget(this);
    translationSection_->setVisible(false);
    auto* transLayout = new QVBoxLayout(translationSection_);
    transLayout->setContentsMargins(0, 2, 0, 0);
    transLayout->setSpacing(5);

    auto* transHeaderRow = new QHBoxLayout();
    transHeaderRow->setContentsMargins(2, 0, 0, 0);
    transHeaderRow->setSpacing(6);

    translationTitleLabel_ = new QLabel(translationSection_);
    translationTitleLabel_->setFont(toolbar_theme::uiFont(11, QFont::DemiBold));
    translationTitleLabel_->setStyleSheet(
        QStringLiteral("QLabel { color: #312B8A; background: transparent; }"));
    transHeaderRow->addWidget(translationTitleLabel_, 1);

    copyTranslationButton_ = new QPushButton(translationSection_);
    copyTranslationButton_->setCursor(Qt::PointingHandCursor);
    copyTranslationButton_->setFocusPolicy(Qt::NoFocus);
    copyTranslationButton_->setFont(toolbar_theme::uiFont(11, QFont::DemiBold));
    copyTranslationButton_->setFixedHeight(23);
    copyTranslationButton_->setStyleSheet(QStringLiteral(
        "QPushButton {"
        "  background-color: #ECEEFE;"
        "  color: #312B8A;"
        "  border: 1px solid #D5D8F6;"
        "  border-radius: 6px;"
        "  padding: 0px 9px;"
        "}"
        "QPushButton:hover {"
        "  background-color: #E0E3FD;"
        "}"
        "QPushButton:pressed {"
        "  background-color: #D2D6FA;"
        "}"
        "QPushButton:disabled {"
        "  background-color: #F2F3F8;"
        "  color: #A0A4BC;"
        "  border-color: #E5E7F0;"
        "}"));
    connect(copyTranslationButton_,
            &QPushButton::clicked,
            this,
            &CaptureOcrPanel::copyTranslatedText);
    transHeaderRow->addWidget(copyTranslationButton_, 0, Qt::AlignRight);

    transLayout->addLayout(transHeaderRow);

    translationEdit_ = new OcrPanelTextEdit(translationSection_);
    translationEdit_->setReadOnly(true);
    translationEdit_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    translationEdit_->setFont(toolbar_theme::uiFont(13, QFont::Normal));
    translationEdit_->setStyleSheet(QStringLiteral(
        "QPlainTextEdit {"
        "  background-color: #F4F5FB;"
        "  color: #252348;"
        "  border: 1px solid #DFE2F2;"
        "  border-radius: 7px;"
        "  padding: 6px 7px;"
        "  selection-background-color: #DFE3FC;"
        "  selection-color: #252348;"
        "}"
        "QPlainTextEdit:focus {"
        "  border: 1px solid #4C45B8;"
        "  background-color: #FFFFFF;"
        "}"
        "QScrollBar:vertical {"
        "  background: transparent;"
        "  width: 7px;"
        "  margin: 2px 1px 2px 0px;"
        "}"
        "QScrollBar::handle:vertical {"
        "  background: #D2D5E3;"
        "  border-radius: 3px;"
        "  min-height: 24px;"
        "}"
        "QScrollBar::handle:vertical:hover {"
        "  background: #9CA0B8;"
        "}"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {"
        "  height: 0px;"
        "}"));
    transLayout->addWidget(translationEdit_, 1);

    translationStatusLabel_ = new QLabel(translationSection_);
    translationStatusLabel_->setFont(toolbar_theme::uiFont(11, QFont::Normal));
    translationStatusLabel_->setWordWrap(true);
    translationStatusLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    translationStatusLabel_->setStyleSheet(
        QStringLiteral("QLabel { color: #6D708C; background: transparent; }"));
    translationStatusLabel_->setVisible(false);
    transLayout->addWidget(translationStatusLabel_);

    root->addWidget(translationSection_, 1);

    copiedFeedbackTimer_.setSingleShot(true);
    connect(&copiedFeedbackTimer_, &QTimer::timeout, this, [this]() {
        if (statusKind_ == StatusKind::Copied) {
            statusKind_ = statusBeforeCopied_;
            updateStatusLabel();
        }
    });

    translationCopiedTimer_.setSingleShot(true);
    connect(&translationCopiedTimer_, &QTimer::timeout, this, [this]() {
        if (translationStatusKind_ == TranslationStatusKind::Copied) {
            translationStatusKind_ = translationStatusBeforeCopied_;
            updateTranslationLabels();
        }
    });

    connect(&localization_,
            &LocalizationManager::languageChanged,
            this,
            &CaptureOcrPanel::retranslateUi);

    retranslateUi();
    updateActionButtons();
}

void CaptureOcrPanel::positionOutsideSelection(const QRect& selectionLogicalDesktop,
                                               const QRect& avoidToolbarLogicalDesktop,
                                               const QRect& monitorLogicalBounds,
                                               QScreen* targetScreen) {
    const core::LogicalRect sel{
        selectionLogicalDesktop.x(),
        selectionLogicalDesktop.y(),
        selectionLogicalDesktop.width(),
        selectionLogicalDesktop.height(),
    };
    const core::LogicalRect avoid{
        avoidToolbarLogicalDesktop.x(),
        avoidToolbarLogicalDesktop.y(),
        avoidToolbarLogicalDesktop.width(),
        avoidToolbarLogicalDesktop.height(),
    };
    const core::LogicalRect mon{
        monitorLogicalBounds.x(),
        monitorLogicalBounds.y(),
        monitorLogicalBounds.width(),
        monitorLogicalBounds.height(),
    };

    const int baseW = translationExpanded_ ? kExpandedPanelWidthPx : kCompactPanelWidthPx;
    const int baseH = translationExpanded_ ? kExpandedPanelHeightPx : kCompactPanelHeightPx;
    const int desiredW = std::max(270, std::min(baseW, mon.width - 24));
    const int desiredH = std::max(240, std::min(baseH, mon.height - 24));

    const core::LogicalRect placed = core::computeOcrSidePanelRect(
        sel,
        avoid,
        desiredW,
        desiredH,
        mon,
        toolbar_theme::kToolbarGap,
        toolbar_theme::kScreenMargin);

    if (targetScreen != nullptr) {
        if (windowHandle() == nullptr) {
            createWinId();
        }
        if (windowHandle() != nullptr && windowHandle()->screen() != targetScreen) {
            windowHandle()->setScreen(targetScreen);
        }
    }

    setGeometry(placed.x, placed.y, placed.width, placed.height);
}

void CaptureOcrPanel::setRecognizing(bool rapidAvailableHint) {
    copiedFeedbackTimer_.stop();
    isRecognizing_ = true;
    statusKind_ = StatusKind::Recognizing;
    statusBeforeCopied_ = StatusKind::Recognizing;
    recognizedCharCount_ = 0;
    lastErrorKind_ = platform::OcrErrorKind::None;
    lastErrorTag_.clear();
    activeEngine_ = rapidAvailableHint ? platform::OcrEngineKind::RapidOcr
                                       : platform::OcrEngineKind::WindowsOcr;
    textEdit_->clear();
    hasOverlayBoxes_ = false;
    clearTranslation(true);
    updateEngineTag();
    updateStatusLabel();
    updateActionButtons();
}

void CaptureOcrPanel::setRecognitionResult(const platform::OcrResultData& result) {
    copiedFeedbackTimer_.stop();
    isRecognizing_ = false;
    hasOverlayBoxes_ = result.ok && !result.textLines.empty();
    if (result.engineKind != platform::OcrEngineKind::None) {
        activeEngine_ = result.engineKind;
    }

    if (result.ok) {
        const QString text = QString::fromUtf8(
            result.recognizedText.data(),
            static_cast<qsizetype>(result.recognizedText.size()));
        textEdit_->setPlainText(text);

        if (text.trimmed().isEmpty()) {
            statusKind_ = StatusKind::NoText;
            recognizedCharCount_ = 0;
        } else {
            statusKind_ = StatusKind::RecognizedCount;
            recognizedCharCount_ = countUnicodeCodePoints(text);
        }
        statusBeforeCopied_ = statusKind_;
    } else if (result.errorKind == platform::OcrErrorKind::Cancelled) {
        statusKind_ = StatusKind::Idle;
        statusBeforeCopied_ = StatusKind::Idle;
    } else {
        statusKind_ = StatusKind::Error;
        statusBeforeCopied_ = StatusKind::Error;
        lastErrorKind_ = result.errorKind;
        lastErrorTag_ = result.usedLanguageTag;
    }

    updateEngineTag();
    updateStatusLabel();
    updateActionButtons();
}

void CaptureOcrPanel::focusEditor() {
    if (textEdit_ != nullptr) {
        textEdit_->setFocus(Qt::OtherFocusReason);
    }
}

void CaptureOcrPanel::setTargetLanguage(core::TranslationTargetLanguage language) {
    targetLanguage_ = language;
    populateTargetLanguageCombo(targetLangCombo_, localization_, targetLanguage_);
}

void CaptureOcrPanel::setTranslating() {
    translationCopiedTimer_.stop();
    isTranslating_ = true;
    isOverlayTranslating_ = false;
    hasResolvedTarget_ = false;
    lastTranslationError_ = {};
    translationStatusKind_ = TranslationStatusKind::Translating;
    translationStatusBeforeCopied_ = TranslationStatusKind::Translating;
    translationEdit_->clear();
    setTranslationExpanded(true);
    updateTranslationLabels();
    updateActionButtons();
}

void CaptureOcrPanel::setTranslationResult(const platform::TranslationResult& result) {
    translationCopiedTimer_.stop();
    isTranslating_ = false;
    setTranslationExpanded(true);

    if (result.ok) {
        hasResolvedTarget_ = true;
        resolvedTargetLanguage_ = result.resolvedTargetLanguage;
        translationEdit_->setPlainText(QString::fromUtf8(
            result.translatedText.data(),
            static_cast<qsizetype>(result.translatedText.size())));
        translationStatusKind_ = TranslationStatusKind::Done;
        translationStatusBeforeCopied_ = TranslationStatusKind::Done;
        lastTranslationError_ = {};
    } else if (result.errorKind == platform::TranslationErrorKind::Cancelled) {
        translationStatusKind_ = TranslationStatusKind::Idle;
        translationStatusBeforeCopied_ = TranslationStatusKind::Idle;
    } else {
        hasResolvedTarget_ = false;
        translationEdit_->clear();
        translationStatusKind_ = TranslationStatusKind::Error;
        translationStatusBeforeCopied_ = TranslationStatusKind::Error;
        lastTranslationError_ = result;
    }

    updateTranslationLabels();
    updateActionButtons();
}

void CaptureOcrPanel::clearTranslation(bool collapseSection) {
    translationCopiedTimer_.stop();
    isTranslating_ = false;
    isOverlayTranslating_ = false;
    overlayActive_ = false;
    overlayBlockCount_ = 0;
    if (overlayButton_ != nullptr) {
        const QSignalBlocker blocker(overlayButton_);
        overlayButton_->setChecked(false);
    }
    hasResolvedTarget_ = false;
    translationStatusKind_ = TranslationStatusKind::Idle;
    translationStatusBeforeCopied_ = TranslationStatusKind::Idle;
    lastTranslationError_ = {};
    if (translationEdit_ != nullptr) {
        translationEdit_->clear();
    }
    if (collapseSection) {
        setTranslationExpanded(false);
    }
    updateTranslationLabels();
    updateActionButtons();
}

void CaptureOcrPanel::setOverlayAvailable(bool available) {
    hasOverlayBoxes_ = available;
    if (!available) {
        overlayActive_ = false;
        isOverlayTranslating_ = false;
        if (overlayButton_ != nullptr) {
            const QSignalBlocker blocker(overlayButton_);
            overlayButton_->setChecked(false);
        }
    }
    updateActionButtons();
}

void CaptureOcrPanel::setOverlayActive(bool active) {
    overlayActive_ = active;
    if (!active) {
        isOverlayTranslating_ = false;
        if (translationStatusKind_ == TranslationStatusKind::OverlayReady ||
            translationStatusKind_ == TranslationStatusKind::Translating) {
            translationStatusKind_ =
                hasResolvedTarget_ ? TranslationStatusKind::Done : TranslationStatusKind::Idle;
            translationStatusBeforeCopied_ = translationStatusKind_;
        }
    }
    if (overlayButton_ != nullptr) {
        const QSignalBlocker blocker(overlayButton_);
        overlayButton_->setChecked(active);
    }
    updateTranslationLabels();
    updateActionButtons();
}

void CaptureOcrPanel::setOverlayTranslating() {
    translationCopiedTimer_.stop();
    isTranslating_ = false;
    isOverlayTranslating_ = true;
    overlayActive_ = true;
    if (overlayButton_ != nullptr) {
        const QSignalBlocker blocker(overlayButton_);
        overlayButton_->setChecked(true);
    }
    lastTranslationError_ = {};
    translationStatusKind_ = TranslationStatusKind::Translating;
    translationStatusBeforeCopied_ = TranslationStatusKind::Translating;
    setTranslationExpanded(true);
    updateTranslationLabels();
    updateActionButtons();
}

void CaptureOcrPanel::setOverlayResult(const QString& combinedText,
                                       core::TranslationTargetLanguage resolvedTarget,
                                       std::size_t patchCount) {
    translationCopiedTimer_.stop();
    isTranslating_ = false;
    isOverlayTranslating_ = false;
    overlayActive_ = true;
    overlayBlockCount_ = patchCount;
    hasResolvedTarget_ = true;
    resolvedTargetLanguage_ = resolvedTarget;
    lastTranslationError_ = {};
    if (overlayButton_ != nullptr) {
        const QSignalBlocker blocker(overlayButton_);
        overlayButton_->setChecked(true);
    }
    if (translationEdit_ != nullptr) {
        translationEdit_->setPlainText(combinedText);
    }
    setTranslationExpanded(true);
    translationStatusKind_ = TranslationStatusKind::OverlayReady;
    translationStatusBeforeCopied_ = TranslationStatusKind::OverlayReady;
    updateTranslationLabels();
    updateActionButtons();
}

void CaptureOcrPanel::setOverlayError(const platform::TranslationResult& error) {
    translationCopiedTimer_.stop();
    isTranslating_ = false;
    isOverlayTranslating_ = false;
    overlayActive_ = false;
    overlayBlockCount_ = 0;
    if (overlayButton_ != nullptr) {
        const QSignalBlocker blocker(overlayButton_);
        overlayButton_->setChecked(false);
    }
    setTranslationExpanded(true);
    lastTranslationError_ = error;
    translationStatusKind_ = TranslationStatusKind::Error;
    translationStatusBeforeCopied_ = TranslationStatusKind::Error;
    updateTranslationLabels();
    updateActionButtons();
}

void CaptureOcrPanel::setOverlayNoRegions() {
    translationCopiedTimer_.stop();
    isTranslating_ = false;
    isOverlayTranslating_ = false;
    overlayActive_ = false;
    overlayBlockCount_ = 0;
    if (overlayButton_ != nullptr) {
        const QSignalBlocker blocker(overlayButton_);
        overlayButton_->setChecked(false);
    }
    setTranslationExpanded(true);
    lastTranslationError_ = {};
    translationStatusKind_ = TranslationStatusKind::NoOverlayRegions;
    translationStatusBeforeCopied_ = TranslationStatusKind::NoOverlayRegions;
    updateTranslationLabels();
    updateActionButtons();
}

bool CaptureOcrPanel::isPanelObject(const QObject* watched) const noexcept {
    if (watched == nullptr) {
        return false;
    }
    if (windowHandle() != nullptr && watched == windowHandle()) {
        return true;
    }
    if (targetLangCombo_ != nullptr) {
        if (QAbstractItemView* view = targetLangCombo_->view()) {
            if (QWidget* popupWin = view->window()) {
                if (watched == popupWin ||
                    (popupWin->windowHandle() != nullptr && watched == popupWin->windowHandle())) {
                    return true;
                }
                for (const QObject* cur = watched; cur != nullptr; cur = cur->parent()) {
                    if (cur == popupWin) {
                        return true;
                    }
                }
            }
        }
    }
    for (const QObject* cur = watched; cur != nullptr; cur = cur->parent()) {
        if (cur == this) {
            return true;
        }
    }
    return false;
}

bool CaptureOcrPanel::hasOpenComboPopup() const noexcept {
    if (targetLangCombo_ == nullptr) {
        return false;
    }
    const QAbstractItemView* view = targetLangCombo_->view();
    return view != nullptr && view->isVisible();
}

void CaptureOcrPanel::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    toolbar_theme::paintRoundedSurface(painter, rect(), toolbar_theme::kSurfaceRadius);
}

void CaptureOcrPanel::hideEvent(QHideEvent* event) {
    copiedFeedbackTimer_.stop();
    translationCopiedTimer_.stop();
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    if (targetLangCombo_ != nullptr) {
        targetLangCombo_->hidePopup();
    }
    QWidget::hideEvent(event);
}

bool CaptureOcrPanel::eventFilter(QObject* watched, QEvent* event) {
    if (tooltip_ && event != nullptr) {
        if (auto* btn = dynamic_cast<OcrHeaderIconButton*>(watched)) {
            if (event->type() == QEvent::Enter) {
                if (btn->isEnabled() && !btn->tooltipText().isEmpty()) {
                    tooltip_->requestForWidget(btn, btn->tooltipText());
                }
            } else if (event->type() == QEvent::Leave) {
                tooltip_->leaveHostBar();
            } else if (event->type() == QEvent::MouseButtonPress) {
                tooltip_->dismissImmediately();
            }
        } else if (watched == overlayButton_ && overlayButton_ != nullptr) {
            if (event->type() == QEvent::Enter) {
                if (overlayButton_->isEnabled()) {
                    tooltip_->requestForWidget(
                        overlayButton_,
                        localization_.tr(core::TextKey::TranslationButtonOverlayTooltip));
                }
            } else if (event->type() == QEvent::Leave) {
                tooltip_->leaveHostBar();
            } else if (event->type() == QEvent::MouseButtonPress) {
                tooltip_->dismissImmediately();
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void CaptureOcrPanel::copyAllText() {
    const QString text = textEdit_->toPlainText();
    if (text.isEmpty()) {
        return;
    }

    (void)ClipboardFileHelper::advanceClipboardGeneration();
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }

    if (statusKind_ != StatusKind::Copied) {
        statusBeforeCopied_ = statusKind_;
    }
    statusKind_ = StatusKind::Copied;
    updateStatusLabel();
    copiedFeedbackTimer_.start(kCopiedFeedbackDurationMs);
}

void CaptureOcrPanel::copyTranslatedText() {
    const QString text = translationEdit_->toPlainText();
    if (text.isEmpty()) {
        return;
    }

    (void)ClipboardFileHelper::advanceClipboardGeneration();
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }

    if (translationStatusKind_ != TranslationStatusKind::Copied) {
        translationStatusBeforeCopied_ = translationStatusKind_;
    }
    translationStatusKind_ = TranslationStatusKind::Copied;
    updateTranslationLabels();
    translationCopiedTimer_.start(kCopiedFeedbackDurationMs);
}

void CaptureOcrPanel::onTargetLanguageActivated(int index) {
    if (index < 0 || index >= targetLangCombo_->count()) {
        return;
    }
    const auto chosen =
        static_cast<core::TranslationTargetLanguage>(targetLangCombo_->itemData(index).toInt());
    if (chosen == targetLanguage_) {
        return;
    }
    targetLanguage_ = chosen;
    emit targetLanguageChanged(targetLanguage_);
}

void CaptureOcrPanel::onTranslateButtonClicked() {
    const QString source = textEdit_->toPlainText().trimmed();
    if (source.isEmpty()) {
        return;
    }
    emit translateRequested(source, targetLanguage_);
}

void CaptureOcrPanel::onOverlayButtonClicked(bool checked) {
    if (!hasOverlayBoxes_) {
        setOverlayActive(false);
        return;
    }
    emit overlayToggled(checked, targetLanguage_);
}

void CaptureOcrPanel::setTranslationExpanded(bool expanded) {
    if (translationExpanded_ == expanded) {
        return;
    }
    translationExpanded_ = expanded;
    if (translationSection_ != nullptr) {
        translationSection_->setVisible(expanded);
    }
    emit panelSizeChanged();
}

void CaptureOcrPanel::updateActionButtons() {
    const bool hasSource = !textEdit_->toPlainText().trimmed().isEmpty();
    const bool canCopy = !isRecognizing_ && hasSource;
    if (copyAllButton_ != nullptr) {
        copyAllButton_->setEnabled(canCopy);
    }
    if (rerecognizeButton_ != nullptr) {
        rerecognizeButton_->setEnabled(!isRecognizing_);
    }
    if (translateButton_ != nullptr) {
        translateButton_->setEnabled(
            !isRecognizing_ && !isTranslating_ && !isOverlayTranslating_ && hasSource);
        translateButton_->setText(localization_.tr(
            isTranslating_ ? core::TextKey::TranslationButtonTranslating
                           : core::TextKey::TranslationButtonTranslate));
    }
    if (overlayButton_ != nullptr) {
        overlayButton_->setEnabled(!isRecognizing_ && !isTranslating_ && hasOverlayBoxes_);
        overlayButton_->setText(localization_.tr(
            isOverlayTranslating_ ? core::TextKey::TranslationButtonTranslating
                                  : core::TextKey::TranslationButtonOverlay));
    }
    if (copyTranslationButton_ != nullptr) {
        const bool hasTranslated =
            !isTranslating_ && !isOverlayTranslating_ && translationEdit_ != nullptr &&
            !translationEdit_->toPlainText().trimmed().isEmpty();
        copyTranslationButton_->setEnabled(hasTranslated);
    }
}

void CaptureOcrPanel::updateEngineTag() {
    if (engineBadge_ == nullptr) {
        return;
    }

    if (activeEngine_ == platform::OcrEngineKind::RapidOcr) {
        engineBadge_->setText(localization_.tr(core::TextKey::OcrEngineTagRapid));
        engineBadge_->setStyleSheet(QStringLiteral(
            "QLabel {"
            "  background-color: #ECEEFE;"
            "  color: #312B8A;"
            "  border: 1px solid #CFD3F8;"
            "  border-radius: 6px;"
            "  padding: 1px 6px;"
            "}"));
        engineBadge_->setVisible(true);
    } else if (activeEngine_ == platform::OcrEngineKind::WindowsOcr) {
        engineBadge_->setText(localization_.tr(core::TextKey::OcrEngineTagWindows));
        engineBadge_->setStyleSheet(QStringLiteral(
            "QLabel {"
            "  background-color: #F3F4FA;"
            "  color: #5A5D7A;"
            "  border: 1px solid #E1E3EE;"
            "  border-radius: 6px;"
            "  padding: 1px 6px;"
            "}"));
        engineBadge_->setVisible(true);
    } else {
        engineBadge_->setVisible(false);
    }
}

void CaptureOcrPanel::updateStatusLabel() {
    if (statusLabel_ == nullptr) {
        return;
    }

    switch (statusKind_) {
    case StatusKind::Idle:
        statusLabel_->clear();
        statusLabel_->setStyleSheet(QStringLiteral("QLabel { color: #6D708C; background: transparent; }"));
        return;
    case StatusKind::Recognizing:
        statusLabel_->setText(localization_.tr(core::TextKey::OcrStatusRecognizing));
        statusLabel_->setStyleSheet(QStringLiteral("QLabel { color: #3B349E; background: transparent; }"));
        return;
    case StatusKind::RecognizedCount:
        statusLabel_->setText(
            localization_.tr(core::TextKey::OcrStatusRecognizedCountShort).arg(recognizedCharCount_));
        statusLabel_->setStyleSheet(QStringLiteral("QLabel { color: #6D708C; background: transparent; }"));
        return;
    case StatusKind::NoText:
        statusLabel_->setText(localization_.tr(core::TextKey::OcrStatusNoTextShort));
        statusLabel_->setStyleSheet(QStringLiteral("QLabel { color: #6D708C; background: transparent; }"));
        return;
    case StatusKind::Copied:
        statusLabel_->setText(localization_.tr(core::TextKey::OcrStatusCopiedShort));
        statusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #16A34A; font-weight: 600; background: transparent; }"));
        return;
    case StatusKind::Error: {
        QString message;
        switch (lastErrorKind_) {
        case platform::OcrErrorKind::EmptyImage:
            message = localization_.tr(core::TextKey::OcrErrEmptyImage);
            break;
        case platform::OcrErrorKind::NoLanguagePackInstalled:
            message = localization_.tr(core::TextKey::OcrErrNoLanguagePack);
            break;
        case platform::OcrErrorKind::LanguageNotSupported: {
            const QString tagQ = QString::fromUtf8(
                lastErrorTag_.data(), static_cast<qsizetype>(lastErrorTag_.size()));
            message = localization_.tr(core::TextKey::OcrErrLanguageNotSupported).arg(tagQ);
            break;
        }
        case platform::OcrErrorKind::InitFailed:
            message = localization_.tr(core::TextKey::OcrErrInitFailed);
            break;
        case platform::OcrErrorKind::Timeout:
            message = localization_.tr(core::TextKey::OcrErrTimeout);
            break;
        case platform::OcrErrorKind::RecognitionFailed:
        case platform::OcrErrorKind::None:
        case platform::OcrErrorKind::Cancelled:
            message = localization_.tr(core::TextKey::OcrErrRecognitionFailed);
            break;
        }
        statusLabel_->setText(message);
        statusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #DC2626; font-weight: 500; background: transparent; }"));
        return;
    }
    }
}

void CaptureOcrPanel::updateTranslationLabels() {
    if (translationTitleLabel_ != nullptr) {
        if (hasResolvedTarget_) {
            translationTitleLabel_->setText(
                localization_.tr(core::TextKey::TranslationPaneTitle)
                    .arg(targetLanguageDisplayName(localization_, resolvedTargetLanguage_)));
        } else {
            translationTitleLabel_->setText(
                localization_.tr(core::TextKey::TranslationPaneTitlePlain));
        }
    }

    if (translationStatusLabel_ == nullptr) {
        return;
    }

    switch (translationStatusKind_) {
    case TranslationStatusKind::Idle:
        translationStatusLabel_->clear();
        translationStatusLabel_->setVisible(false);
        return;
    case TranslationStatusKind::Translating:
        translationStatusLabel_->setText(
            localization_.tr(core::TextKey::TranslationStatusTranslating));
        translationStatusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #3B349E; background: transparent; }"));
        translationStatusLabel_->setVisible(true);
        return;
    case TranslationStatusKind::Done:
        translationStatusLabel_->setText(
            localization_.tr(core::TextKey::TranslationStatusDone)
                .arg(targetLanguageDisplayName(localization_, resolvedTargetLanguage_)));
        translationStatusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #6D708C; background: transparent; }"));
        translationStatusLabel_->setVisible(true);
        return;
    case TranslationStatusKind::OverlayReady:
        translationStatusLabel_->setText(
            localization_.tr(core::TextKey::TranslationStatusOverlayReady)
                .arg(static_cast<qulonglong>(overlayBlockCount_)));
        translationStatusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #16A34A; font-weight: 500; background: transparent; }"));
        translationStatusLabel_->setVisible(true);
        return;
    case TranslationStatusKind::Copied:
        translationStatusLabel_->setText(
            localization_.tr(core::TextKey::TranslationStatusCopiedShort));
        translationStatusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #16A34A; font-weight: 600; background: transparent; }"));
        translationStatusLabel_->setVisible(true);
        return;
    case TranslationStatusKind::NoOverlayRegions:
        translationStatusLabel_->setText(
            localization_.tr(core::TextKey::TranslationErrNoOverlayRegions));
        translationStatusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #DC2626; font-weight: 500; background: transparent; }"));
        translationStatusLabel_->setVisible(true);
        return;
    case TranslationStatusKind::Error:
        translationStatusLabel_->setText(
            formatTranslationError(localization_, lastTranslationError_, true));
        translationStatusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #DC2626; font-weight: 500; background: transparent; }"));
        translationStatusLabel_->setVisible(true);
        return;
    }
}

void CaptureOcrPanel::retranslateUi() {
    if (titleLabel_ != nullptr) {
        titleLabel_->setText(localization_.tr(core::TextKey::OcrPanelTitle));
    }
    if (auto* refreshBtn = dynamic_cast<OcrHeaderIconButton*>(rerecognizeButton_)) {
        refreshBtn->setTooltipText(localization_.tr(core::TextKey::OcrPanelTooltipRerecognize));
    }
    if (auto* closeBtn = dynamic_cast<OcrHeaderIconButton*>(closeButton_)) {
        closeBtn->setTooltipText(localization_.tr(core::TextKey::OcrPanelTooltipClose));
    }
    if (textEdit_ != nullptr) {
        textEdit_->setPlaceholderText(localization_.tr(core::TextKey::OcrTextPlaceholder));
    }
    if (copyAllButton_ != nullptr) {
        copyAllButton_->setText(localization_.tr(core::TextKey::OcrButtonCopyAll));
    }
    populateTargetLanguageCombo(targetLangCombo_, localization_, targetLanguage_);
    if (overlayButton_ != nullptr) {
        overlayButton_->setAccessibleName(
            localization_.tr(core::TextKey::TranslationButtonOverlayTooltip));
    }
    if (copyTranslationButton_ != nullptr) {
        copyTranslationButton_->setText(localization_.tr(core::TextKey::TranslationButtonCopy));
    }
    if (translationEdit_ != nullptr) {
        translationEdit_->setPlaceholderText(localization_.tr(core::TextKey::TranslationPlaceholder));
    }
    updateEngineTag();
    updateStatusLabel();
    updateTranslationLabels();
    updateActionButtons();
}

} // namespace aidiediepaste::ui
