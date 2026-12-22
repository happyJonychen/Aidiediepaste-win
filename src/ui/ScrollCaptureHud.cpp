#include "ui/ScrollCaptureHud.h"

#include "core/capture/FloatingUiPlacement.h"
#include "core/i18n/TranslationCatalog.h"
#include "ui/CaptureToolbarTheme.h"
#include "ui/LocalizationManager.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <cmath>

namespace aidiediepaste::ui {
namespace {

constexpr int kHudWidthPx = 184;
constexpr int kHudHeightPx = 332;
constexpr int kThumbBoxHeightPx = 152;

class LiveThumbCanvas final : public QWidget {
public:
    explicit LiveThumbCanvas(QWidget* parent = nullptr)
        : QWidget(parent) {
        setFixedHeight(kThumbBoxHeightPx);
        setAttribute(Qt::WA_OpaquePaintEvent, false);
    }

    void setThumbnail(QImage thumb) {
        thumb_ = std::move(thumb);
        update();
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF frame = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        p.setPen(QPen(toolbar_theme::surfaceBorder(), 1.0));
        p.setBrush(toolbar_theme::subtleBg());
        p.drawRoundedRect(frame, 7.0, 7.0);

        if (thumb_.isNull()) {
            return;
        }

        const QRect inner = rect().adjusted(4, 4, -4, -4);
        if (inner.width() <= 0 || inner.height() <= 0) {
            return;
        }

        const double scaleX = static_cast<double>(inner.width()) / static_cast<double>(thumb_.width());
        const double scaleY = static_cast<double>(inner.height()) / static_cast<double>(thumb_.height());
        const double scale = std::min({1.0, scaleX, scaleY});
        const int drawW = std::max(1, static_cast<int>(std::lround(thumb_.width() * scale)));
        const int drawH = std::max(1, static_cast<int>(std::lround(thumb_.height() * scale)));
        const int drawX = inner.x() + (inner.width() - drawW) / 2;
        const int drawY = inner.y() + (inner.height() - drawH) / 2;

        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(QRect(drawX, drawY, drawW, drawH), thumb_);
    }

private:
    QImage thumb_;
};

} // namespace

ScrollCaptureHud::ScrollCaptureHud(LocalizationManager& localization, QWidget* parent)
    : QWidget(parent),
      localization_(localization) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setAutoFillBackground(false);
    setFixedSize(kHudWidthPx, kHudHeightPx);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(6);

    titleLabel_ = new QLabel(this);
    titleLabel_->setFont(toolbar_theme::uiFont(13, QFont::DemiBold));
    titleLabel_->setStyleSheet(QStringLiteral("QLabel { color: #252348; background: transparent; }"));
    root->addWidget(titleLabel_);

    dimensionsLabel_ = new QLabel(this);
    dimensionsLabel_->setFont(toolbar_theme::uiFont(11, QFont::Medium));
    dimensionsLabel_->setStyleSheet(QStringLiteral("QLabel { color: #5A5D7A; background: transparent; }"));
    root->addWidget(dimensionsLabel_);

    statusLabel_ = new QLabel(this);
    statusLabel_->setFont(toolbar_theme::uiFont(11, QFont::Normal));
    statusLabel_->setWordWrap(true);
    statusLabel_->setMinimumHeight(30);
    statusLabel_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    root->addWidget(statusLabel_);

    thumbnailView_ = new LiveThumbCanvas(this);
    root->addWidget(thumbnailView_);

    pauseResumeButton_ = new QPushButton(this);
    pauseResumeButton_->setCursor(Qt::PointingHandCursor);
    pauseResumeButton_->setFont(toolbar_theme::uiFont(12, QFont::Medium));
    pauseResumeButton_->setFixedHeight(27);
    pauseResumeButton_->setStyleSheet(QStringLiteral(
        "QPushButton {"
        "  background-color: #F7F8FC;"
        "  color: #252348;"
        "  border: 1px solid #E1E3EE;"
        "  border-radius: 7px;"
        "}"
        "QPushButton:hover { background-color: #ECEEFE; border-color: #CFD3F8; color: #312B8A; }"
        "QPushButton:pressed { background-color: #DFE3FC; border-color: #BFC3F5; color: #242059; }"
        "QPushButton:disabled { background-color: #F7F8FC; color: #B4B8CC; border-color: #E8EAF5; }"));
    connect(pauseResumeButton_,
            &QPushButton::clicked,
            this,
            &ScrollCaptureHud::togglePauseResumeRequested);
    root->addWidget(pauseResumeButton_);

    auto* bottomRow = new QHBoxLayout();
    bottomRow->setContentsMargins(0, 0, 0, 0);
    bottomRow->setSpacing(6);

    cancelButton_ = new QPushButton(this);
    cancelButton_->setCursor(Qt::PointingHandCursor);
    cancelButton_->setFont(toolbar_theme::uiFont(12, QFont::Medium));
    cancelButton_->setFixedHeight(28);
    cancelButton_->setStyleSheet(QStringLiteral(
        "QPushButton {"
        "  background-color: #FEF2F2;"
        "  color: #DC2626;"
        "  border: 1px solid #FECACA;"
        "  border-radius: 7px;"
        "}"
        "QPushButton:hover { background-color: #FEE2E2; }"
        "QPushButton:pressed { background-color: #FECACA; }"));
    connect(cancelButton_, &QPushButton::clicked, this, &ScrollCaptureHud::cancelRequested);
    bottomRow->addWidget(cancelButton_, 1);

    finishButton_ = new QPushButton(this);
    finishButton_->setCursor(Qt::PointingHandCursor);
    finishButton_->setFont(toolbar_theme::uiFont(12, QFont::DemiBold));
    finishButton_->setFixedHeight(28);
    finishButton_->setStyleSheet(QStringLiteral(
        "QPushButton {"
        "  background-color: #F25C3B;"
        "  color: #FFFFFF;"
        "  border: none;"
        "  border-radius: 7px;"
        "}"
        "QPushButton:hover { background-color: #E34625; }"
        "QPushButton:pressed { background-color: #CC3A1B; }"
        "QPushButton:disabled { background-color: #E7E9F5; color: #A0A4BC; }"));
    connect(finishButton_, &QPushButton::clicked, this, &ScrollCaptureHud::finishRequested);
    bottomRow->addWidget(finishButton_, 1);

    root->addLayout(bottomRow);

    connect(&localization_,
            &LocalizationManager::languageChanged,
            this,
            &ScrollCaptureHud::retranslateUi);

    retranslateUi();
}

void ScrollCaptureHud::positionOutsideRegion(const QRect& targetLogicalDesktop,
                                             const QRect& monitorLogicalBounds,
                                             QScreen* targetScreen) {
    const core::LogicalRect sel{
        targetLogicalDesktop.x(),
        targetLogicalDesktop.y(),
        targetLogicalDesktop.width(),
        targetLogicalDesktop.height(),
    };
    const core::LogicalRect mon{
        monitorLogicalBounds.x(),
        monitorLogicalBounds.y(),
        monitorLogicalBounds.width(),
        monitorLogicalBounds.height(),
    };

    const core::LogicalRect placed = core::computeOcrSidePanelRect(
        sel, core::LogicalRect{}, kHudWidthPx, kHudHeightPx, mon, 12, 8);

    if (targetScreen != nullptr) {
        if (windowHandle() == nullptr) {
            createWinId();
        }
        if (windowHandle() != nullptr && windowHandle()->screen() != targetScreen) {
            windowHandle()->setScreen(targetScreen);
        }
    }

    setGeometry(placed.x, placed.y, kHudWidthPx, kHudHeightPx);
}

void ScrollCaptureHud::setState(ScrollHudState state) {
    state_ = state;
    updateStatusAndButtons();
}

void ScrollCaptureHud::updateProgress(int widthPx, int heightPx, const QImage& downsampledPreview) {
    stitchedWidthPx_ = widthPx;
    stitchedHeightPx_ = heightPx;
    updateDimensionsLabel();
    if (auto* canvas = dynamic_cast<LiveThumbCanvas*>(thumbnailView_)) {
        canvas->setThumbnail(downsampledPreview);
    }
    if (finishButton_ != nullptr) {
        finishButton_->setEnabled(widthPx > 0 && heightPx > 0);
    }
}

void ScrollCaptureHud::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    toolbar_theme::paintRoundedSurface(painter, rect(), toolbar_theme::kSurfaceRadius);
}

void ScrollCaptureHud::keyPressEvent(QKeyEvent* event) {
    if (event == nullptr) {
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        emit cancelRequested();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter ||
        event->key() == Qt::Key_Space) {
        if (stitchedWidthPx_ > 0 && stitchedHeightPx_ > 0) {
            emit finishRequested();
        }
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void ScrollCaptureHud::updateDimensionsLabel() {
    if (dimensionsLabel_ == nullptr) {
        return;
    }
    if (stitchedWidthPx_ > 0 && stitchedHeightPx_ > 0) {
        dimensionsLabel_->setText(localization_.tr(core::TextKey::ScrollHudDimensions)
                                      .arg(stitchedWidthPx_)
                                      .arg(stitchedHeightPx_));
    } else {
        dimensionsLabel_->setText(QStringLiteral("—"));
    }
}

void ScrollCaptureHud::updateStatusAndButtons() {
    if (statusLabel_ == nullptr || pauseResumeButton_ == nullptr) {
        return;
    }

    switch (state_) {
    case ScrollHudState::Starting:
        statusLabel_->setText(localization_.tr(core::TextKey::ScrollHudStatusStarting));
        statusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #3B349E; background: transparent; }"));
        pauseResumeButton_->setText(localization_.tr(core::TextKey::ScrollHudButtonPause));
        pauseResumeButton_->setEnabled(false);
        break;

    case ScrollHudState::AutoScrolling:
        statusLabel_->setText(localization_.tr(core::TextKey::ScrollHudStatusAuto));
        statusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #3B349E; font-weight: 500; background: transparent; }"));
        pauseResumeButton_->setText(localization_.tr(core::TextKey::ScrollHudButtonPause));
        pauseResumeButton_->setEnabled(true);
        break;

    case ScrollHudState::Paused:
        statusLabel_->setText(localization_.tr(core::TextKey::ScrollHudStatusPaused));
        statusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #B45309; background: transparent; }"));
        pauseResumeButton_->setText(localization_.tr(core::TextKey::ScrollHudButtonResume));
        pauseResumeButton_->setEnabled(true);
        break;

    case ScrollHudState::ManualScrolling:
        statusLabel_->setText(localization_.tr(core::TextKey::ScrollHudStatusManual));
        statusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #B45309; font-weight: 500; background: transparent; }"));
        pauseResumeButton_->setText(localization_.tr(core::TextKey::ScrollHudButtonResume));
        pauseResumeButton_->setEnabled(true);
        break;

    case ScrollHudState::SlowDown:
        statusLabel_->setText(localization_.tr(core::TextKey::ScrollHudStatusSlowDown));
        statusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #DC2626; background: transparent; }"));
        pauseResumeButton_->setText(localization_.tr(core::TextKey::ScrollHudButtonResume));
        pauseResumeButton_->setEnabled(true);
        break;

    case ScrollHudState::ReachedBottom:
        statusLabel_->setText(localization_.tr(core::TextKey::ScrollHudStatusReachedBottom));
        statusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #16A34A; font-weight: 500; background: transparent; }"));
        pauseResumeButton_->setText(localization_.tr(core::TextKey::ScrollHudButtonResume));
        pauseResumeButton_->setEnabled(true);
        break;

    case ScrollHudState::HeightCapReached:
        statusLabel_->setText(localization_.tr(core::TextKey::ScrollHudStatusHeightCap));
        statusLabel_->setStyleSheet(
            QStringLiteral("QLabel { color: #16A34A; font-weight: 500; background: transparent; }"));
        pauseResumeButton_->setText(localization_.tr(core::TextKey::ScrollHudButtonPause));
        pauseResumeButton_->setEnabled(false);
        break;
    }

    if (finishButton_ != nullptr) {
        finishButton_->setEnabled(stitchedWidthPx_ > 0 && stitchedHeightPx_ > 0);
    }
}

void ScrollCaptureHud::retranslateUi() {
    if (titleLabel_ != nullptr) {
        titleLabel_->setText(localization_.tr(core::TextKey::ScrollHudTitle));
    }
    if (finishButton_ != nullptr) {
        finishButton_->setText(localization_.tr(core::TextKey::ScrollHudButtonFinish));
    }
    if (cancelButton_ != nullptr) {
        cancelButton_->setText(localization_.tr(core::TextKey::ScrollHudButtonCancel));
    }
    updateDimensionsLabel();
    updateStatusAndButtons();
}

} // namespace aidiediepaste::ui
