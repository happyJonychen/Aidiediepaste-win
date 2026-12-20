#include "ui/ScrollPreviewDialog.h"

#include "core/config/AppSettings.h"
#include "core/i18n/TranslationCatalog.h"
#include "platform/IClipboardService.h"
#include "ui/ClipboardFileHelper.h"
#include "ui/ImageSaveHelper.h"
#include "ui/LocalizationManager.h"

#include <QCloseEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <cmath>

namespace aidiediepaste::ui {
namespace {

// Viewport-sliced canvas drawing ONLY event->rect() directly from `QImage` (zero duplicate QPixmap).
class ScrollPreviewCanvas final : public QWidget {
public:
    explicit ScrollPreviewCanvas(const QImage* imageRef, QWidget* parent = nullptr)
        : QWidget(parent), imageRef_(imageRef) {
        setAutoFillBackground(false);
    }

    void updateDisplaySize(int maxViewportWidth) {
        if (imageRef_ == nullptr || imageRef_->isNull() || maxViewportWidth <= 0) {
            setFixedSize(1, 1);
            update();
            return;
        }
        const int imgW = imageRef_->width();
        const int imgH = imageRef_->height();
        const int targetW = std::min(imgW, std::max(1, maxViewportWidth));
        const double scale = static_cast<double>(targetW) / static_cast<double>(imgW);
        const int targetH = std::max(1, static_cast<int>(std::lround(imgH * scale)));
        setFixedSize(targetW, targetH);
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        if (imageRef_ == nullptr || imageRef_->isNull() || event == nullptr) {
            return;
        }

        const QRect dirty = event->rect().intersected(rect());
        if (dirty.isEmpty() || width() <= 0 || height() <= 0) {
            return;
        }

        const double scaleX = static_cast<double>(imageRef_->width()) / static_cast<double>(width());
        const double scaleY =
            static_cast<double>(imageRef_->height()) / static_cast<double>(height());

        const QRectF srcRect(dirty.x() * scaleX,
                             dirty.y() * scaleY,
                             dirty.width() * scaleX,
                             dirty.height() * scaleY);

        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(QRectF(dirty), *imageRef_, srcRect);
    }

private:
    const QImage* imageRef_ = nullptr;
};

} // namespace

ScrollPreviewDialog::ScrollPreviewDialog(core::AppSettings& settings,
                                         LocalizationManager& localization,
                                         platform::IClipboardService& clipboard,
                                         QWidget* parent)
    : QDialog(parent),
      settings_(settings),
      localization_(localization),
      clipboard_(clipboard) {
    setWindowFlags((windowFlags() & ~Qt::WindowContextHelpButtonHint) | Qt::Window);
    setModal(false);
    setMinimumSize(580, 440);
    resize(780, 680);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    // Header row: dimensions + brief green copy feedback
    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(12);

    dimensionsLabel_ = new QLabel(this);
    topRow->addWidget(dimensionsLabel_);

    topRow->addStretch(1);

    feedbackLabel_ = new QLabel(this);
    feedbackLabel_->setStyleSheet(QStringLiteral("color: #16A34A; font-weight: 500;"));
    topRow->addWidget(feedbackLabel_);

    root->addLayout(topRow);

    // Center: smooth vertical QScrollArea with slice-painted canvas
    scrollArea_ = new QScrollArea(this);
    scrollArea_->setWidgetResizable(false);
    scrollArea_->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    previewCanvas_ = new ScrollPreviewCanvas(&stitchedImage_, scrollArea_);
    scrollArea_->setWidget(previewCanvas_);
    root->addWidget(scrollArea_, 1);

    // Bottom action bar: [Copy] [Copy as File] [Save As...] [Pin] [OCR] [stretch] [Close]
    auto* buttonRow = new QHBoxLayout();
    buttonRow->setSpacing(8);

    copyButton_ = new QPushButton(this);
    copyButton_->setAutoDefault(false);
    connect(copyButton_, &QPushButton::clicked, this, &ScrollPreviewDialog::copyToClipboard);
    buttonRow->addWidget(copyButton_);

    copyAsFileButton_ = new QPushButton(this);
    copyAsFileButton_->setAutoDefault(false);
    connect(copyAsFileButton_, &QPushButton::clicked, this, &ScrollPreviewDialog::copyAsFile);
    buttonRow->addWidget(copyAsFileButton_);

    saveButton_ = new QPushButton(this);
    saveButton_->setAutoDefault(false);
    connect(saveButton_, &QPushButton::clicked, this, &ScrollPreviewDialog::saveToFile);
    buttonRow->addWidget(saveButton_);

    pinButton_ = new QPushButton(this);
    pinButton_->setAutoDefault(false);
    connect(pinButton_, &QPushButton::clicked, this, &ScrollPreviewDialog::pinToScreen);
    buttonRow->addWidget(pinButton_);

    ocrButton_ = new QPushButton(this);
    ocrButton_->setAutoDefault(false);
    connect(ocrButton_, &QPushButton::clicked, this, &ScrollPreviewDialog::recognizeText);
    buttonRow->addWidget(ocrButton_);

    buttonRow->addStretch(1);

    closeButton_ = new QPushButton(this);
    closeButton_->setAutoDefault(false);
    connect(closeButton_, &QPushButton::clicked, this, &QDialog::close);
    buttonRow->addWidget(closeButton_);

    root->addLayout(buttonRow);

    connect(&localization_,
            &LocalizationManager::languageChanged,
            this,
            &ScrollPreviewDialog::retranslateUi);

    retranslateUi();
}

ScrollPreviewDialog::~ScrollPreviewDialog() {
    releaseImageBuffer();
}

void ScrollPreviewDialog::showPreview(QImage stitchedImage, QScreen* targetScreen) {
    if (stitchedImage.isNull()) {
        return;
    }

    stitchedImage_ = std::move(stitchedImage);
    preferredScreen_ = targetScreen != nullptr ? targetScreen : QGuiApplication::primaryScreen();
    feedbackKind_ = FeedbackKind::None;

    retranslateUi();
    if (scrollArea_ != nullptr && scrollArea_->verticalScrollBar() != nullptr) {
        scrollArea_->verticalScrollBar()->setValue(0);
    }

    if (preferredScreen_) {
        const QRect avail = preferredScreen_->availableGeometry();
        const int desiredW = std::clamp(std::min(stitchedImage_.width() + 80, avail.width() - 80),
                                        580,
                                        std::min(960, avail.width() - 40));
        const int desiredH = std::clamp(avail.height() - 100, 460, std::min(860, avail.height() - 40));
        if (windowHandle() == nullptr) {
            createWinId();
        }
        if (windowHandle() != nullptr && windowHandle()->screen() != preferredScreen_.data()) {
            windowHandle()->setScreen(preferredScreen_.data());
        }
        resize(desiredW, desiredH);
        const int x = avail.x() + std::max(0, (avail.width() - desiredW) / 2);
        const int y = avail.y() + std::max(0, (avail.height() - desiredH) / 2);
        move(x, y);
    }

    if (isMinimized()) {
        showNormal();
    } else {
        show();
    }
    updateCanvasGeometry();
    raise();
    activateWindow();
}

void ScrollPreviewDialog::closeEvent(QCloseEvent* event) {
    releaseImageBuffer();
    QDialog::closeEvent(event);
}

void ScrollPreviewDialog::done(int result) {
    releaseImageBuffer();
    QDialog::done(result);
}

void ScrollPreviewDialog::resizeEvent(QResizeEvent* event) {
    QDialog::resizeEvent(event);
    updateCanvasGeometry();
}

void ScrollPreviewDialog::keyPressEvent(QKeyEvent* event) {
    if (event == nullptr) {
        return;
    }
    const Qt::KeyboardModifiers cleanMods = event->modifiers() & ~Qt::KeypadModifier;
    if (event->key() == Qt::Key_Escape) {
        close();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_C && cleanMods == (Qt::ControlModifier | Qt::ShiftModifier)) {
        copyAsFile();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_C && cleanMods == Qt::ControlModifier) {
        copyToClipboard();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_S && cleanMods == Qt::ControlModifier) {
        saveToFile();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_T && cleanMods == Qt::ControlModifier) {
        pinToScreen();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_O && cleanMods == Qt::ControlModifier) {
        recognizeText();
        event->accept();
        return;
    }
    QDialog::keyPressEvent(event);
}

void ScrollPreviewDialog::updateCanvasGeometry() {
    if (scrollArea_ == nullptr || previewCanvas_ == nullptr) {
        return;
    }
    const int availW = std::max(1, scrollArea_->viewport()->width() - 24);
    if (auto* canvas = dynamic_cast<ScrollPreviewCanvas*>(previewCanvas_)) {
        canvas->updateDisplaySize(availW);
    }
}

void ScrollPreviewDialog::copyToClipboard() {
    if (stitchedImage_.isNull()) {
        return;
    }
    (void)ClipboardFileHelper::advanceClipboardGeneration();
    const auto res = clipboard_.copyImage(stitchedImage_);
    if (res.ok) {
        feedbackKind_ = FeedbackKind::Copied;
        updateFeedbackLabel();
    } else {
        emit statusNotification(
            localization_.tr(core::TextKey::NotifyClipboardErrorTitle),
            localization_.formatClipboardError(res.errorKind, res.errorMessage),
            true);
    }
}

void ScrollPreviewDialog::copyAsFile() {
    if (stitchedImage_.isNull()) {
        return;
    }
    const std::uint64_t generation = ClipboardFileHelper::advanceClipboardGeneration();
    QPointer<ScrollPreviewDialog> self(this);
    ClipboardFileHelper::stagePngForClipboardAsync(
        stitchedImage_,
        localization_.resolvedLanguage(),
        this,
        [this, self, generation](bool ok, const QString& pathOrError) {
            if (!self || generation != ClipboardFileHelper::currentClipboardGeneration()) {
                return;
            }
            if (!ok) {
                emit self->statusNotification(
                    self->localization_.tr(core::TextKey::NotifyCopyAsFileFailedTitle),
                    pathOrError,
                    true);
                return;
            }
            const auto res = self->clipboard_.copyFilePath(pathOrError.toStdString());
            if (res.ok) {
                self->feedbackKind_ = FeedbackKind::CopiedAsFile;
                self->updateFeedbackLabel();
            } else {
                emit self->statusNotification(
                    self->localization_.tr(core::TextKey::NotifyClipboardErrorTitle),
                    self->localization_.formatClipboardError(res.errorKind, res.errorMessage),
                    true);
            }
        });
}

void ScrollPreviewDialog::saveToFile() {
    if (stitchedImage_.isNull()) {
        return;
    }
    QPointer<ScrollPreviewDialog> self(this);
    ImageSaveHelper::promptAndSaveAsync(
        stitchedImage_,
        settings_,
        localization_,
        this,
        [self](const QString& title, const QString& msg) {
            if (self) {
                emit self->statusNotification(title, msg, true);
            }
        });
}

void ScrollPreviewDialog::pinToScreen() {
    if (stitchedImage_.isNull()) {
        return;
    }
    QScreen* hostScreen = (windowHandle() != nullptr && windowHandle()->screen() != nullptr)
        ? windowHandle()->screen()
        : preferredScreen_.data();
    emit pinImageReady(stitchedImage_, QRect(), hostScreen);
}

void ScrollPreviewDialog::recognizeText() {
    if (stitchedImage_.isNull()) {
        return;
    }
    QScreen* hostScreen = (windowHandle() != nullptr && windowHandle()->screen() != nullptr)
        ? windowHandle()->screen()
        : preferredScreen_.data();
    emit ocrImageReady(stitchedImage_, geometry(), hostScreen);
}

void ScrollPreviewDialog::releaseImageBuffer() {
    stitchedImage_ = QImage();
    feedbackKind_ = FeedbackKind::None;
    updateCanvasGeometry();
    updateFeedbackLabel();
}

void ScrollPreviewDialog::updateFeedbackLabel() {
    if (feedbackLabel_ == nullptr) {
        return;
    }
    switch (feedbackKind_) {
    case FeedbackKind::None:
        feedbackLabel_->clear();
        break;
    case FeedbackKind::Copied:
        feedbackLabel_->setText(localization_.tr(core::TextKey::ScrollPreviewStatusCopied));
        break;
    case FeedbackKind::CopiedAsFile:
        feedbackLabel_->setText(localization_.tr(core::TextKey::ScrollPreviewStatusCopiedAsFile));
        break;
    }
}

void ScrollPreviewDialog::retranslateUi() {
    setWindowTitle(localization_.tr(core::TextKey::ScrollPreviewWindowTitle));
    if (dimensionsLabel_ != nullptr) {
        if (!stitchedImage_.isNull()) {
            dimensionsLabel_->setText(localization_.tr(core::TextKey::ScrollPreviewDimensions)
                                          .arg(stitchedImage_.width())
                                          .arg(stitchedImage_.height()));
        } else {
            dimensionsLabel_->clear();
        }
    }
    if (copyButton_ != nullptr) {
        copyButton_->setText(localization_.tr(core::TextKey::ScrollPreviewButtonCopy));
    }
    if (copyAsFileButton_ != nullptr) {
        copyAsFileButton_->setText(localization_.tr(core::TextKey::ScrollPreviewButtonCopyAsFile));
    }
    if (saveButton_ != nullptr) {
        saveButton_->setText(localization_.tr(core::TextKey::ScrollPreviewButtonSave));
    }
    if (pinButton_ != nullptr) {
        pinButton_->setText(localization_.tr(core::TextKey::ScrollPreviewButtonPin));
    }
    if (ocrButton_ != nullptr) {
        ocrButton_->setText(localization_.tr(core::TextKey::ScrollPreviewButtonOcr));
    }
    if (closeButton_ != nullptr) {
        closeButton_->setText(localization_.tr(core::TextKey::QtButtonClose));
    }
    updateFeedbackLabel();
}

} // namespace aidiediepaste::ui
