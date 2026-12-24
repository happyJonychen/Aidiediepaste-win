#include "ui/UserGuideDialog.h"

#include "core/config/AppSettings.h"
#include "core/i18n/AppLanguage.h"
#include "core/i18n/TranslationCatalog.h"
#include "platform/IScrollHelper.h"
#include "ui/AppIcon.h"
#include "ui/HotkeyCoordinator.h"
#include "ui/LocalizationManager.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QEvent>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPen>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace aidiediepaste::ui {
namespace {

constexpr int kDialogWidthPx = 564;
constexpr int kDialogHeightPx = 508;
constexpr int kBannerHeightPx = 148;

struct BannerPalette {
    QColor cardBg;
    QColor cardBorder;
    QColor surface;
    QColor surfaceBorder;
    QColor surfaceMuted;
    QColor inkPrimary;
    QColor inkMuted;
    QColor accent;
    QColor accentSoft;
    QColor red;
    QColor amber;
    QColor green;
};

BannerPalette makeBannerPalette(bool dark) noexcept {
    if (dark) {
        return {
            .cardBg = QColor(0x1E, 0x29, 0x3B),
            .cardBorder = QColor(0x33, 0x41, 0x55),
            .surface = QColor(0x0F, 0x17, 0x2A),
            .surfaceBorder = QColor(0x47, 0x55, 0x69),
            .surfaceMuted = QColor(0x33, 0x41, 0x55),
            .inkPrimary = QColor(0xF1, 0xF5, 0xF9),
            .inkMuted = QColor(0x94, 0xA3, 0xB8),
            .accent = QColor(0x3B, 0x82, 0xF6),
            .accentSoft = QColor(0x1D, 0x4E, 0xD8, 70),
            .red = QColor(0xF8, 0x71, 0x71),
            .amber = QColor(0xFB, 0xBF, 0x24),
            .green = QColor(0x4A, 0xDE, 0x80),
        };
    }
    return {
        .cardBg = QColor(0xF8, 0xFA, 0xFC),
        .cardBorder = QColor(0xE2, 0xE8, 0xF0),
        .surface = QColor(0xFF, 0xFF, 0xFF),
        .surfaceBorder = QColor(0xCB, 0xD5, 0xE1),
        .surfaceMuted = QColor(0xE2, 0xE8, 0xF0),
        .inkPrimary = QColor(0x0F, 0x17, 0x2A),
        .inkMuted = QColor(0x64, 0x74, 0x8B),
        .accent = QColor(0x25, 0x63, 0xEB),
        .accentSoft = QColor(0xDB, 0xEA, 0xFE),
        .red = QColor(0xEF, 0x44, 0x44),
        .amber = QColor(0xF5, 0x9E, 0x0B),
        .green = QColor(0x16, 0xA3, 0x4A),
    };
}

class GuideIllustrationBanner final : public QWidget {
public:
    explicit GuideIllustrationBanner(QWidget* parent = nullptr)
        : QWidget(parent) {
        setFixedHeight(kBannerHeightPx);
        setAttribute(Qt::WA_OpaquePaintEvent, false);
    }

    void setPage(int page) {
        page_ = std::clamp(page, 0, UserGuideDialog::kPageCount - 1);
        update();
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const bool dark = palette().color(QPalette::Window).lightness() < 128;
        const BannerPalette pal = makeBannerPalette(dark);

        const QRectF frame = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        p.setPen(QPen(pal.cardBorder, 1.0));
        p.setBrush(pal.cardBg);
        p.drawRoundedRect(frame, 10.0, 10.0);

        switch (page_) {
        case 0:
            paintPage1Welcome(p, frame, pal);
            break;
        case 1:
            paintPage2Annotate(p, frame, pal);
            break;
        case 2:
            paintPage3Pin(p, frame, pal);
            break;
        case 3:
            paintPage4OcrAndScroll(p, frame, pal);
            break;
        case 4:
        default:
            paintPage5TrayAndPortable(p, frame, pal);
            break;
        }
    }

private:
    static void drawMiniHandle(QPainter& p, const QPointF& c, const BannerPalette& pal) {
        p.setPen(QPen(pal.accent, 1.4));
        p.setBrush(pal.surface);
        p.drawEllipse(c, 3.0, 3.0);
    }

    static void paintPage1Welcome(QPainter& p, const QRectF& frame, const BannerPalette& pal) {
        const qreal cx = frame.center().x();
        const qreal cy = frame.center().y();

        // Subtle selection frame around the brand emblem
        const QRectF selRect(cx - 108.0, cy - 48.0, 216.0, 96.0);
        QPen dashPen(pal.accent, 1.5, Qt::DashLine);
        p.setPen(dashPen);
        p.setBrush(pal.accentSoft);
        p.drawRoundedRect(selRect, 8.0, 8.0);

        drawMiniHandle(p, selRect.topLeft(), pal);
        drawMiniHandle(p, selRect.topRight(), pal);
        drawMiniHandle(p, selRect.bottomLeft(), pal);
        drawMiniHandle(p, selRect.bottomRight(), pal);

        // Brand emblem in center
        const QRectF iconRect(cx - 38.0, cy - 38.0, 76.0, 76.0);
        paintAppIcon(p, iconRect, false);

        // Small floating timer pill on top-right of selection schematic (Delayed Capture)
        const QRectF pill(selRect.right() + 14.0, cy - 34.0, 78.0, 26.0);
        p.setPen(QPen(pal.surfaceBorder, 1.0));
        p.setBrush(pal.surface);
        p.drawRoundedRect(pill, 13.0, 13.0);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.accent);
        p.drawEllipse(QPointF(pill.left() + 14.0, pill.center().y()), 4.0, 4.0);
        QFont badgeFont(QStringLiteral("Segoe UI"), 9, QFont::DemiBold);
        p.setFont(badgeFont);
        p.setPen(pal.inkPrimary);
        p.drawText(pill.adjusted(22.0, 0.0, -6.0, 0.0), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("3 s"));

        // Small smart window card on left side
        const QRectF winCard(selRect.left() - 92.0, cy - 28.0, 78.0, 56.0);
        p.setPen(QPen(pal.surfaceBorder, 1.0));
        p.setBrush(pal.surface);
        p.drawRoundedRect(winCard, 6.0, 6.0);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.surfaceMuted);
        p.drawRoundedRect(QRectF(winCard.left() + 6.0, winCard.top() + 7.0, 66.0, 10.0), 3.0, 3.0);
        p.setBrush(pal.accentSoft);
        p.setPen(QPen(pal.accent, 1.2));
        p.drawRoundedRect(QRectF(winCard.left() + 8.0, winCard.top() + 23.0, 62.0, 24.0), 4.0, 4.0);
    }

    static void paintPage2Annotate(QPainter& p, const QRectF& frame, const BannerPalette& pal) {
        const qreal cx = frame.center().x();
        const qreal cy = frame.center().y();
        const QRectF canvas(cx - 178.0, cy - 52.0, 356.0, 104.0);

        p.setPen(QPen(pal.surfaceBorder, 1.0));
        p.setBrush(pal.surface);
        p.drawRoundedRect(canvas, 8.0, 8.0);

        // 1. Box annotation with handles
        const QRectF box(canvas.left() + 20.0, canvas.top() + 20.0, 78.0, 58.0);
        p.setPen(QPen(pal.red, 2.2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(box);
        for (const QPointF& pt : {box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight()}) {
            p.setPen(QPen(pal.red, 1.2));
            p.setBrush(pal.surface);
            p.drawRect(QRectF(pt.x() - 3.0, pt.y() - 3.0, 6.0, 6.0));
        }

        // 2. Diagonal Arrow annotation
        const QPointF aStart(canvas.left() + 124.0, canvas.bottom() - 24.0);
        const QPointF aEnd(canvas.left() + 194.0, canvas.top() + 24.0);
        p.setPen(QPen(pal.accent, 2.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(aStart, aEnd);
        QPolygonF head;
        head << aEnd
             << QPointF(aEnd.x() - 12.0, aEnd.y() + 1.0)
             << QPointF(aEnd.x() - 4.0, aEnd.y() + 11.0);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.accent);
        p.drawPolygon(head);

        // 3. Formatted Text box
        const QRectF txtBox(canvas.left() + 214.0, canvas.top() + 18.0, 56.0, 32.0);
        p.setPen(QPen(pal.amber, 1.3, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(txtBox, 4.0, 4.0);
        QFont txtFont(QStringLiteral("Segoe UI"), 13, QFont::Bold);
        p.setFont(txtFont);
        p.setPen(pal.inkPrimary);
        p.drawText(txtBox, Qt::AlignCenter, QStringLiteral("Aa"));

        // 4. Mosaic grid patch
        const qreal mx = canvas.left() + 286.0;
        const qreal my = canvas.top() + 24.0;
        const qreal cell = 13.0;
        const QColor shades[3] = {pal.surfaceMuted, pal.inkMuted, pal.accentSoft};
        p.setPen(Qt::NoPen);
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                p.setBrush(shades[(r * 3 + c) % 3]);
                p.drawRect(QRectF(mx + c * cell, my + r * cell, cell - 1.0, cell - 1.0));
            }
        }
    }

    static void paintPage3Pin(QPainter& p, const QRectF& frame, const BannerPalette& pal) {
        const qreal cx = frame.center().x();
        const qreal cy = frame.center().y();

        // Back background desktop card
        const QRectF bgCard(cx - 148.0, cy - 42.0, 176.0, 88.0);
        p.setPen(QPen(pal.surfaceBorder, 1.0));
        p.setBrush(pal.surfaceMuted);
        p.drawRoundedRect(bgCard, 7.0, 7.0);

        // Front floating pinned card with subtle shadow & blue highlight border
        const QRectF pinCard(cx - 42.0, cy - 46.0, 188.0, 94.0);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 26));
        p.drawRoundedRect(pinCard.translated(4.0, 5.0), 8.0, 8.0);

        p.setPen(QPen(pal.accent, 2.0));
        p.setBrush(pal.surface);
        p.drawRoundedRect(pinCard, 8.0, 8.0);

        // Abstract image content lines inside pinned card
        p.setPen(Qt::NoPen);
        p.setBrush(pal.accentSoft);
        p.drawRoundedRect(QRectF(pinCard.left() + 14.0, pinCard.top() + 16.0, 72.0, 48.0), 5.0, 5.0);
        p.setBrush(pal.surfaceMuted);
        p.drawRoundedRect(QRectF(pinCard.left() + 98.0, pinCard.top() + 20.0, 72.0, 10.0), 3.0, 3.0);
        p.drawRoundedRect(QRectF(pinCard.left() + 98.0, pinCard.top() + 38.0, 56.0, 10.0), 3.0, 3.0);
        p.drawRoundedRect(QRectF(pinCard.left() + 98.0, pinCard.top() + 56.0, 64.0, 8.0), 3.0, 3.0);

        // Zoom badge "125%"
        const QRectF zoomPill(pinCard.right() - 56.0, pinCard.bottom() - 26.0, 48.0, 20.0);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.accent);
        p.drawRoundedRect(zoomPill, 10.0, 10.0);
        p.setPen(QColor(0xFF, 0xFF, 0xFF));
        p.setFont(QFont(QStringLiteral("Segoe UI"), 8, QFont::DemiBold));
        p.drawText(zoomPill, Qt::AlignCenter, QStringLiteral("125%"));
    }

    static void paintPage4OcrAndScroll(QPainter& p, const QRectF& frame, const BannerPalette& pal) {
        const qreal cx = frame.center().x();
        const qreal cy = frame.center().y();

        // Left: Capture selection + external OCR panel side-by-side
        const QRectF selBox(cx - 196.0, cy - 42.0, 104.0, 84.0);
        p.setPen(QPen(pal.accent, 1.8));
        p.setBrush(pal.surface);
        p.drawRoundedRect(selBox, 6.0, 6.0);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.inkMuted);
        for (int i = 0; i < 4; ++i) {
            p.drawRoundedRect(
                QRectF(selBox.left() + 12.0, selBox.top() + 16.0 + i * 15.0, 76.0 - (i % 2) * 18.0, 6.0),
                2.5,
                2.5);
        }

        const QRectF ocrPanel(selBox.right() + 10.0, cy - 42.0, 114.0, 84.0);
        p.setPen(QPen(pal.surfaceBorder, 1.0));
        p.setBrush(pal.surface);
        p.drawRoundedRect(ocrPanel, 7.0, 7.0);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.accentSoft);
        p.drawRoundedRect(QRectF(ocrPanel.left() + 8.0, ocrPanel.top() + 8.0, 46.0, 16.0), 4.0, 4.0);
        p.setPen(pal.accent);
        p.setFont(QFont(QStringLiteral("Segoe UI"), 8, QFont::Bold));
        p.drawText(QRectF(ocrPanel.left() + 8.0, ocrPanel.top() + 8.0, 46.0, 16.0),
                   Qt::AlignCenter,
                   QStringLiteral("OCR"));
        p.setPen(Qt::NoPen);
        p.setBrush(pal.surfaceMuted);
        for (int i = 0; i < 3; ++i) {
            p.drawRoundedRect(
                QRectF(ocrPanel.left() + 10.0, ocrPanel.top() + 32.0 + i * 14.0, 92.0 - i * 12.0, 6.0),
                2.5,
                2.5);
        }

        // Right: Vertical scrolling stitched strip + downward scroll arrow
        const QRectF strip(cx + 68.0, cy - 52.0, 88.0, 104.0);
        p.setPen(QPen(pal.green, 1.6));
        p.setBrush(pal.surface);
        p.drawRoundedRect(strip, 6.0, 6.0);
        p.setPen(QPen(pal.surfaceBorder, 1.0, Qt::DashLine));
        p.drawLine(QPointF(strip.left() + 6.0, strip.top() + 35.0),
                   QPointF(strip.right() - 6.0, strip.top() + 35.0));
        p.drawLine(QPointF(strip.left() + 6.0, strip.top() + 69.0),
                   QPointF(strip.right() - 6.0, strip.top() + 69.0));
        p.setPen(Qt::NoPen);
        p.setBrush(pal.surfaceMuted);
        for (int seg = 0; seg < 3; ++seg) {
            const qreal sy = strip.top() + 10.0 + seg * 34.0;
            p.drawRoundedRect(QRectF(strip.left() + 12.0, sy, 58.0, 6.0), 2.0, 2.0);
            p.drawRoundedRect(QRectF(strip.left() + 12.0, sy + 11.0, 42.0, 6.0), 2.0, 2.0);
        }

        // Downward arrow beside scroll strip
        const qreal ax = strip.right() + 20.0;
        p.setPen(QPen(pal.green, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(ax, cy - 24.0), QPointF(ax, cy + 20.0));
        p.drawLine(QPointF(ax - 7.0, cy + 12.0), QPointF(ax, cy + 21.0));
        p.drawLine(QPointF(ax + 7.0, cy + 12.0), QPointF(ax, cy + 21.0));
    }

    static void paintPage5TrayAndPortable(QPainter& p,
                                          const QRectF& frame,
                                          const BannerPalette& pal) {
        const qreal cx = frame.center().x();
        const qreal cy = frame.center().y();

        // Left: Mini tray menu floating over taskbar with compact app icon
        const QRectF trayMenu(cx - 170.0, cy - 50.0, 128.0, 68.0);
        p.setPen(QPen(pal.surfaceBorder, 1.0));
        p.setBrush(pal.surface);
        p.drawRoundedRect(trayMenu, 6.0, 6.0);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.accentSoft);
        p.drawRoundedRect(QRectF(trayMenu.left() + 6.0, trayMenu.top() + 8.0, 116.0, 14.0), 3.0, 3.0);
        p.setBrush(pal.surfaceMuted);
        p.drawRoundedRect(QRectF(trayMenu.left() + 10.0, trayMenu.top() + 28.0, 86.0, 8.0), 3.0, 3.0);
        p.drawRoundedRect(QRectF(trayMenu.left() + 10.0, trayMenu.top() + 44.0, 72.0, 8.0), 3.0, 3.0);

        const QRectF taskbar(cx - 184.0, cy + 24.0, 156.0, 26.0);
        p.setPen(QPen(pal.surfaceBorder, 1.0));
        p.setBrush(pal.surfaceMuted);
        p.drawRoundedRect(taskbar, 5.0, 5.0);
        paintAppIcon(p, QRectF(taskbar.right() - 28.0, taskbar.top() + 4.0, 18.0, 18.0), true);

        // Right: Portable folder + settings.ini badge
        const QRectF folder(cx + 18.0, cy - 34.0, 158.0, 74.0);
        p.setPen(QPen(pal.surfaceBorder, 1.0));
        p.setBrush(pal.surface);
        p.drawRoundedRect(folder, 8.0, 8.0);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.amber);
        p.drawRoundedRect(QRectF(folder.left() + 14.0, folder.top() - 8.0, 48.0, 14.0), 4.0, 4.0);
        p.setBrush(pal.accentSoft);
        p.drawRoundedRect(QRectF(folder.left() + 14.0, folder.top() + 16.0, 130.0, 26.0), 5.0, 5.0);
        p.setPen(pal.accent);
        p.setFont(QFont(QStringLiteral("Consolas"), 9, QFont::DemiBold));
        p.drawText(QRectF(folder.left() + 14.0, folder.top() + 16.0, 130.0, 26.0),
                   Qt::AlignCenter,
                   QStringLiteral("settings.ini"));
        p.setPen(pal.inkMuted);
        p.setFont(QFont(QStringLiteral("Segoe UI"), 8, QFont::Medium));
        p.drawText(QRectF(folder.left() + 14.0, folder.top() + 46.0, 130.0, 18.0),
                   Qt::AlignCenter,
                   QStringLiteral("Portable / Zero-Install"));
    }

    int page_ = 0;
};

class StepDotsWidget final : public QWidget {
    Q_OBJECT

public:
    explicit StepDotsWidget(int count, QWidget* parent = nullptr)
        : QWidget(parent),
          count_(std::max(1, count)) {
        setFixedHeight(16);
        setCursor(Qt::PointingHandCursor);
    }

    void setCurrentIndex(int index) {
        current_ = std::clamp(index, 0, count_ - 1);
        update();
    }

signals:
    void stepClicked(int index);

protected:
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event != nullptr && event->button() == Qt::LeftButton) {
            const int hit = hitTestDot(event->position().x());
            if (hit >= 0) {
                emit stepClicked(hit);
                event->accept();
                return;
            }
        }
        QWidget::mouseReleaseEvent(event);
    }

    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const bool dark = palette().color(QPalette::Window).lightness() < 128;
        const QColor activeColor = dark ? QColor(0x3B, 0x82, 0xF6) : QColor(0x25, 0x63, 0xEB);
        const QColor inactiveColor = dark ? QColor(0x47, 0x55, 0x69) : QColor(0xCB, 0xD5, 0xE1);

        const qreal totalW = totalRowWidth();
        qreal x = (width() - totalW) * 0.5;
        const qreal y = (height() - kDotHeight) * 0.5;

        p.setPen(Qt::NoPen);
        for (int i = 0; i < count_; ++i) {
            const qreal w = (i == current_) ? kActiveDotWidth : kInactiveDotWidth;
            p.setBrush(i == current_ ? activeColor : inactiveColor);
            p.drawRoundedRect(QRectF(x, y, w, kDotHeight), kDotHeight * 0.5, kDotHeight * 0.5);
            x += w + kDotGap;
        }
    }

private:
    static constexpr qreal kActiveDotWidth = 20.0;
    static constexpr qreal kInactiveDotWidth = 7.0;
    static constexpr qreal kDotHeight = 7.0;
    static constexpr qreal kDotGap = 7.0;

    [[nodiscard]] qreal totalRowWidth() const noexcept {
        return kActiveDotWidth + (count_ - 1) * kInactiveDotWidth + (count_ - 1) * kDotGap;
    }

    [[nodiscard]] int hitTestDot(qreal clickX) const noexcept {
        const qreal totalW = totalRowWidth();
        qreal x = (width() - totalW) * 0.5;
        for (int i = 0; i < count_; ++i) {
            const qreal w = (i == current_) ? kActiveDotWidth : kInactiveDotWidth;
            if (clickX >= x - 4.0 && clickX <= x + w + 4.0) {
                return i;
            }
            x += w + kDotGap;
        }
        return -1;
    }

    int count_ = UserGuideDialog::kPageCount;
    int current_ = 0;
};

} // namespace

UserGuideDialog::UserGuideDialog(core::AppSettings& settings,
                                 LocalizationManager& localization,
                                 HotkeyCoordinator& hotkeyCoordinator,
                                 platform::IScrollHelper* windowHelper,
                                 QWidget* parent)
    : QDialog(parent),
      settings_(settings),
      localization_(localization),
      hotkeyCoordinator_(hotkeyCoordinator),
      windowHelper_(windowHelper) {
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setAttribute(Qt::WA_DeleteOnClose, true);
    setFixedSize(kDialogWidthPx, kDialogHeightPx);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(12);

    // 1. Pure-QPainter illustration header banner
    auto* banner = new GuideIllustrationBanner(this);
    illustrationBanner_ = banner;
    root->addWidget(banner);

    // 2. Title + Step Counter row
    auto* titleRow = new QHBoxLayout();
    titleRow->setContentsMargins(0, 2, 0, 0);
    titleRow->setSpacing(8);

    pageTitleLabel_ = new QLabel(this);
    QFont titleFont = pageTitleLabel_->font();
    titleFont.setPointSize(titleFont.pointSize() + 4);
    titleFont.setBold(true);
    pageTitleLabel_->setFont(titleFont);
    titleRow->addWidget(pageTitleLabel_, 1);

    stepCounterLabel_ = new QLabel(this);
    stepCounterLabel_->setAlignment(Qt::AlignCenter);
    titleRow->addWidget(stepCounterLabel_, 0, Qt::AlignVCenter);
    root->addLayout(titleRow);

    // 3. Page-1 Inline Live Language Selector (hidden on Pages 2-5)
    page1LanguageRow_ = new QWidget(this);
    auto* langLayout = new QHBoxLayout(page1LanguageRow_);
    langLayout->setContentsMargins(0, 0, 0, 0);
    langLayout->setSpacing(8);

    languageLabel_ = new QLabel(page1LanguageRow_);
    languageCombo_ = new QComboBox(page1LanguageRow_);
    languageCombo_->addItem(QString(), static_cast<int>(core::LanguagePreference::Auto));
    languageCombo_->addItem(localization_.tr(core::TextKey::LanguageOptionEnglish),
                            static_cast<int>(core::LanguagePreference::English));
    languageCombo_->addItem(localization_.tr(core::TextKey::LanguageOptionChinese),
                            static_cast<int>(core::LanguagePreference::SimplifiedChinese));
    languageCombo_->setMinimumWidth(180);
    connect(languageCombo_, &QComboBox::activated, this, [this](int index) {
        if (languageCombo_ == nullptr || index < 0) {
            return;
        }
        const auto pref =
            static_cast<core::LanguagePreference>(languageCombo_->itemData(index).toInt());
        settings_.setUiLanguage(pref);
        localization_.applyLanguagePreference(pref);
    });
    langLayout->addWidget(languageLabel_);
    langLayout->addWidget(languageCombo_);
    langLayout->addStretch(1);
    root->addWidget(page1LanguageRow_);

    // 4. Dynamic Semantic-HTML Page Body
    bodyLabel_ = new QLabel(this);
    bodyLabel_->setWordWrap(true);
    bodyLabel_->setTextFormat(Qt::RichText);
    bodyLabel_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    bodyLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(bodyLabel_, 1);

    // 5. Clickable Step Indicator Dots
    auto* dots = new StepDotsWidget(kPageCount, this);
    stepDots_ = dots;
    connect(dots, &StepDotsWidget::stepClicked, this, &UserGuideDialog::setCurrentPage);
    root->addWidget(dots);

    auto* separator = new QFrame(this);
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Sunken);
    root->addWidget(separator);

    // 6. Footer Navigation Row
    auto* footerRow = new QHBoxLayout();
    footerRow->setContentsMargins(0, 0, 0, 0);
    footerRow->setSpacing(8);

    skipButton_ = new QPushButton(this);
    connect(skipButton_, &QPushButton::clicked, this, &QDialog::reject);
    footerRow->addWidget(skipButton_);
    footerRow->addStretch(1);

    prevButton_ = new QPushButton(this);
    connect(prevButton_, &QPushButton::clicked, this, [this]() {
        setCurrentPage(currentPage_ - 1);
    });
    footerRow->addWidget(prevButton_);

    nextButton_ = new QPushButton(this);
    connect(nextButton_, &QPushButton::clicked, this, [this]() {
        setCurrentPage(currentPage_ + 1);
    });
    footerRow->addWidget(nextButton_);

    tryCaptureButton_ = new QPushButton(this);
    connect(tryCaptureButton_, &QPushButton::clicked, this, [this]() {
        markOnboardingCompletedOnce();
        // Guarantee zero semi-transparent fade-out ghost on Windows 10/11:
        // disable DWM transitions AND exclude this HWND from capture BEFORE hiding/closing.
        if (windowHelper_ != nullptr) {
            const auto nativeId = static_cast<std::uintptr_t>(winId());
            if (nativeId != 0) {
                (void)windowHelper_->disableWindowTransitions(nativeId);
                (void)windowHelper_->setExcludedFromCapture(nativeId);
            }
        }
        // Synchronously hide the dialog & trigger Qt::WA_DeleteOnClose, then flush DWM
        // composition before scheduling capture so no closing fade frame can be captured.
        accept();
        if (isVisible()) {
            hide();
        }
        if (windowHelper_ != nullptr) {
            windowHelper_->flushDwmComposition();
        }
        emit tryCaptureNowRequested();
    });
    footerRow->addWidget(tryCaptureButton_);

    finishButton_ = new QPushButton(this);
    connect(finishButton_, &QPushButton::clicked, this, &QDialog::accept);
    footerRow->addWidget(finishButton_);

    root->addLayout(footerRow);

    connect(&localization_,
            &LocalizationManager::languageChanged,
            this,
            &UserGuideDialog::retranslateUi);
    connect(&hotkeyCoordinator_,
            &HotkeyCoordinator::activeHotkeysChanged,
            this,
            [this](const core::HotkeyBindingSet&) { refreshPageContent(); });

    retranslateUi();
    updateThemeStyles();
    setCurrentPage(0);
}

void UserGuideDialog::done(int r) {
    markOnboardingCompletedOnce();
    QDialog::done(r);
}

bool UserGuideDialog::event(QEvent* event) {
    if (event != nullptr) {
        const QEvent::Type type = event->type();
        if (type == QEvent::PaletteChange || type == QEvent::ApplicationPaletteChange) {
            updateThemeStyles();
            refreshPageContent();
            if (illustrationBanner_ != nullptr) {
                illustrationBanner_->update();
            }
            if (stepDots_ != nullptr) {
                stepDots_->update();
            }
        } else if (type == QEvent::WindowActivate) {
            // Pick up any shortcut or delay edits applied in SettingsDialog while guide stayed open.
            syncLanguageComboFromManager();
            refreshPageContent();
        }
    }
    return QDialog::event(event);
}

void UserGuideDialog::keyPressEvent(QKeyEvent* event) {
    if (event != nullptr) {
        const bool comboPopupVisible =
            (languageCombo_ != nullptr && languageCombo_->view() != nullptr &&
             languageCombo_->view()->isVisible());
        if (!comboPopupVisible) {
            if (event->key() == Qt::Key_Left) {
                setCurrentPage(currentPage_ - 1);
                event->accept();
                return;
            }
            if (event->key() == Qt::Key_Right) {
                setCurrentPage(currentPage_ + 1);
                event->accept();
                return;
            }
        }
    }
    QDialog::keyPressEvent(event);
}

void UserGuideDialog::setCurrentPage(int index) {
    currentPage_ = std::clamp(index, 0, kPageCount - 1);

    if (auto* banner = dynamic_cast<GuideIllustrationBanner*>(illustrationBanner_)) {
        banner->setPage(currentPage_);
    }
    if (auto* dots = dynamic_cast<StepDotsWidget*>(stepDots_)) {
        dots->setCurrentIndex(currentPage_);
    }

    const bool isFirst = (currentPage_ == 0);
    const bool isLast = (currentPage_ == kPageCount - 1);

    if (page1LanguageRow_ != nullptr) {
        page1LanguageRow_->setVisible(isFirst);
    }
    if (skipButton_ != nullptr) {
        skipButton_->setVisible(!isLast);
    }
    if (prevButton_ != nullptr) {
        prevButton_->setEnabled(!isFirst);
    }
    if (nextButton_ != nullptr) {
        nextButton_->setVisible(!isLast);
        nextButton_->setDefault(!isLast);
    }
    if (tryCaptureButton_ != nullptr) {
        tryCaptureButton_->setVisible(isLast);
    }
    if (finishButton_ != nullptr) {
        finishButton_->setVisible(isLast);
        finishButton_->setDefault(isLast);
    }

    refreshPageContent();
}

bool UserGuideDialog::isDarkTheme() const noexcept {
    return palette().color(QPalette::Window).lightness() < 128;
}

QString UserGuideDialog::formatEscapedShortcut(const QString& rawShortcut) const {
    const QString trimmed = rawShortcut.trimmed();
    const QString text = trimmed.isEmpty()
        ? localization_.tr(core::TextKey::HotkeyInputPlaceholder)
        : trimmed;
    return text.toHtmlEscaped();
}

QString UserGuideDialog::wrapThemedHtml(const QString& semanticBodyHtml) const {
    const bool dark = isDarkTheme();
    const QString bodyColor = dark ? QStringLiteral("#E2E8F0") : QStringLiteral("#1E293B");
    const QString codeBg = dark ? QStringLiteral("#334155") : QStringLiteral("#EEF2FF");
    const QString codeFg = dark ? QStringLiteral("#93C5FD") : QStringLiteral("#1D4ED8");

    // Theme-adaptive stylesheet lives strictly here (never in TranslationCatalog.cpp).
    return QStringLiteral(
               "<html><head><style>"
               "body { color: %1; font-size: 13px; line-height: 1.5; margin: 0; }"
               "ul { margin-top: 2px; margin-bottom: 0; margin-left: 16px; padding-left: 0; }"
               "li { margin-bottom: 8px; }"
               "code { font-family: 'Consolas', 'Segoe UI', monospace; font-weight: 600; "
               "background-color: %2; color: %3; padding: 1px 4px; }"
               "</style></head><body>%4</body></html>")
        .arg(bodyColor, codeBg, codeFg, semanticBodyHtml);
}

void UserGuideDialog::refreshPageContent() {
    if (stepCounterLabel_ != nullptr) {
        stepCounterLabel_->setText(localization_.tr(core::TextKey::GuideStepCounter)
                                       .arg(currentPage_ + 1)
                                       .arg(kPageCount));
    }

    QString title;
    QString bodyHtml;

    switch (currentPage_) {
    case 0: {
        title = localization_.tr(core::TextKey::GuidePage1Title);
        const QString captureKey = formatEscapedShortcut(settings_.captureHotkey());
        const QString delaySec = QString::number(settings_.captureDelaySeconds()).toHtmlEscaped();
        const QString delayedKey = formatEscapedShortcut(settings_.delayedCaptureHotkey());
        const QString histPrev = formatEscapedShortcut(settings_.historyPrevShortcut());
        const QString histNext = formatEscapedShortcut(settings_.historyNextShortcut());
        bodyHtml = localization_.tr(core::TextKey::GuidePage1BodyHtml)
                       .arg(captureKey, delaySec, delayedKey, histPrev, histNext);
        break;
    }
    case 1:
        title = localization_.tr(core::TextKey::GuidePage2Title);
        bodyHtml = localization_.tr(core::TextKey::GuidePage2BodyHtml);
        break;
    case 2: {
        title = localization_.tr(core::TextKey::GuidePage3Title);
        const QString pinKey = formatEscapedShortcut(settings_.pinClipboardHotkey());
        const QString toggleKey = formatEscapedShortcut(settings_.togglePinsHotkey());
        bodyHtml = localization_.tr(core::TextKey::GuidePage3BodyHtml).arg(pinKey, toggleKey);
        break;
    }
    case 3:
        title = localization_.tr(core::TextKey::GuidePage4Title);
        bodyHtml = localization_.tr(core::TextKey::GuidePage4BodyHtml);
        break;
    case 4:
    default:
        title = localization_.tr(core::TextKey::GuidePage5Title);
        bodyHtml = localization_.tr(core::TextKey::GuidePage5BodyHtml);
        break;
    }

    if (pageTitleLabel_ != nullptr) {
        pageTitleLabel_->setText(title);
    }
    if (bodyLabel_ != nullptr) {
        bodyLabel_->setText(wrapThemedHtml(bodyHtml));
    }
}

void UserGuideDialog::syncLanguageComboFromManager() {
    if (languageCombo_ == nullptr) {
        return;
    }
    const QSignalBlocker blocker(languageCombo_);
    const int idx = languageCombo_->findData(static_cast<int>(localization_.preference()));
    languageCombo_->setCurrentIndex(idx >= 0 ? idx : 0);
}

void UserGuideDialog::updateThemeStyles() {
    const bool dark = isDarkTheme();
    if (stepCounterLabel_ != nullptr) {
        stepCounterLabel_->setStyleSheet(
            dark ? QStringLiteral(
                       "QLabel { background-color: #1E293B; color: #94A3B8; "
                       "border: 1px solid #334155; border-radius: 10px; "
                       "padding: 2px 9px; font-size: 11px; font-weight: 600; }")
                 : QStringLiteral(
                       "QLabel { background-color: #F1F5F9; color: #475569; "
                       "border: 1px solid #CBD5E1; border-radius: 10px; "
                       "padding: 2px 9px; font-size: 11px; font-weight: 600; }"));
    }
}

void UserGuideDialog::retranslateUi() {
    setWindowTitle(localization_.tr(core::TextKey::GuideWindowTitle));

    if (languageLabel_ != nullptr) {
        languageLabel_->setText(localization_.tr(core::TextKey::GuideLanguageLabel));
    }
    if (languageCombo_ != nullptr) {
        const QSignalBlocker blocker(languageCombo_);
        languageCombo_->setItemText(0, localization_.tr(core::TextKey::LanguageOptionAuto));
        syncLanguageComboFromManager();
    }

    if (skipButton_ != nullptr) {
        skipButton_->setText(localization_.tr(core::TextKey::GuideButtonSkip));
    }
    if (prevButton_ != nullptr) {
        prevButton_->setText(localization_.tr(core::TextKey::GuideButtonPrevious));
    }
    if (nextButton_ != nullptr) {
        nextButton_->setText(localization_.tr(core::TextKey::GuideButtonNext));
    }
    if (tryCaptureButton_ != nullptr) {
        tryCaptureButton_->setText(localization_.tr(core::TextKey::GuideButtonTryCapture));
    }
    if (finishButton_ != nullptr) {
        finishButton_->setText(localization_.tr(core::TextKey::GuideButtonFinish));
    }

    refreshPageContent();
}

void UserGuideDialog::markOnboardingCompletedOnce() {
    if (!completionMarked_) {
        completionMarked_ = true;
        settings_.setOnboardingCompleted(true);
    }
}

} // namespace aidiediepaste::ui

#include "UserGuideDialog.moc"
