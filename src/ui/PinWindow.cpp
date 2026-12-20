#include "ui/PinWindow.h"

#include "core/config/AppSettings.h"
#include "platform/IClipboardService.h"
#include "platform/IPinWindowHelper.h"
#include "ui/ClipboardFileHelper.h"
#include "ui/ImageSaveHelper.h"
#include "ui/LocalizationManager.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHideEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QScreen>
#include <QShowEvent>
#include <QWheelEvent>
#include <QWindow>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace aidiediepaste::ui {
namespace {

constexpr int kBorderPx = core::kDefaultPinBorderLogicalPx;
constexpr int kHudDurationMs = 900;

struct ScopedBool {
    bool& flag;
    bool previous = false;

    explicit ScopedBool(bool& target) noexcept : flag(target), previous(target) {
        flag = true;
    }
    ~ScopedBool() { flag = previous; }
    ScopedBool(const ScopedBool&) = delete;
    ScopedBool& operator=(const ScopedBool&) = delete;
};

// Scans alpha channel only if format supports alpha; returns true on first non-opaque pixel.
bool hasTransparentPixels(const QImage& image) {
    if (!image.hasAlphaChannel()) {
        return false;
    }
    const QImage argb = (image.format() == QImage::Format_ARGB32 ||
                         image.format() == QImage::Format_ARGB32_Premultiplied)
                            ? image
                            : image.convertToFormat(QImage::Format_ARGB32);
    const int w = argb.width();
    const int h = argb.height();
    for (int y = 0; y < h; ++y) {
        const auto* row = reinterpret_cast<const std::uint32_t*>(argb.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if ((row[x] >> 24u) < 255u) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

PinWindow::PinWindow(QImage image,
                     double initialScale,
                     const QPoint& initialTopLeftLogical,
                     QScreen* targetScreen,
                     core::AppSettings& settings,
                     LocalizationManager& localization,
                     platform::IClipboardService& clipboard,
                     platform::IPinWindowHelper& pinHelper,
                     QWidget* parent)
    : QWidget(parent),
      image_(std::move(image)),
      settings_(settings),
      localization_(localization),
      clipboard_(clipboard),
      pinHelper_(pinHelper),
      scale_(core::clampPinScale(initialScale)) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_DeleteOnClose, true);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setCursor(Qt::SizeAllCursor);

    translucent_ = hasTransparentPixels(image_);
    if (translucent_) {
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAutoFillBackground(false);
    } else {
        setAttribute(Qt::WA_OpaquePaintEvent, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setAutoFillBackground(false);
    }

    pixmap_ = QPixmap::fromImage(image_);
    pixmap_.setDevicePixelRatio(1.0);

    hudTimer_.setSingleShot(true);
    connect(&hudTimer_, &QTimer::timeout, this, [this]() {
        activeHudKind_ = HudKind::None;
        hudText_.clear();
        update();
    });

    connect(&localization_,
            &LocalizationManager::languageChanged,
            this,
            &PinWindow::retranslateActiveHud);

    const double dpr = (targetScreen != nullptr && targetScreen->devicePixelRatio() > 0.1)
                           ? targetScreen->devicePixelRatio()
                           : currentScreenDpr();
    const QSize winSize = computeWindowLogicalSize(scale_, dpr);

    if (targetScreen != nullptr) {
        winId();
        if (QWindow* handle = windowHandle()) {
            handle->setScreen(targetScreen);
        }
    }

    {
        const ScopedBool guard(applyingGeometry_);
        setGeometry(QRect(initialTopLeftLogical, winSize));
    }
}

void PinWindow::ensureTopmostStyle() {
    pinHelper_.applyPinWindowStyles(static_cast<std::uintptr_t>(winId()));
}

double PinWindow::currentScreenDpr() const noexcept {
    if (const QWindow* handle = windowHandle()) {
        if (const QScreen* scr = handle->screen()) {
            if (scr->devicePixelRatio() > 0.1) {
                return scr->devicePixelRatio();
            }
        }
    }
    const double dpr = devicePixelRatioF();
    return dpr > 0.1 ? dpr : 1.0;
}

QSize PinWindow::computeWindowLogicalSize(double scale, double dpr) const noexcept {
    const core::PinWindowLogicalSize sz =
        core::computePinWindowLogicalSize(imagePhysicalSize(), scale, dpr, kBorderPx);
    return {sz.width, sz.height};
}

void PinWindow::clearDragState() noexcept {
    dragging_ = false;
    dragMonitors_.clear();
    lastAppliedPhysicalRect_.reset();
}

void PinWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    ensureTopmostStyle();
    if (!screenSignalConnected_) {
        if (QWindow* handle = windowHandle()) {
            connect(handle, &QWindow::screenChanged, this, &PinWindow::onScreenChanged);
            screenSignalConnected_ = true;
        }
    }
}

void PinWindow::hideEvent(QHideEvent* event) {
    clearDragState();
    QWidget::hideEvent(event);
}

bool PinWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result) {
    if (eventType == "windows_generic_MSG" && message != nullptr) {
        platform::DpiChangedEvent dpiEvent{};
        if (pinHelper_.tryParseDpiChangedMessage(message, dpiEvent)) {
            if (result != nullptr) {
                *result = 0;
            }
            // During drag or programmatic physical placement, discard Windows's suggestedRect
            // so WM_DPICHANGED can never compound scaling across mixed-DPI monitor seams;
            // the accompanying WM_WINDOWPOSCHANGED syncs Qt's screen & backing store cleanly.
            if (applyingGeometry_ || dragging_) {
                return true;
            }

            // Stationary pin (e.g., OS display scaling change or Win+Shift+Arrow):
            // recompute exact physical dimensions from immutable (imagePhysSize, scale_, newDpr).
            const std::uintptr_t nativeId = static_cast<std::uintptr_t>(winId());
            const auto currentPhys = pinHelper_.windowPhysicalRect(nativeId);
            const core::PhysicalRect targetRect = core::computePinDpiChangeRect(
                imagePhysicalSize(),
                scale_,
                dpiEvent.newDpr,
                currentPhys.value_or(core::PhysicalRect{}),
                dpiEvent.suggestedPhysicalRect,
                kBorderPx);
            if (!targetRect.isEmpty()) {
                {
                    const ScopedBool guard(applyingGeometry_);
                    pinHelper_.setWindowPhysicalRect(nativeId, targetRect, false);
                }
                update();
            }
            return true;
        }
    }
    return QWidget::nativeEvent(eventType, message, result);
}

void PinWindow::onScreenChanged(QScreen* newScreen) {
    if (applyingGeometry_ || dragging_ || newScreen == nullptr) {
        return;
    }

    const double dpr =
        newScreen->devicePixelRatio() > 0.1 ? newScreen->devicePixelRatio() : 1.0;
    const std::uintptr_t nativeId = static_cast<std::uintptr_t>(winId());
    if (const auto currentPhys = pinHelper_.windowPhysicalRect(nativeId)) {
        const core::PhysicalSize targetSize =
            core::computePinWindowPhysicalSize(imagePhysicalSize(), scale_, dpr, kBorderPx);
        if (currentPhys->width != targetSize.width || currentPhys->height != targetSize.height) {
            const core::PhysicalRect targetRect = core::computePinDpiChangeRect(
                imagePhysicalSize(), scale_, dpr, *currentPhys, {}, kBorderPx);
            if (!targetRect.isEmpty()) {
                {
                    const ScopedBool guard(applyingGeometry_);
                    pinHelper_.setWindowPhysicalRect(nativeId, targetRect, false);
                }
                update();
            }
        }
        return;
    }

    const QSize desiredSize = computeWindowLogicalSize(scale_, dpr);
    if (size() != desiredSize) {
        const ScopedBool guard(applyingGeometry_);
        resize(desiredSize);
    }
}

void PinWindow::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);

    if (translucent_) {
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(rect(), Qt::transparent);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    }

    const QRect contentRect = rect().adjusted(kBorderPx, kBorderPx, -kBorderPx, -kBorderPx);
    if (!pixmap_.isNull() && !contentRect.isEmpty()) {
        const auto filter = core::selectPinScaleFilter(scale_);
        painter.setRenderHint(QPainter::SmoothPixmapTransform,
                              filter == core::PinScaleFilter::SmoothDownscale);
        painter.drawPixmap(contentRect, pixmap_, pixmap_.rect());
    }

    // Subtle crisp 1px outer border so light screenshots remain distinct on white backgrounds.
    painter.setRenderHint(QPainter::Antialiasing, false);
    const QColor borderColor = hovered_ ? QColor(0x38, 0xBD, 0xF8) : QColor(0x64, 0x74, 0x8B);
    QPen borderPen(borderColor, 1.0);
    borderPen.setCosmetic(true);
    painter.setPen(borderPen);
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(QRectF(0.5, 0.5, width() - 1.0, height() - 1.0));

    // Brief auto-hiding HUD pill showing zoom % or opacity %.
    if (!hudText_.isEmpty()) {
        QFont hudFont = font();
        hudFont.setPointSize(9);
        hudFont.setBold(true);
        const QFontMetrics fm(hudFont);
        const int pillW = fm.horizontalAdvance(hudText_) + 18;
        const int pillH = fm.height() + 10;
        const QRect pillRect((width() - pillW) / 2,
                             std::max(8, std::min(16, (height() - pillH) / 2)),
                             pillW,
                             pillH);

        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(15, 23, 42, 215));
        painter.drawRoundedRect(pillRect, 5.0, 5.0);

        painter.setFont(hudFont);
        painter.setPen(Qt::white);
        painter.drawText(pillRect, Qt::AlignCenter, hudText_);
    }
}

void PinWindow::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        dragging_ = true;
        dragMonitors_ = pinHelper_.enumerateMonitors();
        lastAppliedPhysicalRect_.reset();

        const auto cursorPhys = pinHelper_.currentCursorPhysicalPos();
        const auto winPhys = pinHelper_.windowPhysicalRect(static_cast<std::uintptr_t>(winId()));
        if (cursorPhys.has_value() && winPhys.has_value() && !winPhys->isEmpty()) {
            dragRatioX_ = std::clamp(
                static_cast<double>(cursorPhys->x - winPhys->x) / static_cast<double>(winPhys->width),
                0.0,
                1.0);
            dragRatioY_ = std::clamp(
                static_cast<double>(cursorPhys->y - winPhys->y) / static_cast<double>(winPhys->height),
                0.0,
                1.0);
        } else {
            dragRatioX_ = width() > 0 ? std::clamp(event->position().x() / width(), 0.0, 1.0) : 0.5;
            dragRatioY_ =
                height() > 0 ? std::clamp(event->position().y() / height(), 0.0, 1.0) : 0.5;
        }

        raise();
        activateWindow();
        setFocus(Qt::MouseFocusReason);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void PinWindow::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_) {
        if ((event->buttons() & Qt::LeftButton) == 0) {
            clearDragState();
            QWidget::mouseMoveEvent(event);
            return;
        }

        if (const auto cursorPhys = pinHelper_.currentCursorPhysicalPos()) {
            const core::PinDragPlacement placement = core::computePinDragPlacement(
                imagePhysicalSize(),
                scale_,
                *cursorPhys,
                dragRatioX_,
                dragRatioY_,
                dragMonitors_,
                kBorderPx);
            if (!lastAppliedPhysicalRect_.has_value() ||
                *lastAppliedPhysicalRect_ != placement.physicalBounds) {
                bool applied = false;
                {
                    const ScopedBool guard(applyingGeometry_);
                    applied = pinHelper_.setWindowPhysicalRect(
                        static_cast<std::uintptr_t>(winId()), placement.physicalBounds, false);
                }
                if (applied) {
                    lastAppliedPhysicalRect_ = placement.physicalBounds;
                } else {
                    const ScopedBool guard(applyingGeometry_);
                    setGeometry(QRect(placement.logicalBounds.x,
                                      placement.logicalBounds.y,
                                      placement.logicalBounds.width,
                                      placement.logicalBounds.height));
                }
            }
            event->accept();
            return;
        }

        const QSize desired = computeWindowLogicalSize(scale_, currentScreenDpr());
        const QPoint globalPt = event->globalPosition().toPoint();
        const int newX = globalPt.x() - static_cast<int>(std::lround(dragRatioX_ * desired.width()));
        const int newY = globalPt.y() - static_cast<int>(std::lround(dragRatioY_ * desired.height()));
        {
            const ScopedBool guard(applyingGeometry_);
            setGeometry(QRect(QPoint(newX, newY), desired));
        }
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void PinWindow::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && dragging_) {
        clearDragState();

        const std::uintptr_t nativeId = static_cast<std::uintptr_t>(winId());
        const auto restingMon = pinHelper_.monitorForWindow(nativeId);
        const auto currentPhys = pinHelper_.windowPhysicalRect(nativeId);
        if (restingMon.has_value() && currentPhys.has_value()) {
            const core::PhysicalSize targetPhys = core::computePinWindowPhysicalSize(
                imagePhysicalSize(), scale_, restingMon->devicePixelRatio, kBorderPx);
            if (currentPhys->width != targetPhys.width ||
                currentPhys->height != targetPhys.height) {
                const ScopedBool guard(applyingGeometry_);
                pinHelper_.setWindowPhysicalRect(
                    nativeId,
                    {currentPhys->x, currentPhys->y, targetPhys.width, targetPhys.height},
                    false);
            }
        }
        ensureTopmostStyle();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void PinWindow::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        clearDragState();
        close();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void PinWindow::wheelEvent(QWheelEvent* event) {
    const int delta = event->angleDelta().y();
    if (delta == 0) {
        event->ignore();
        return;
    }

    const int steps = delta > 0 ? 1 : -1;
    if (event->modifiers() & Qt::ControlModifier) {
        applyOpacity(core::stepPinOpacity(opacity_, steps));
    } else {
        applyScale(core::stepPinScale(scale_, steps), event->position());
    }
    event->accept();
}

void PinWindow::keyPressEvent(QKeyEvent* event) {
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
    if (event->key() == Qt::Key_O && cleanMods == Qt::ControlModifier) {
        QScreen* hostScreen = (windowHandle() != nullptr && windowHandle()->screen() != nullptr)
            ? windowHandle()->screen()
            : screen();
        emit ocrRequested(image_, geometry(), hostScreen);
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void PinWindow::contextMenuEvent(QContextMenuEvent* event) {
    QMenu menu(this);

    auto* copyAct = menu.addAction(localization_.tr(core::TextKey::PinMenuCopy));
    connect(copyAct, &QAction::triggered, this, &PinWindow::copyToClipboard);

    auto* copyAsFileAct = menu.addAction(localization_.tr(core::TextKey::PinMenuCopyAsFile));
    connect(copyAsFileAct, &QAction::triggered, this, &PinWindow::copyAsFile);

    auto* ocrAct = menu.addAction(localization_.tr(core::TextKey::PinMenuOcr));
    connect(ocrAct, &QAction::triggered, this, [this]() {
        QScreen* hostScreen = (windowHandle() != nullptr && windowHandle()->screen() != nullptr)
            ? windowHandle()->screen()
            : screen();
        emit ocrRequested(image_, geometry(), hostScreen);
    });

    auto* saveAct = menu.addAction(localization_.tr(core::TextKey::PinMenuSaveAs));
    connect(saveAct, &QAction::triggered, this, &PinWindow::saveToFile);

    menu.addSeparator();

    auto* resetAct = menu.addAction(localization_.tr(core::TextKey::PinMenuResetSize));
    connect(resetAct, &QAction::triggered, this, [this]() { applyScale(1.0); });

    auto* opacityMenu = menu.addMenu(localization_.tr(core::TextKey::PinMenuOpacity));
    constexpr std::array<int, 5> kOpacities = {100, 85, 70, 50, 30};
    for (const int pct : kOpacities) {
        auto* opAct = opacityMenu->addAction(QStringLiteral("%1%").arg(pct));
        opAct->setCheckable(true);
        opAct->setChecked(std::abs(opacity_ * 100.0 - pct) < 3.0);
        connect(opAct, &QAction::triggered, this, [this, pct]() {
            applyOpacity(static_cast<double>(pct) / 100.0);
        });
    }

    menu.addSeparator();

    auto* closeAct = menu.addAction(localization_.tr(core::TextKey::PinMenuClose));
    connect(closeAct, &QAction::triggered, this, &QWidget::close);

    menu.exec(event->globalPos());
    event->accept();
}

void PinWindow::enterEvent(QEnterEvent* event) {
    hovered_ = true;
    update();
    QWidget::enterEvent(event);
}

void PinWindow::leaveEvent(QEvent* event) {
    hovered_ = false;
    update();
    QWidget::leaveEvent(event);
}

void PinWindow::applyScale(double newScale, std::optional<QPointF> anchorLocalPos) {
    const double clamped = core::clampPinScale(newScale);
    const QSize oldSize = size();
    scale_ = clamped;

    const std::uintptr_t nativeId = static_cast<std::uintptr_t>(winId());
    const auto windowMon = pinHelper_.monitorForWindow(nativeId);
    const double targetDpr =
        (windowMon.has_value() && windowMon->devicePixelRatio > 0.1)
            ? windowMon->devicePixelRatio
            : currentScreenDpr();

    bool appliedPhys = false;
    if (const auto currentPhys = pinHelper_.windowPhysicalRect(nativeId)) {
        std::optional<core::PhysicalPoint> anchorPhys;
        double rx = 0.5;
        double ry = 0.5;
        if (anchorLocalPos.has_value()) {
            if (const auto cursorPhys = pinHelper_.currentCursorPhysicalPos()) {
                anchorPhys = *cursorPhys;
                rx = std::clamp(
                    static_cast<double>(cursorPhys->x - currentPhys->x) /
                        static_cast<double>(currentPhys->width),
                    0.0,
                    1.0);
                ry = std::clamp(
                    static_cast<double>(cursorPhys->y - currentPhys->y) /
                        static_cast<double>(currentPhys->height),
                    0.0,
                    1.0);
            } else if (oldSize.width() > 0 && oldSize.height() > 0) {
                rx = std::clamp(anchorLocalPos->x() / oldSize.width(), 0.0, 1.0);
                ry = std::clamp(anchorLocalPos->y() / oldSize.height(), 0.0, 1.0);
                anchorPhys = core::PhysicalPoint{
                    currentPhys->x + static_cast<int>(std::lround(rx * currentPhys->width)),
                    currentPhys->y + static_cast<int>(std::lround(ry * currentPhys->height)),
                };
            }
        }

        const core::PhysicalRect targetRect = core::computePinScalePhysicalRect(
            imagePhysicalSize(), scale_, targetDpr, *currentPhys, anchorPhys, rx, ry, kBorderPx);
        if (!targetRect.isEmpty()) {
            const ScopedBool guard(applyingGeometry_);
            appliedPhys = pinHelper_.setWindowPhysicalRect(nativeId, targetRect, false);
        }
    }

    if (!appliedPhys) {
        const QSize newSize = computeWindowLogicalSize(scale_, targetDpr);
        const ScopedBool guard(applyingGeometry_);
        if (anchorLocalPos.has_value() && oldSize.width() > 0 && oldSize.height() > 0) {
            const double rx = std::clamp(anchorLocalPos->x() / oldSize.width(), 0.0, 1.0);
            const double ry = std::clamp(anchorLocalPos->y() / oldSize.height(), 0.0, 1.0);
            const QPoint anchorGlobal = mapToGlobal(anchorLocalPos->toPoint());
            const int newX =
                anchorGlobal.x() - static_cast<int>(std::lround(rx * newSize.width()));
            const int newY =
                anchorGlobal.y() - static_cast<int>(std::lround(ry * newSize.height()));
            setGeometry(QRect(QPoint(newX, newY), newSize));
        } else {
            const QPoint center = geometry().center();
            const QPoint topLeft(center.x() - newSize.width() / 2,
                                 center.y() - newSize.height() / 2);
            setGeometry(QRect(topLeft, newSize));
        }
    }

    showHudMessage(HudKind::Zoom,
                   QStringLiteral("%1%").arg(static_cast<int>(std::lround(scale_ * 100.0))));
}

void PinWindow::applyOpacity(double newOpacity) {
    opacity_ = core::clampPinOpacity(newOpacity);
    setWindowOpacity(opacity_);
    showHudMessage(
        HudKind::Opacity,
        localization_.tr(core::TextKey::PinHudOpacity)
            .arg(static_cast<int>(std::lround(opacity_ * 100.0))));
}

void PinWindow::showHudMessage(HudKind kind, const QString& text) {
    activeHudKind_ = kind;
    hudText_ = text;
    hudTimer_.start(kHudDurationMs);
    update();
}

void PinWindow::retranslateActiveHud() {
    switch (activeHudKind_) {
    case HudKind::None:
    case HudKind::Zoom:
        return;
    case HudKind::Opacity:
        hudText_ = localization_.tr(core::TextKey::PinHudOpacity)
                       .arg(static_cast<int>(std::lround(opacity_ * 100.0)));
        break;
    case HudKind::Copied:
        hudText_ = localization_.tr(core::TextKey::PinHudCopied);
        break;
    case HudKind::CopiedAsFile:
        hudText_ = localization_.tr(core::TextKey::PinHudCopiedAsFile);
        break;
    }
    update();
}

void PinWindow::copyToClipboard() {
    (void)ClipboardFileHelper::advanceClipboardGeneration();
    const auto res = clipboard_.copyImage(image_);
    if (res.ok) {
        showHudMessage(HudKind::Copied, localization_.tr(core::TextKey::PinHudCopied));
    } else {
        emit statusNotification(
            localization_.tr(core::TextKey::NotifyClipboardErrorTitle),
            localization_.formatClipboardError(res.errorKind, res.errorMessage),
            true);
    }
}

void PinWindow::copyAsFile() {
    const std::uint64_t generation = ClipboardFileHelper::advanceClipboardGeneration();
    ClipboardFileHelper::stagePngForClipboardAsync(
        image_,
        localization_.resolvedLanguage(),
        this,
        [this, generation](bool ok, const QString& pathOrError) {
            if (generation != ClipboardFileHelper::currentClipboardGeneration()) {
                return;
            }
            if (!ok) {
                emit statusNotification(
                    localization_.tr(core::TextKey::NotifyCopyAsFileFailedTitle),
                    pathOrError,
                    true);
                return;
            }
            const auto res = clipboard_.copyFilePath(pathOrError.toStdString());
            if (res.ok) {
                showHudMessage(HudKind::CopiedAsFile,
                               localization_.tr(core::TextKey::PinHudCopiedAsFile));
            } else {
                emit statusNotification(
                    localization_.tr(core::TextKey::NotifyClipboardErrorTitle),
                    localization_.formatClipboardError(res.errorKind, res.errorMessage),
                    true);
            }
        });
}

void PinWindow::saveToFile() {
    ImageSaveHelper::promptAndSaveAsync(
        image_,
        settings_,
        localization_,
        this,
        [this](const QString& title, const QString& msg) {
            emit statusNotification(title, msg, true);
        });
}

} // namespace aidiediepaste::ui
