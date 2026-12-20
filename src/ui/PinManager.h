#pragma once

#include <QImage>
#include <QObject>
#include <QPointer>
#include <QRect>

#include <vector>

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
class PinWindow;

// Tracks all live floating PinWindow instances, supporting Pin from Capture,
// Pin from Clipboard, Show/Hide All Pins, and Close All Pins.
class PinManager final : public QObject {
    Q_OBJECT

public:
    PinManager(core::AppSettings& settings,
               LocalizationManager& localization,
               platform::IClipboardService& clipboard,
               platform::IPinWindowHelper& pinHelper,
               QObject* parent = nullptr);
    ~PinManager() override;

    void pinFromCapture(QImage image,
                        const QRect& selectionLogicalDesktop,
                        QScreen* targetScreen);
    void pinFromClipboard();
    void toggleAllPinsVisibility();
    void closeAllPins();

    [[nodiscard]] int livePinCount() const;
    [[nodiscard]] bool arePinsHidden() const noexcept { return pinsHidden_; }

signals:
    void pinStateChanged(int liveCount, bool allHidden);
    void statusNotification(const QString& title, const QString& message, bool isError);
    void ocrImageReady(const QImage& image, const QRect& anchorLogicalRect, QScreen* targetScreen);

private:
    void pruneClosedPins();
    void notifyPinState();
    void registerPinWindow(PinWindow* pin);

    core::AppSettings& settings_;
    LocalizationManager& localization_;
    platform::IClipboardService& clipboard_;
    platform::IPinWindowHelper& pinHelper_;

    std::vector<QPointer<PinWindow>> pins_;
    bool pinsHidden_ = false;
};

} // namespace aidiediepaste::ui
