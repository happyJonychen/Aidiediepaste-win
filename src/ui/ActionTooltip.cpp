#include "ui/ActionTooltip.h"

#include "ui/CaptureToolbarTheme.h"

#include <QFontMetrics>
#include <QGuiApplication>
#include <QPaintEvent>
#include <QPainter>
#include <QScreen>
#include <QWindow>

namespace aidiediepaste::ui {

ActionTooltip::ActionTooltip(QWidget* parent)
    : QWidget(parent) {
    setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                   Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAutoFillBackground(false);
    setFocusPolicy(Qt::NoFocus);

    clock_.start();

    delayTimer_.setSingleShot(true);
    connect(&delayTimer_, &QTimer::timeout, this, &ActionTooltip::showForPendingAnchor);
}

void ActionTooltip::requestForWidget(QWidget* anchor, const QString& text) {
    if (anchor == nullptr || text.isEmpty()) {
        cancelPendingHover();
        return;
    }

    if (isVisible() && activeAnchor_ == anchor && text_ == text) {
        return;
    }

    if (!isVisible() && delayTimer_.isActive() && pendingAnchor_ == anchor &&
        pendingText_ == text) {
        return;
    }

    pendingAnchor_ = anchor;
    pendingText_ = text;

    const int delayMs = hoverState_.delayForHover(clock_.elapsed());
    if (delayMs <= 0) {
        delayTimer_.stop();
        showForPendingAnchor();
    } else {
        delayTimer_.start(delayMs);
    }
}

void ActionTooltip::cancelPendingHover() {
    delayTimer_.stop();
    pendingAnchor_.clear();
    pendingText_.clear();
}

void ActionTooltip::leaveHostBar() {
    delayTimer_.stop();
    pendingAnchor_.clear();
    pendingText_.clear();
    activeAnchor_.clear();
    if (isVisible()) {
        hide();
    }
    hoverState_.onLeaveBar(clock_.elapsed());
}

void ActionTooltip::dismissImmediately() {
    delayTimer_.stop();
    pendingAnchor_.clear();
    pendingText_.clear();
    activeAnchor_.clear();
    if (isVisible()) {
        hide();
    }
    hoverState_.onImmediateDismiss();
}

QSize ActionTooltip::sizeHint() const {
    const QFontMetrics fm(toolbar_theme::uiFont(toolbar_theme::kTooltipFontPx));
    const int textW = fm.horizontalAdvance(text_);
    const int textH = fm.height();
    return {textW + toolbar_theme::kTooltipPaddingH * 2 + 2,
            textH + toolbar_theme::kTooltipPaddingV * 2 + 2};
}

void ActionTooltip::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    toolbar_theme::paintRoundedSurface(painter, rect(), toolbar_theme::kTooltipRadius);

    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setFont(toolbar_theme::uiFont(toolbar_theme::kTooltipFontPx));
    painter.setPen(toolbar_theme::textPrimary());
    painter.drawText(rect(), Qt::AlignCenter, text_);
}

void ActionTooltip::showForPendingAnchor() {
    // Safeguard 3: validate QPointer and visibility at timer fire time.
    if (!pendingAnchor_ || !pendingAnchor_->isVisible() || pendingText_.isEmpty()) {
        dismissImmediately();
        return;
    }
    if (const QWidget* hostWindow = pendingAnchor_->window();
        hostWindow == nullptr || !hostWindow->isVisible()) {
        dismissImmediately();
        return;
    }

    const QRect anchorGlobal(pendingAnchor_->mapToGlobal(QPoint(0, 0)), pendingAnchor_->size());
    QScreen* targetScreen = nullptr;
    if (const QWidget* hostWindow = pendingAnchor_->window()) {
        targetScreen = hostWindow->screen();
    }
    if (targetScreen == nullptr) {
        targetScreen = QGuiApplication::screenAt(anchorGlobal.center());
    }
    if (targetScreen == nullptr) {
        targetScreen = QGuiApplication::primaryScreen();
    }

    text_ = pendingText_;
    activeAnchor_ = pendingAnchor_;

    // Safeguard 1: ensure native window handle exists before setScreen(), then compute
    // sizeHint() / resize() on that screen before clamping and positioning.
    if (targetScreen != nullptr) {
        if (windowHandle() == nullptr) {
            createWinId();
        }
        if (QWindow* handle = windowHandle()) {
            handle->setScreen(targetScreen);
        }
    }

    const QSize tipSize = sizeHint();
    resize(tipSize);

    const QRect monitorGeom =
        (targetScreen != nullptr) ? targetScreen->geometry() : QRect(0, 0, 1920, 1080);
    const core::LogicalRect anchorRect{
        anchorGlobal.x(), anchorGlobal.y(), anchorGlobal.width(), anchorGlobal.height()};
    const core::LogicalRect monitorRect{
        monitorGeom.x(), monitorGeom.y(), monitorGeom.width(), monitorGeom.height()};

    const core::LogicalPoint pos = core::computeTooltipPosition(
        anchorRect,
        tipSize.width(),
        tipSize.height(),
        monitorRect,
        toolbar_theme::kTooltipGap,
        toolbar_theme::kTooltipScreenMargin);

    move(pos.x, pos.y);
    show();
    raise();
    update();
    hoverState_.onShown();
}

} // namespace aidiediepaste::ui
