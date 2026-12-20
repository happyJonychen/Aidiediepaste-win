#pragma once

#include <QDialog>
#include <QImage>
#include <QPointer>
#include <QRect>

class QCloseEvent;
class QKeyEvent;
class QLabel;
class QPushButton;
class QResizeEvent;
class QScreen;
class QScrollArea;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::platform {
class IClipboardService;
}

namespace aidiediepaste::ui {

class LocalizationManager;

// Modeless native Qt Widgets preview dialog for completed scrolling captures.
// - Renders only the visible QScrollArea vertical slice directly from `stitchedImage_`
//   (zero duplicate full-height QPixmap copy).
// - Clears `stitchedImage_` strictly in closeEvent(), done(), and destructor (never in hideEvent,
//   so minimizing/restoring preserves the preview — Refinement 4).
class ScrollPreviewDialog final : public QDialog {
    Q_OBJECT

public:
    ScrollPreviewDialog(core::AppSettings& settings,
                        LocalizationManager& localization,
                        platform::IClipboardService& clipboard,
                        QWidget* parent = nullptr);
    ~ScrollPreviewDialog() override;

    void showPreview(QImage stitchedImage, QScreen* targetScreen = nullptr);

signals:
    void pinImageReady(const QImage& image,
                       const QRect& selectionLogicalDesktop,
                       QScreen* targetScreen);
    void ocrImageReady(const QImage& image,
                       const QRect& anchorLogicalRect,
                       QScreen* targetScreen);
    void statusNotification(const QString& title, const QString& message, bool isError);

protected:
    void closeEvent(QCloseEvent* event) override;
    void done(int result) override;
    void resizeEvent(QResizeEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    enum class FeedbackKind {
        None,
        Copied,
        CopiedAsFile,
    };

    void updateCanvasGeometry();
    void copyToClipboard();
    void copyAsFile();
    void saveToFile();
    void pinToScreen();
    void recognizeText();
    void releaseImageBuffer();
    void updateFeedbackLabel();
    void retranslateUi();

    core::AppSettings& settings_;
    LocalizationManager& localization_;
    platform::IClipboardService& clipboard_;

    QLabel* dimensionsLabel_ = nullptr;
    QLabel* feedbackLabel_ = nullptr;
    QScrollArea* scrollArea_ = nullptr;
    QWidget* previewCanvas_ = nullptr;
    QPushButton* copyButton_ = nullptr;
    QPushButton* copyAsFileButton_ = nullptr;
    QPushButton* saveButton_ = nullptr;
    QPushButton* pinButton_ = nullptr;
    QPushButton* ocrButton_ = nullptr;
    QPushButton* closeButton_ = nullptr;

    QImage stitchedImage_;
    QPointer<QScreen> preferredScreen_;
    FeedbackKind feedbackKind_ = FeedbackKind::None;
};

} // namespace aidiediepaste::ui
