#include "ui/OcrResultDialog.h"

#include "core/capture/FloatingUiPlacement.h"
#include "core/config/AppSettings.h"
#include "core/i18n/TranslationCatalog.h"
#include "platform/ISecretProtector.h"
#include "ui/ClipboardFileHelper.h"
#include "ui/LocalizationManager.h"
#include "ui/TranslationUiHelper.h"

#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QCursor>
#include <QFont>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QMetaObject>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QWindow>
#include <QtLogging>

#include <algorithm>
#include <cctype>
#include <utility>

namespace aidiediepaste::ui {
namespace {

bool equalsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) {
            return false;
        }
    }
    return true;
}

bool isAutoTag(std::string_view tag) noexcept {
    return tag.empty() || equalsIgnoreCaseAscii(tag, core::AppSettings::kDefaultOcrLanguageTag);
}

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

} // namespace

OcrResultDialog::OcrResultDialog(core::AppSettings& settings,
                                 LocalizationManager& localization,
                                 platform::IOcrService& ocrService,
                                 platform::ISecretProtector& secretProtector,
                                 platform::ITranslationService& translationService,
                                 QWidget* parent)
    : QDialog(parent),
      settings_(settings),
      localization_(localization),
      ocrService_(ocrService),
      secretProtector_(secretProtector),
      translationService_(translationService),
      selectedLanguageTag_(settings.ocrLanguageTag()),
      targetLanguage_(settings.translationTargetLanguage()) {
    setWindowFlags((windowFlags() & ~Qt::WindowContextHelpButtonHint) | Qt::Window);
    setModal(false);
    setMinimumSize(460, 320);
    resize(580, 420);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(9);

    // Top row: OCR language selector + engine badge
    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(8);

    languageLabel_ = new QLabel(this);
    topRow->addWidget(languageLabel_);

    languageCombo_ = new QComboBox(this);
    languageCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    languageCombo_->setMinimumContentsLength(20);
    connect(languageCombo_,
            QOverload<int>::of(&QComboBox::activated),
            this,
            &OcrResultDialog::onLanguageActivated);
    topRow->addWidget(languageCombo_, 1);

    engineBadge_ = new QLabel(this);
    engineBadge_->setVisible(false);
    topRow->addWidget(engineBadge_, 0, Qt::AlignVCenter);

    root->addLayout(topRow);

    // Original OCR editable text area
    textEdit_ = new QPlainTextEdit(this);
    textEdit_->setReadOnly(false);
    textEdit_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    QFont editorFont;
    editorFont.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Microsoft YaHei UI")});
    editorFont.setPointSizeF(10.5);
    textEdit_->setFont(editorFont);
    connect(textEdit_, &QPlainTextEdit::textChanged, this, &OcrResultDialog::updateActionButtons);
    root->addWidget(textEdit_, 1);

    // Form A Translation control bar: [Target:] [Combo] [Translate] [Translation Settings...]
    auto* transBar = new QHBoxLayout();
    transBar->setContentsMargins(0, 0, 0, 0);
    transBar->setSpacing(8);

    targetLangLabel_ = new QLabel(this);
    transBar->addWidget(targetLangLabel_);

    targetLangCombo_ = new QComboBox(this);
    targetLangCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    targetLangCombo_->setMinimumContentsLength(14);
    connect(targetLangCombo_,
            QOverload<int>::of(&QComboBox::activated),
            this,
            &OcrResultDialog::onTargetLanguageActivated);
    transBar->addWidget(targetLangCombo_, 1);

    translateButton_ = new QPushButton(this);
    translateButton_->setAutoDefault(false);
    connect(translateButton_, &QPushButton::clicked, this, &OcrResultDialog::startTranslation);
    transBar->addWidget(translateButton_);

    translationSettingsButton_ = new QPushButton(this);
    translationSettingsButton_->setAutoDefault(false);
    connect(translationSettingsButton_,
            &QPushButton::clicked,
            this,
            &OcrResultDialog::openTranslationSettingsRequested);
    transBar->addWidget(translationSettingsButton_);

    root->addLayout(transBar);

    // Expandable Form A Translation Section (hidden until Translate is triggered)
    translationSection_ = new QWidget(this);
    translationSection_->setVisible(false);
    auto* transLayout = new QVBoxLayout(translationSection_);
    transLayout->setContentsMargins(0, 2, 0, 0);
    transLayout->setSpacing(6);

    auto* transHeader = new QHBoxLayout();
    transHeader->setContentsMargins(0, 0, 0, 0);
    transHeader->setSpacing(8);

    translationTitleLabel_ = new QLabel(translationSection_);
    QFont boldFont = translationTitleLabel_->font();
    boldFont.setBold(true);
    translationTitleLabel_->setFont(boldFont);
    transHeader->addWidget(translationTitleLabel_, 1);

    copyTranslationButton_ = new QPushButton(translationSection_);
    copyTranslationButton_->setAutoDefault(false);
    connect(copyTranslationButton_,
            &QPushButton::clicked,
            this,
            &OcrResultDialog::copyTranslatedText);
    transHeader->addWidget(copyTranslationButton_);

    transLayout->addLayout(transHeader);

    translationEdit_ = new QPlainTextEdit(translationSection_);
    translationEdit_->setReadOnly(true);
    translationEdit_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    translationEdit_->setFont(editorFont);
    transLayout->addWidget(translationEdit_, 1);

    translationStatusLabel_ = new QLabel(translationSection_);
    translationStatusLabel_->setWordWrap(true);
    translationStatusLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    translationStatusLabel_->setVisible(false);
    transLayout->addWidget(translationStatusLabel_);

    root->addWidget(translationSection_, 1);

    // OCR Status / error banner
    statusLabel_ = new QLabel(this);
    statusLabel_->setWordWrap(true);
    statusLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(statusLabel_);

    // Bottom buttons: [stretch] [Copy All] [Copy & Close] [Close]
    auto* buttonRow = new QHBoxLayout();
    buttonRow->setSpacing(8);
    buttonRow->addStretch(1);

    copyAllButton_ = new QPushButton(this);
    copyAllButton_->setAutoDefault(false);
    connect(copyAllButton_, &QPushButton::clicked, this, &OcrResultDialog::copyAllText);
    buttonRow->addWidget(copyAllButton_);

    copyAndCloseButton_ = new QPushButton(this);
    copyAndCloseButton_->setAutoDefault(false);
    connect(copyAndCloseButton_, &QPushButton::clicked, this, &OcrResultDialog::copyAllAndClose);
    buttonRow->addWidget(copyAndCloseButton_);

    closeButton_ = new QPushButton(this);
    closeButton_->setAutoDefault(false);
    connect(closeButton_, &QPushButton::clicked, this, &QDialog::close);
    buttonRow->addWidget(closeButton_);

    root->addLayout(buttonRow);

    connect(&localization_,
            &LocalizationManager::languageChanged,
            this,
            &OcrResultDialog::retranslateUi);

    retranslateUi();
    updateActionButtons();
}

OcrResultDialog::~OcrResultDialog() {
    releaseResources();
}

void OcrResultDialog::startRecognition(QImage image,
                                       const QRect& anchorLogicalRect,
                                       QScreen* targetScreen) {
    sourceImage_ = std::move(image);
    selectedLanguageTag_ = settings_.ocrLanguageTag();
    targetLanguage_ = settings_.translationTargetLanguage();

    if (const auto cached = ocrService_.availableLanguages(); !cached.empty()) {
        availableLanguages_ = cached;
        languagesLoaded_ = true;
    }

    populateLanguageCombo();
    populateTargetLanguageCombo(targetLangCombo_, localization_, targetLanguage_);
    cancelTranslation();
    clearTranslation(true);
    positionForAnchorOrScreen(anchorLogicalRect, targetScreen);

    if (isMinimized()) {
        showNormal();
    } else {
        show();
    }
    raise();
    activateWindow();

    runOcrForCurrentImage();
}

void OcrResultDialog::onTranslationSettingsUpdated() {
    targetLanguage_ = settings_.translationTargetLanguage();
    populateTargetLanguageCombo(targetLangCombo_, localization_, targetLanguage_);
    if (translationStatusKind_ == TranslationStatusKind::Error &&
        lastTranslationError_.errorKind == platform::TranslationErrorKind::NotConfigured) {
        translationStatusKind_ = TranslationStatusKind::Idle;
        lastTranslationError_ = {};
        updateTranslationLabels();
    }
}

void OcrResultDialog::closeEvent(QCloseEvent* event) {
    releaseResources();
    QDialog::closeEvent(event);
}

void OcrResultDialog::hideEvent(QHideEvent* event) {
    if (event != nullptr && !event->spontaneous()) {
        releaseResources();
    }
    QDialog::hideEvent(event);
}

void OcrResultDialog::releaseResources() {
    cancelTranslation();
    clearTranslation(true);

    requestGeneration_ = ocrService_.nextRequestGeneration();
    if (ocrInFlight_) {
        ocrInFlight_ = false;
        ocrService_.cancelPending(requestGeneration_);
    }
    isRecognizing_ = false;
    if (statusKind_ == StatusKind::Recognizing) {
        statusKind_ = StatusKind::Idle;
    }
    if (textEdit_ != nullptr) {
        textEdit_->clear();
    }
    sourceImage_ = QImage();
    ocrService_.releaseIdleResources();
    updateStatusLabel();
    updateActionButtons();
}

void OcrResultDialog::positionForAnchorOrScreen(const QRect& anchorLogicalRect,
                                                QScreen* targetScreen) {
    QScreen* screen = targetScreen;
    if (screen == nullptr && !anchorLogicalRect.isEmpty()) {
        screen = QGuiApplication::screenAt(anchorLogicalRect.center());
    }
    if (screen == nullptr) {
        screen = QGuiApplication::screenAt(QCursor::pos());
    }
    if (screen == nullptr) {
        screen = QGuiApplication::primaryScreen();
    }
    if (screen == nullptr) {
        return;
    }

    const QRect avail = screen->availableGeometry();
    const QSize sz = size();

    if (!anchorLogicalRect.isEmpty()) {
        const core::LogicalRect anchor{
            anchorLogicalRect.x(),
            anchorLogicalRect.y(),
            anchorLogicalRect.width(),
            anchorLogicalRect.height(),
        };
        const core::LogicalRect mon{avail.x(), avail.y(), avail.width(), avail.height()};
        const core::LogicalRect placed = core::computeOcrSidePanelRect(
            anchor, core::LogicalRect{}, sz.width(), sz.height(), mon, 10, 8);
        if (windowHandle() == nullptr) {
            createWinId();
        }
        if (windowHandle() != nullptr && windowHandle()->screen() != screen) {
            windowHandle()->setScreen(screen);
        }
        move(placed.x, placed.y);
        hasBeenPositioned_ = true;
        return;
    }

    if (hasBeenPositioned_) {
        return;
    }
    hasBeenPositioned_ = true;

    const int x = avail.x() + std::max(0, (avail.width() - sz.width()) / 2);
    const int y = avail.y() + std::max(0, (avail.height() - sz.height()) / 2);
    move(x, y);
}

void OcrResultDialog::runOcrForCurrentImage() {
    cancelTranslation();
    clearTranslation(true);

    const std::uint64_t gen = ocrService_.nextRequestGeneration();
    requestGeneration_ = gen;
    ocrInFlight_ = true;

    isRecognizing_ = true;
    textEdit_->clear();
    statusKind_ = StatusKind::Recognizing;
    recognizedCharCount_ = 0;
    lastErrorKind_ = platform::OcrErrorKind::None;
    lastErrorTag_.clear();
    updateStatusLabel();
    updateActionButtons();

    platform::OcrRequest req;
    req.requestGeneration = gen;
    req.image = sourceImage_;
    req.languageTag = selectedLanguageTag_;

    QPointer<OcrResultDialog> self(this);
    ocrService_.recognizeAsync(
        std::move(req),
        [self](std::uint64_t finishedGen, platform::OcrResultData result) {
            if (QCoreApplication::instance() == nullptr) {
                return;
            }
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self, finishedGen, res = std::move(result)]() mutable {
                    if (self) {
                        self->handleRecognitionFinished(finishedGen, std::move(res));
                    }
                },
                Qt::QueuedConnection);
        });
}

void OcrResultDialog::handleRecognitionFinished(std::uint64_t generation,
                                                platform::OcrResultData result) {
    if (generation == requestGeneration_) {
        ocrInFlight_ = false;
    }
    if (generation != requestGeneration_ || !isVisible()) {
        return;
    }

    isRecognizing_ = false;

    if (result.engineKind != platform::OcrEngineKind::None) {
        activeEngine_ = result.engineKind;
    }

    if (!result.availableLanguages.empty() ||
        result.errorKind == platform::OcrErrorKind::NoLanguagePackInstalled) {
        availableLanguages_ = std::move(result.availableLanguages);
        languagesLoaded_ = true;
        populateLanguageCombo();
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
            textEdit_->setFocus(Qt::OtherFocusReason);
        }
    } else if (result.errorKind == platform::OcrErrorKind::Cancelled) {
        statusKind_ = StatusKind::Idle;
    } else {
        statusKind_ = StatusKind::Error;
        lastErrorKind_ = result.errorKind;
        lastErrorTag_ =
            !result.usedLanguageTag.empty() ? result.usedLanguageTag : selectedLanguageTag_;
        if (!result.detail.empty()) {
            qWarning().noquote() << "[OCR] kind=" << static_cast<int>(result.errorKind)
                                 << "detail="
                                 << QString::fromUtf8(result.detail.data(),
                                                      static_cast<qsizetype>(result.detail.size()));
        }
    }

    updateEngineTag();
    updateStatusLabel();
    updateActionButtons();
}

void OcrResultDialog::onLanguageActivated(int index) {
    if (index < 0 || index >= languageCombo_->count()) {
        return;
    }
    const std::string chosenTag = languageCombo_->itemData(index).toString().toStdString();
    const bool sameSelection = (isAutoTag(chosenTag) && isAutoTag(selectedLanguageTag_)) ||
                               equalsIgnoreCaseAscii(chosenTag, selectedLanguageTag_);
    if (sameSelection) {
        return;
    }

    selectedLanguageTag_ =
        isAutoTag(chosenTag) ? std::string(core::AppSettings::kDefaultOcrLanguageTag) : chosenTag;
    settings_.setOcrLanguageTag(selectedLanguageTag_);

    populateLanguageCombo();

    if (!sourceImage_.isNull()) {
        runOcrForCurrentImage();
    }
}

void OcrResultDialog::populateLanguageCombo() {
    const QSignalBlocker blocker(languageCombo_);
    languageCombo_->clear();

    languageCombo_->addItem(localization_.tr(core::TextKey::OcrLanguageAuto),
                            QString::fromLatin1(core::AppSettings::kDefaultOcrLanguageTag));

    int selectedIndex = 0;
    const bool wantAuto = isAutoTag(selectedLanguageTag_);

    for (const auto& lang : availableLanguages_) {
        const QString tagQ =
            QString::fromUtf8(lang.tag.data(), static_cast<qsizetype>(lang.tag.size()));
        const QString displayQ = QString::fromUtf8(
            lang.displayName.data(), static_cast<qsizetype>(lang.displayName.size()));
        const QString label = (!displayQ.isEmpty() && !equalsIgnoreCaseAscii(lang.displayName, lang.tag))
                                  ? QStringLiteral("%1 (%2)").arg(displayQ, tagQ)
                                  : tagQ;
        const int idx = languageCombo_->count();
        languageCombo_->addItem(label, tagQ);

        if (!wantAuto && equalsIgnoreCaseAscii(lang.tag, selectedLanguageTag_)) {
            selectedIndex = idx;
        }
    }

    if (!wantAuto && selectedIndex == 0) {
        const QString tagQ = QString::fromUtf8(
            selectedLanguageTag_.data(), static_cast<qsizetype>(selectedLanguageTag_.size()));
        const QString label =
            languagesLoaded_
                ? localization_.tr(core::TextKey::OcrLanguageUnavailableItem).arg(tagQ)
                : tagQ;
        selectedIndex = languageCombo_->count();
        languageCombo_->addItem(label, tagQ);
    }

    languageCombo_->setCurrentIndex(selectedIndex);
}

void OcrResultDialog::copyAllText() {
    const QString text = textEdit_->toPlainText();
    if (text.isEmpty()) {
        return;
    }

    (void)ClipboardFileHelper::advanceClipboardGeneration();
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }

    statusKind_ = StatusKind::Copied;
    updateStatusLabel();
}

void OcrResultDialog::copyAllAndClose() {
    copyAllText();
    close();
}

void OcrResultDialog::onTargetLanguageActivated(int index) {
    if (index < 0 || index >= targetLangCombo_->count()) {
        return;
    }
    const auto chosen =
        static_cast<core::TranslationTargetLanguage>(targetLangCombo_->itemData(index).toInt());
    if (chosen == targetLanguage_) {
        return;
    }
    targetLanguage_ = chosen;
    settings_.setTranslationTargetLanguage(targetLanguage_);
}

void OcrResultDialog::startTranslation() {
    const std::string sourceUtf8 = textEdit_->toPlainText().trimmed().toStdString();
    if (sourceUtf8.empty()) {
        return;
    }

    cancelTranslation();

    const std::uint64_t gen = translationService_.nextRequestGeneration();
    bool configured = false;
    platform::TranslationRequest req = buildTranslationRequestFromSettings(
        settings_.translationSettings(),
        secretProtector_,
        sourceUtf8,
        targetLanguage_,
        gen,
        configured);

    translationSection_->setVisible(true);
    ensureExpandedHeight();
    translationEdit_->clear();
    hasResolvedTarget_ = false;
    lastTranslationError_ = {};

    if (!configured) {
        isTranslating_ = false;
        translationStatusKind_ = TranslationStatusKind::Error;
        lastTranslationError_.errorKind = platform::TranslationErrorKind::NotConfigured;
        updateTranslationLabels();
        updateActionButtons();
        return;
    }

    translationRequestGeneration_ = gen;
    translationInFlight_ = true;
    isTranslating_ = true;
    translationStatusKind_ = TranslationStatusKind::Translating;
    updateTranslationLabels();
    updateActionButtons();

    QPointer<OcrResultDialog> self(this);
    translationService_.translateAsync(
        std::move(req),
        [self](std::uint64_t finishedGen, platform::TranslationResult result) {
            if (QCoreApplication::instance() == nullptr) {
                return;
            }
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self, finishedGen, res = std::move(result)]() mutable {
                    if (self) {
                        self->handleTranslationFinished(finishedGen, std::move(res));
                    }
                },
                Qt::QueuedConnection);
        });
}

void OcrResultDialog::handleTranslationFinished(std::uint64_t generation,
                                                platform::TranslationResult result) {
    if (generation == translationRequestGeneration_) {
        translationInFlight_ = false;
    }
    if (generation != translationRequestGeneration_ || !isVisible()) {
        return;
    }

    isTranslating_ = false;
    if (result.ok) {
        hasResolvedTarget_ = true;
        resolvedTargetLanguage_ = result.resolvedTargetLanguage;
        translationEdit_->setPlainText(QString::fromUtf8(
            result.translatedText.data(),
            static_cast<qsizetype>(result.translatedText.size())));
        translationStatusKind_ = TranslationStatusKind::Done;
        lastTranslationError_ = {};
    } else if (result.errorKind == platform::TranslationErrorKind::Cancelled) {
        translationStatusKind_ = TranslationStatusKind::Idle;
    } else {
        hasResolvedTarget_ = false;
        translationEdit_->clear();
        translationStatusKind_ = TranslationStatusKind::Error;
        lastTranslationError_ = result;
    }

    updateTranslationLabels();
    updateActionButtons();
}

void OcrResultDialog::cancelTranslation() {
    if (translationInFlight_ && translationRequestGeneration_ != 0) {
        translationService_.cancelPending(translationRequestGeneration_);
    }
    translationInFlight_ = false;
    isTranslating_ = false;
    translationRequestGeneration_ = 0;
}

void OcrResultDialog::clearTranslation(bool collapseSection) {
    isTranslating_ = false;
    hasResolvedTarget_ = false;
    translationStatusKind_ = TranslationStatusKind::Idle;
    lastTranslationError_ = {};
    if (translationEdit_ != nullptr) {
        translationEdit_->clear();
    }
    if (collapseSection && translationSection_ != nullptr) {
        translationSection_->setVisible(false);
    }
    updateTranslationLabels();
}

void OcrResultDialog::copyTranslatedText() {
    const QString text = translationEdit_->toPlainText();
    if (text.isEmpty()) {
        return;
    }

    (void)ClipboardFileHelper::advanceClipboardGeneration();
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }

    translationStatusKind_ = TranslationStatusKind::Copied;
    updateTranslationLabels();
}

void OcrResultDialog::ensureExpandedHeight() {
    constexpr int kMinExpandedHeight = 560;
    if (height() >= kMinExpandedHeight) {
        return;
    }
    QScreen* screen = windowHandle() != nullptr && windowHandle()->screen() != nullptr
                          ? windowHandle()->screen()
                          : QGuiApplication::primaryScreen();
    int targetH = kMinExpandedHeight;
    if (screen != nullptr) {
        const QRect avail = screen->availableGeometry();
        targetH = std::min(targetH, std::max(360, avail.height() - 48));
        resize(width(), targetH);
        if (y() + targetH > avail.bottom() - 8) {
            move(x(), std::max(avail.top() + 8, avail.bottom() - targetH - 8));
        }
    } else {
        resize(width(), targetH);
    }
}

void OcrResultDialog::updateActionButtons() {
    const bool hasSource = !textEdit_->toPlainText().trimmed().isEmpty();
    const bool canCopy = !isRecognizing_ && hasSource;
    copyAllButton_->setEnabled(canCopy);
    copyAndCloseButton_->setEnabled(canCopy);

    if (translateButton_ != nullptr) {
        translateButton_->setEnabled(!isRecognizing_ && !isTranslating_ && hasSource);
        translateButton_->setText(localization_.tr(
            isTranslating_ ? core::TextKey::TranslationButtonTranslating
                           : core::TextKey::TranslationButtonTranslate));
    }
    if (copyTranslationButton_ != nullptr) {
        const bool hasTranslated =
            !isTranslating_ && translationEdit_ != nullptr &&
            !translationEdit_->toPlainText().trimmed().isEmpty();
        copyTranslationButton_->setEnabled(hasTranslated);
    }
}

void OcrResultDialog::updateEngineTag() {
    if (engineBadge_ == nullptr) {
        return;
    }
    const bool darkBg = palette().color(QPalette::Window).lightness() < 128;
    if (activeEngine_ == platform::OcrEngineKind::RapidOcr) {
        engineBadge_->setText(localization_.tr(core::TextKey::OcrEngineTagRapid));
        engineBadge_->setStyleSheet(
            darkBg
                ? QStringLiteral(
                      "QLabel { background-color: #1E3A8A; color: #DBEAFE; border: 1px solid #3B82F6; "
                      "border-radius: 4px; padding: 2px 6px; font-size: 11px; font-weight: 500; }")
                : QStringLiteral(
                      "QLabel { background-color: #EFF6FF; color: #1D4ED8; border: 1px solid #BFDBFE; "
                      "border-radius: 4px; padding: 2px 6px; font-size: 11px; font-weight: 500; }"));
        engineBadge_->setVisible(true);
    } else if (activeEngine_ == platform::OcrEngineKind::WindowsOcr) {
        engineBadge_->setText(localization_.tr(core::TextKey::OcrEngineTagWindows));
        engineBadge_->setStyleSheet(
            darkBg
                ? QStringLiteral(
                      "QLabel { background-color: #334155; color: #E2E8F0; border: 1px solid #475569; "
                      "border-radius: 4px; padding: 2px 6px; font-size: 11px; font-weight: 500; }")
                : QStringLiteral(
                      "QLabel { background-color: #F1F5F9; color: #475569; border: 1px solid #CBD5E1; "
                      "border-radius: 4px; padding: 2px 6px; font-size: 11px; font-weight: 500; }"));
        engineBadge_->setVisible(true);
    } else {
        engineBadge_->setVisible(false);
    }
}

void OcrResultDialog::updateStatusLabel() {
    switch (statusKind_) {
    case StatusKind::Idle:
        statusLabel_->clear();
        statusLabel_->setStyleSheet(QString());
        return;

    case StatusKind::Recognizing:
        statusLabel_->setText(localization_.tr(core::TextKey::OcrStatusRecognizing));
        statusLabel_->setStyleSheet(QString());
        return;

    case StatusKind::RecognizedCount:
        statusLabel_->setText(
            localization_.tr(core::TextKey::OcrStatusRecognizedCount).arg(recognizedCharCount_));
        statusLabel_->setStyleSheet(QString());
        return;

    case StatusKind::NoText:
        statusLabel_->setText(localization_.tr(core::TextKey::OcrStatusNoText));
        statusLabel_->setStyleSheet(QString());
        return;

    case StatusKind::Copied:
        statusLabel_->setText(localization_.tr(core::TextKey::OcrStatusCopied));
        statusLabel_->setStyleSheet(QStringLiteral("color: #16A34A; font-weight: 500;"));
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
        statusLabel_->setStyleSheet(QStringLiteral("color: #DC2626; font-weight: 500;"));
        return;
    }
    }
}

void OcrResultDialog::updateTranslationLabels() {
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
        translationStatusLabel_->setStyleSheet(QString());
        translationStatusLabel_->setVisible(true);
        return;
    case TranslationStatusKind::Done:
        translationStatusLabel_->setText(
            localization_.tr(core::TextKey::TranslationStatusDone)
                .arg(targetLanguageDisplayName(localization_, resolvedTargetLanguage_)));
        translationStatusLabel_->setStyleSheet(QString());
        translationStatusLabel_->setVisible(true);
        return;
    case TranslationStatusKind::Copied:
        translationStatusLabel_->setText(
            localization_.tr(core::TextKey::TranslationStatusCopied));
        translationStatusLabel_->setStyleSheet(QStringLiteral("color: #16A34A; font-weight: 500;"));
        translationStatusLabel_->setVisible(true);
        return;
    case TranslationStatusKind::Error:
        translationStatusLabel_->setText(
            formatTranslationError(localization_, lastTranslationError_, false));
        translationStatusLabel_->setStyleSheet(QStringLiteral("color: #DC2626; font-weight: 500;"));
        translationStatusLabel_->setVisible(true);
        return;
    }
}

void OcrResultDialog::retranslateUi() {
    setWindowTitle(localization_.tr(core::TextKey::OcrWindowTitle));
    languageLabel_->setText(localization_.tr(core::TextKey::OcrLanguageLabel));
    populateLanguageCombo();
    textEdit_->setPlaceholderText(localization_.tr(core::TextKey::OcrTextPlaceholder));

    targetLangLabel_->setText(localization_.tr(core::TextKey::TranslationTargetLabel));
    populateTargetLanguageCombo(targetLangCombo_, localization_, targetLanguage_);
    translationSettingsButton_->setText(
        localization_.tr(core::TextKey::TranslationButtonSettings));
    copyTranslationButton_->setText(localization_.tr(core::TextKey::TranslationButtonCopy));
    translationEdit_->setPlaceholderText(localization_.tr(core::TextKey::TranslationPlaceholder));

    copyAllButton_->setText(localization_.tr(core::TextKey::OcrButtonCopyAll));
    copyAndCloseButton_->setText(localization_.tr(core::TextKey::OcrButtonCopyAndClose));
    closeButton_->setText(localization_.tr(core::TextKey::QtButtonClose));
    updateEngineTag();
    updateStatusLabel();
    updateTranslationLabels();
    updateActionButtons();
}

} // namespace aidiediepaste::ui
