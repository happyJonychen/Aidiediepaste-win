#pragma once

#include "core/pin/PinTransform.h"

#include <QImage>
#include <QPixmap>
#include <QPoint>
#include <QTimer>
#include <QWidget>

class QScreen;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::platform {
class IClipboardService;
class IPinWindowHelper;
}

namespace aidiediepaste::ui {

class LocalizationManager;

// Frameless always-on-top floating window displaying a single cropped QImage.
// Never retains full-screen capture buffers; deletes itself cleanly on close.
class PinWindow final : public QWidget {
    Q_OBJECT

public:
    PinWindow(QImage image,
              double initialScale,
              const QPoint& initialTopLeftLogical,
              QScreen* targetScreen,
              core::AppSettings& settings,
              LocalizationManager& localization,
              platform::IClipboardService& clipboard,
              platform::IPinWindowHelper& pinHelper,
              QWidget* parent = nullptr);
    ~PinWindow() override = default;

    void ensureTopmostStyle();

signals:
    void statusNotification(const QString& title, const QString& message, bool isError);
    void ocrRequested(const QImage& image);

protected:
    void showEvent(QShowEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    enum class HudKind {
        None,
        Zoom,
        Opacity,
        Copied,
        CopiedAsFile,
    };

    [[nodiscard]] double currentScreenDpr() const noexcept;
    [[nodiscard]] QSize computeWindowLogicalSize(double scale, double dpr) const noexcept;
    void applyScale(double newScale, std::optional<QPointF> anchorLocalPos = std::nullopt);
    void applyOpacity(double newOpacity);
    void showHudMessage(HudKind kind, const QString& text);
    void retranslateActiveHud();
    void onScreenChanged(QScreen* newScreen);

    void copyToClipboard();
    void copyAsFile();
    void saveToFile();

    QImage image_;
    QPixmap pixmap_;
    bool translucent_ = false;

    core::AppSettings& settings_;
    LocalizationManager& localization_;
    platform::IClipboardService& clipboard_;
    platform::IPinWindowHelper& pinHelper_;

    double scale_ = 1.0;
    double opacity_ = 1.0;
    bool hovered_ = false;

    bool dragging_ = false;
    double dragRatioX_ = 0.5;
    double dragRatioY_ = 0.5;
    bool adjustingForDpr_ = false;
    bool screenSignalConnected_ = false;

    HudKind activeHudKind_ = HudKind::None;
    QString hudText_;
    QTimer hudTimer_;
};

} // namespace aidiediepaste::ui
