#include "ui/DelayCountdownHud.h"

#include "core/i18n/TranslationCatalog.h"
#include "ui/CaptureToolbarTheme.h"
#include "ui/LocalizationManager.h"

#include <QEnterEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QScreen>
#include <QWindow>

#include <algorithm>

namespace aidiediepaste::ui {
namespace {

constexpr int kPillHeightPx = 42;
constexpr int kTopMarginPx = 20;
constexpr int kDotWidgetSizePx = 14;
constexpr int kCancelBtnSizePx = 24;
constexpr qreal kPillRadius = 19.0;

class AccentDotWidget final : public QWidget {
public:
    explicit AccentDotWidget(QWidget* parent = nullptr)
        : QWidget(parent) {
        setFixedSize(kDotWidgetSizePx, kDotWidgetSizePx);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QPointF center(width() * 0.5, height() * 0.5);
        p.setPen(Qt::NoPen);
        p.setBrush(toolbar_theme::primaryHoverBg());
        p.drawEllipse(center, 6.5, 6.5);
        p.setBrush(toolbar_theme::primaryFg());
        p.drawEllipse(center, 3.5, 3.5);
    }
};

class VerticalHairlineWidget final : public QWidget {
public:
    explicit VerticalHairlineWidget(QWidget* parent = nullptr)
        : QWidget(parent) {
        setFixedSize(toolbar_theme::kDividerWidth, toolbar_theme::kDividerHeight);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.fillRect(rect(), toolbar_theme::dividerColor());
    }
};

// Self-drawn vector '×' cancel button that never accepts keyboard focus or activates the HUD.
class CancelPillButton final : public QWidget {
    Q_OBJECT

public:
    explicit CancelPillButton(QWidget* parent = nullptr)
        : QWidget(parent) {
        setFixedSize(kCancelBtnSizePx, kCancelBtnSizePx);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
    }

signals:
    void clicked();

protected:
    void enterEvent(QEnterEvent* event) override {
        hovered_ = true;
        update();
        QWidget::enterEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        hovered_ = false;
        pressed_ = false;
        update();
        QWidget::leaveEvent(event);
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event != nullptr && event->button() == Qt::LeftButton) {
            pressed_ = true;
            update();
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event != nullptr && event->button() == Qt::LeftButton) {
            const bool wasPressed = pressed_;
            pressed_ = false;
            update();
            if (wasPressed && rect().contains(event->position().toPoint())) {
                emit clicked();
            }
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        if (pressed_) {
            p.setPen(Qt::NoPen);
            p.setBrush(toolbar_theme::dangerPressedBg());
            p.drawEllipse(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0));
        } else if (hovered_) {
            p.setPen(Qt::NoPen);
            p.setBrush(toolbar_theme::dangerHoverBg());
            p.drawEllipse(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0));
        }

        const QColor fg = (hovered_ || pressed_) ? toolbar_theme::dangerFg()
                                                 : toolbar_theme::textMuted();
        QPen pen(fg, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        const qreal cx = width() * 0.5;
        const qreal cy = height() * 0.5;
        constexpr qreal kArm = 4.2;
        p.drawLine(QPointF(cx - kArm, cy - kArm), QPointF(cx + kArm, cy + kArm));
        p.drawLine(QPointF(cx + kArm, cy - kArm), QPointF(cx - kArm, cy + kArm));
    }

private:
    bool hovered_ = false;
    bool pressed_ = false;
};

} // namespace

DelayCountdownHud::DelayCountdownHud(LocalizationManager& localization, QWidget* parent)
    : QWidget(parent),
      localization_(localization) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                   Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setFocusPolicy(Qt::NoFocus);
    setAutoFillBackground(false);
    setFixedHeight(kPillHeightPx);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(15, 0, 10, 0);
    layout->setSpacing(8);

    indicatorDot_ = new AccentDotWidget(this);
    layout->addWidget(indicatorDot_, 0, Qt::AlignVCenter);

    countdownLabel_ = new QLabel(this);
    countdownLabel_->setFont(toolbar_theme::uiFont(13, QFont::DemiBold));
    countdownLabel_->setStyleSheet(
        QStringLiteral("QLabel { color: #252348; background: transparent; }"));
    countdownLabel_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    countdownLabel_->setFocusPolicy(Qt::NoFocus);
    countdownLabel_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    layout->addWidget(countdownLabel_, 0, Qt::AlignVCenter);

    divider_ = new VerticalHairlineWidget(this);
    layout->addWidget(divider_, 0, Qt::AlignVCenter);

    auto* cancelBtn = new CancelPillButton(this);
    cancelButton_ = cancelBtn;
    connect(cancelBtn, &CancelPillButton::clicked, this, &DelayCountdownHud::cancelRequested);
    layout->addWidget(cancelBtn, 0, Qt::AlignVCenter);

    connect(&localization_,
            &LocalizationManager::languageChanged,
            this,
            &DelayCountdownHud::retranslateUi);

    retranslateUi();
}

void DelayCountdownHud::setRemainingSeconds(int seconds) {
    remainingSeconds_ = std::max(0, seconds);
    if (countdownLabel_ != nullptr) {
        countdownLabel_->setText(
            localization_.tr(core::TextKey::DelayHudCounting).arg(remainingSeconds_));
    }
    update();
}

void DelayCountdownHud::positionTopCenterOnScreen(QScreen* targetScreen) {
    QScreen* screen = (targetScreen != nullptr) ? targetScreen : QGuiApplication::primaryScreen();
    targetScreen_ = screen;
    updateStableGeometry();

    if (screen == nullptr) {
        return;
    }

    if (windowHandle() == nullptr) {
        createWinId();
    }
    if (windowHandle() != nullptr && windowHandle()->screen() != screen) {
        windowHandle()->setScreen(screen);
    }

    const QRect avail = screen->availableGeometry();
    const int x = avail.x() + std::max(0, (avail.width() - width()) / 2);
    const int y = avail.y() + kTopMarginPx;
    setGeometry(x, y, width(), kPillHeightPx);
}

void DelayCountdownHud::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    toolbar_theme::paintRoundedSurface(painter, rect(), kPillRadius);
}

void DelayCountdownHud::updateStableGeometry() {
    if (countdownLabel_ == nullptr) {
        return;
    }

    // Reserve stable width for two-digit countdowns ("30") so 10 -> 9 never jitters horizontally.
    const QString widestText = localization_.tr(core::TextKey::DelayHudCounting).arg(30);
    const QFontMetrics fm(countdownLabel_->font());
    const int stableLabelW = fm.horizontalAdvance(widestText) + 4;
    countdownLabel_->setFixedWidth(stableLabelW);

    const int totalW = 15 + kDotWidgetSizePx + 8 + stableLabelW + 8 +
                       toolbar_theme::kDividerWidth + 8 + kCancelBtnSizePx + 10;
    setFixedSize(totalW, kPillHeightPx);
}

void DelayCountdownHud::retranslateUi() {
    if (cancelButton_ != nullptr) {
        cancelButton_->setToolTip(localization_.tr(core::TextKey::DelayHudCancelTooltip));
    }
    setRemainingSeconds(remainingSeconds_);
    updateStableGeometry();
    if (isVisible() && targetScreen_ != nullptr) {
        positionTopCenterOnScreen(targetScreen_.data());
    }
}

} // namespace aidiediepaste::ui

#include "DelayCountdownHud.moc"
