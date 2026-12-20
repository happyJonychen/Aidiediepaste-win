#include "ui/PinManager.h"

#include "core/pin/PinTransform.h"
#include "platform/IClipboardService.h"
#include "platform/IPinWindowHelper.h"
#include "ui/LocalizationManager.h"
#include "ui/PinWindow.h"

#include <QCursor>
#include <QGuiApplication>
#include <QScreen>

#include <algorithm>

namespace aidiediepaste::ui {
namespace {
constexpr int kPinBorderPx = 1;
}

PinManager::PinManager(core::AppSettings& settings,
                       LocalizationManager& localization,
                       platform::IClipboardService& clipboard,
                       platform::IPinWindowHelper& pinHelper,
                       QObject* parent)
    : QObject(parent),
      settings_(settings),
      localization_(localization),
      clipboard_(clipboard),
      pinHelper_(pinHelper) {}

PinManager::~PinManager() {
    closeAllPins();
}

void PinManager::pinFromCapture(QImage image,
                                const QRect& selectionLogicalDesktop,
                                QScreen* targetScreen) {
    if (image.isNull()) {
        return;
    }

    QScreen* screen = targetScreen != nullptr ? targetScreen : QGuiApplication::primaryScreen();
    const double dpr =
        (screen != nullptr && screen->devicePixelRatio() > 0.1) ? screen->devicePixelRatio() : 1.0;

    core::LogicalRect avail{};
    if (screen != nullptr) {
        const QRect g =
            selectionLogicalDesktop.isEmpty() ? screen->availableGeometry() : screen->geometry();
        avail = {g.x(), g.y(), g.width(), g.height()};
    }

    std::optional<core::LogicalRect> preferred;
    if (!selectionLogicalDesktop.isEmpty()) {
        preferred = core::LogicalRect{selectionLogicalDesktop.x(),
                                      selectionLogicalDesktop.y(),
                                      selectionLogicalDesktop.width(),
                                      selectionLogicalDesktop.height()};
    }
    const auto placement = core::computeInitialPinPlacement(
        {image.width(), image.height()}, dpr, avail, preferred);

    // Offset by -1px so the pinned image content aligns pixel-for-pixel with the capture selection.
    const QPoint topLeft(placement.bounds.x - kPinBorderPx, placement.bounds.y - kPinBorderPx);

    auto* pin = new PinWindow(std::move(image),
                              placement.initialScale,
                              topLeft,
                              screen,
                              settings_,
                              localization_,
                              clipboard_,
                              pinHelper_);
    registerPinWindow(pin);
    pin->show();
    pin->raise();
    pin->ensureTopmostStyle();

    // Reset hidden flag so the next ToggleAllPins hotkey immediately hides visible pins.
    pinsHidden_ = false;
    notifyPinState();
}

void PinManager::pinFromClipboard() {
    auto read = clipboard_.readImage();
    if (!read.ok || read.image.isNull()) {
        emit statusNotification(
            localization_.tr(core::TextKey::PinClipboardTitle),
            localization_.tr(core::TextKey::ClipboardErrNoImage),
            false);
        return;
    }

    QScreen* screen = nullptr;
    if (const auto cursorPhys = pinHelper_.currentCursorPhysicalPos()) {
        const auto monitors = pinHelper_.enumerateMonitors();
        for (const auto& mon : monitors) {
            if (mon.physicalBounds.contains(*cursorPhys)) {
                const QString id = QString::fromStdString(mon.id);
                for (QScreen* candidate : QGuiApplication::screens()) {
                    if (candidate != nullptr &&
                        candidate->name().compare(id, Qt::CaseInsensitive) == 0) {
                        screen = candidate;
                        break;
                    }
                }
                break;
            }
        }
    }
    if (screen == nullptr) {
        const QPoint cursorPos = QCursor::pos();
        screen = QGuiApplication::screenAt(cursorPos);
    }
    if (screen == nullptr) {
        screen = QGuiApplication::primaryScreen();
    }
    const double dpr =
        (screen != nullptr && screen->devicePixelRatio() > 0.1) ? screen->devicePixelRatio() : 1.0;

    core::LogicalRect avail{};
    if (screen != nullptr) {
        const QRect g = screen->availableGeometry();
        avail = {g.x(), g.y(), g.width(), g.height()};
    }

    const auto placement = core::computeInitialPinPlacement(
        {read.image.width(), read.image.height()}, dpr, avail, std::nullopt);
    const QPoint topLeft(placement.bounds.x - kPinBorderPx, placement.bounds.y - kPinBorderPx);

    auto* pin = new PinWindow(std::move(read.image),
                              placement.initialScale,
                              topLeft,
                              screen,
                              settings_,
                              localization_,
                              clipboard_,
                              pinHelper_);
    registerPinWindow(pin);
    pin->show();
    pin->raise();
    pin->ensureTopmostStyle();

    pinsHidden_ = false;
    notifyPinState();
}

void PinManager::toggleAllPinsVisibility() {
    pruneClosedPins();
    if (pins_.empty()) {
        pinsHidden_ = false;
        notifyPinState();
        return;
    }

    bool anyVisible = false;
    for (const auto& pin : pins_) {
        if (pin && pin->isVisible()) {
            anyVisible = true;
            break;
        }
    }

    if (anyVisible) {
        for (const auto& pin : pins_) {
            if (pin) {
                pin->hide();
            }
        }
        pinsHidden_ = true;
    } else {
        for (const auto& pin : pins_) {
            if (pin) {
                pin->show();
                pin->raise();
                pin->ensureTopmostStyle();
            }
        }
        pinsHidden_ = false;
    }

    notifyPinState();
}

void PinManager::closeAllPins() {
    auto copy = std::move(pins_);
    pins_.clear();
    pins_.shrink_to_fit();
    pinsHidden_ = false;

    for (auto& pin : copy) {
        if (pin) {
            pin->disconnect(this);
            pin->close();
        }
    }

    notifyPinState();
}

int PinManager::livePinCount() const {
    int count = 0;
    for (const auto& pin : pins_) {
        if (pin) {
            ++count;
        }
    }
    return count;
}

void PinManager::registerPinWindow(PinWindow* pin) {
    pruneClosedPins();
    pins_.push_back(pin);

    connect(pin, &PinWindow::statusNotification, this, &PinManager::statusNotification);
    connect(pin, &PinWindow::ocrRequested, this, &PinManager::ocrImageReady);
    connect(pin, &QObject::destroyed, this, [this]() {
        pruneClosedPins();
        if (pins_.empty()) {
            pinsHidden_ = false;
        }
        notifyPinState();
    });
}

void PinManager::pruneClosedPins() {
    pins_.erase(std::remove_if(pins_.begin(),
                               pins_.end(),
                               [](const QPointer<PinWindow>& p) { return p.isNull(); }),
                pins_.end());
}

void PinManager::notifyPinState() {
    emit pinStateChanged(livePinCount(), pinsHidden_);
}

} // namespace aidiediepaste::ui
