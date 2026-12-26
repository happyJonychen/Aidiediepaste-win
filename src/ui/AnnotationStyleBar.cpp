#include "ui/AnnotationStyleBar.h"

#include "core/capture/FloatingUiPlacement.h"
#include "ui/ActionTooltip.h"
#include "ui/CaptureToolbarTheme.h"
#include "ui/LocalizationManager.h"

#include <QAbstractButton>
#include <QEnterEvent>
#include <QEvent>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QMoveEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPen>
#include <QPolygonF>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QScreen>
#include <QStringList>
#include <QWindow>

#include <algorithm>
#include <array>
#include <functional>

namespace aidiediepaste::ui {
namespace {

constexpr int kStyleSectionFontPx = 11;
constexpr int kStyleOptionFontPx = 11;
constexpr int kSwatchWidgetSize = 20;
constexpr int kOptionHeight = 22;
constexpr int kReadoutPillWidth = 42;
constexpr int kPresetTriggerWidth = 46;
constexpr int kPopupRowHeight = 28;
constexpr int kFontPopupRowHeight = 24;
constexpr int kPopupPadding = 6;
constexpr int kPopupMinWidth = 128;
constexpr int kFormatPopupMinWidth = 136;
constexpr int kFontPopupWidth = 76;
constexpr int kFontDisplayWidth = 38;
constexpr int kFontChevronWidth = 20;
constexpr int kFormatTriggerWidth = 46;
constexpr int kPopupGap = 4;

constexpr std::array<int, 11> kFontSizePresets = {
    12, 14, 16, 18, 20, 24, 28, 36, 48, 64, 72,
};

constexpr std::array<core::ArrowLinePreset, 4> kArrowLinePresets = {{
    core::ArrowLinePreset::SolidArrow,
    core::ArrowLinePreset::DashedArrow,
    core::ArrowLinePreset::SolidLine,
    core::ArrowLinePreset::DashedLine,
}};

QString textFormatTooltipText(core::TextFormatStyle fmt, const LocalizationManager& loc) {
    if (!fmt.anyActive()) {
        return loc.tr(core::TextKey::StyleTextFormatTooltip);
    }
    QStringList activeNames;
    if (fmt.bold) {
        activeNames << loc.tr(core::TextKey::FormatBold);
    }
    if (fmt.italic) {
        activeNames << loc.tr(core::TextKey::FormatItalic);
    }
    if (fmt.underline) {
        activeNames << loc.tr(core::TextKey::FormatUnderline);
    }
    if (fmt.strikethrough) {
        activeNames << loc.tr(core::TextKey::FormatStrikethrough);
    }
    return loc.tr(core::TextKey::StyleTextFormatActiveTooltip)
        .arg(activeNames.join(loc.tr(core::TextKey::StyleListSeparator)));
}

void drawCheckmark(QPainter& painter, const QPointF& center, const QColor& color) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPen checkPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(checkPen);
    painter.setBrush(Qt::NoBrush);
    painter.drawLine(QPointF(center.x() - 4.0, center.y() + 0.2),
                     QPointF(center.x() - 1.2, center.y() + 3.0));
    painter.drawLine(QPointF(center.x() - 1.2, center.y() + 3.0),
                     QPointF(center.x() + 4.2, center.y() - 2.8));
    painter.restore();
}

void drawChevron(QPainter& painter, const QPointF& center, bool pointingUp, const QColor& color) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPen chevPen(color, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(chevPen);
    painter.setBrush(Qt::NoBrush);
    if (pointingUp) {
        painter.drawLine(QPointF(center.x() - 3.0, center.y() + 1.5),
                         QPointF(center.x(), center.y() - 1.5));
        painter.drawLine(QPointF(center.x(), center.y() - 1.5),
                         QPointF(center.x() + 3.0, center.y() + 1.5));
    } else {
        painter.drawLine(QPointF(center.x() - 3.0, center.y() - 1.5),
                         QPointF(center.x(), center.y() + 1.5));
        painter.drawLine(QPointF(center.x(), center.y() + 1.5),
                         QPointF(center.x() + 3.0, center.y() - 1.5));
    }
    painter.restore();
}

core::TextKey presetTextKey(core::ArrowLinePreset preset) noexcept {
    switch (preset) {
    case core::ArrowLinePreset::SolidArrow:
        return core::TextKey::PresetSolidArrow;
    case core::ArrowLinePreset::DashedArrow:
        return core::TextKey::PresetDashedArrow;
    case core::ArrowLinePreset::SolidLine:
        return core::TextKey::PresetSolidLine;
    case core::ArrowLinePreset::DashedLine:
        return core::TextKey::PresetDashedLine;
    }
    return core::TextKey::PresetSolidArrow;
}

QString presetDisplayQString(core::ArrowLinePreset preset, const LocalizationManager& loc) {
    return loc.tr(presetTextKey(preset));
}

QString presetTooltipText(core::ArrowLinePreset preset, const LocalizationManager& loc) {
    return loc.tr(core::TextKey::StyleLineStyleTooltip).arg(presetDisplayQString(preset, loc));
}

void drawPresetPreview(QPainter& painter,
                       const QRectF& rect,
                       core::ArrowLinePreset preset,
                       const QColor& color) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    const bool hasArrow = (core::headStyleForPreset(preset) == core::LineHeadStyle::Arrow);
    const bool isDashed = (core::strokeStyleForPreset(preset) == core::LineStrokeStyle::Dashed);

    const qreal midY = rect.center().y();
    const qreal x1 = rect.left() + 1.0;
    const qreal x2 = rect.right() - 1.0;
    const qreal stroke = 1.65;

    QPen pen(color,
             stroke,
             isDashed ? Qt::CustomDashLine : Qt::SolidLine,
             isDashed ? Qt::FlatCap : Qt::RoundCap,
             Qt::RoundJoin);
    if (isDashed) {
        pen.setDashPattern(hasArrow ? QList<qreal>{2.4, 1.8} : QList<qreal>{2.8, 2.0});
    }

    if (hasArrow) {
        const qreal headLen = 5.4;
        const qreal headHalfH = 3.2;
        const qreal neckX = x2 - headLen * 0.78;
        painter.setPen(pen);
        painter.drawLine(QPointF(x1, midY), QPointF(neckX, midY));

        QPolygonF head;
        head << QPointF(x2, midY)
             << QPointF(x2 - headLen, midY - headHalfH)
             << QPointF(neckX, midY)
             << QPointF(x2 - headLen, midY + headHalfH);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPolygon(head);
    } else {
        painter.setPen(pen);
        painter.drawLine(QPointF(x1, midY), QPointF(x2, midY));
    }

    painter.restore();
}

class ArrowPresetTriggerButton final : public QAbstractButton {
public:
    ArrowPresetTriggerButton(const LocalizationManager& localization, QWidget* parent = nullptr)
        : QAbstractButton(parent),
          localization_(localization) {
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
        setAutoFillBackground(false);
        setFixedSize(kPresetTriggerWidth, kOptionHeight);
        setAccessibleName(presetTooltipText(preset_, localization_));
    }

    void setPreset(core::ArrowLinePreset preset) {
        if (preset_ != preset) {
            preset_ = preset;
            setAccessibleName(presetTooltipText(preset_, localization_));
            update();
        }
    }

    void refreshAccessibleName() {
        setAccessibleName(presetTooltipText(preset_, localization_));
    }

    void setPopupOpen(bool open) {
        if (popupOpen_ != open) {
            popupOpen_ = open;
            update();
        }
    }

    [[nodiscard]] QSize sizeHint() const override {
        return {kPresetTriggerWidth, kOptionHeight};
    }

protected:
    void enterEvent(QEnterEvent* event) override {
        hovered_ = true;
        update();
        QAbstractButton::enterEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        hovered_ = false;
        update();
        QAbstractButton::leaveEvent(event);
    }

    void hideEvent(QHideEvent* event) override {
        hovered_ = false;
        QAbstractButton::hideEvent(event);
    }

    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        QColor bg;
        QColor border;
        QColor fg = toolbar_theme::iconDefault();

        if (popupOpen_) {
            bg = toolbar_theme::checkedBg();
            border = toolbar_theme::checkedBorderSoft();
            fg = toolbar_theme::checkedFg();
        } else if (isDown()) {
            bg = toolbar_theme::pressedBg();
            border = toolbar_theme::surfaceBorder();
            fg = toolbar_theme::iconHover();
        } else if (hovered_) {
            bg = toolbar_theme::hoverBg();
            border = toolbar_theme::surfaceBorder();
            fg = toolbar_theme::iconHover();
        } else {
            bg = toolbar_theme::subtleBg();
            border = toolbar_theme::dividerColor();
        }

        const QRectF pillRect = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setBrush(bg);
        painter.setPen(QPen(border, 1.0));
        painter.drawRoundedRect(pillRect, 6.0, 6.0);

        const QRectF previewRect(5.0, 3.0, 24.0, static_cast<qreal>(height()) - 6.0);
        drawPresetPreview(painter, previewRect, preset_, fg);

        // Compact vector chevron (down when closed, up when open)
        const qreal cx = static_cast<qreal>(width()) - 8.5;
        const qreal cy = static_cast<qreal>(height()) * 0.5;
        QPen chevPen(popupOpen_ ? toolbar_theme::checkedFg() : toolbar_theme::textMuted(),
                     1.35,
                     Qt::SolidLine,
                     Qt::RoundCap,
                     Qt::RoundJoin);
        painter.setPen(chevPen);
        painter.setBrush(Qt::NoBrush);
        if (popupOpen_) {
            painter.drawLine(QPointF(cx - 3.0, cy + 1.5), QPointF(cx, cy - 1.5));
            painter.drawLine(QPointF(cx, cy - 1.5), QPointF(cx + 3.0, cy + 1.5));
        } else {
            painter.drawLine(QPointF(cx - 3.0, cy - 1.5), QPointF(cx, cy + 1.5));
            painter.drawLine(QPointF(cx, cy + 1.5), QPointF(cx + 3.0, cy - 1.5));
        }
    }

private:
    const LocalizationManager& localization_;
    core::ArrowLinePreset preset_ = core::ArrowLinePreset::SolidArrow;
    bool popupOpen_ = false;
    bool hovered_ = false;
};

class ArrowPresetPopup final : public QWidget {
public:
    using SelectCallback = std::function<void(core::ArrowLinePreset)>;

    ArrowPresetPopup(const LocalizationManager& localization, SelectCallback onSelect)
        : QWidget(nullptr),
          localization_(localization),
          onSelect_(std::move(onSelect)) {
        setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                       Qt::WindowDoesNotAcceptFocus);
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_Hover, true);
        setAutoFillBackground(false);
        setFocusPolicy(Qt::NoFocus);
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        resize(sizeHint());
    }

    void setSelectedPreset(core::ArrowLinePreset preset) {
        if (selectedPreset_ != preset) {
            selectedPreset_ = preset;
            update();
        }
    }

    [[nodiscard]] QSize sizeHint() const override {
        const QFontMetrics fm(toolbar_theme::uiFont(12, QFont::DemiBold));
        int maxTextW = 0;
        for (const auto preset : kArrowLinePresets) {
            maxTextW = std::max(maxTextW,
                                fm.horizontalAdvance(presetDisplayQString(preset, localization_)));
        }
        const int w = std::max(kPopupMinWidth, kPopupPadding * 2 + 8 + 28 + 8 + maxTextW + 14);
        const int h = kPopupPadding * 2 + static_cast<int>(kArrowLinePresets.size()) * kPopupRowHeight;
        return {w, h};
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        toolbar_theme::paintRoundedSurface(painter, rect());
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);

        for (int i = 0; i < static_cast<int>(kArrowLinePresets.size()); ++i) {
            const core::ArrowLinePreset preset = kArrowLinePresets[static_cast<std::size_t>(i)];
            const bool isSelected = (preset == selectedPreset_);
            const bool isHovered = (i == hoveredIndex_);
            const QRectF rowRect = rowRectForIndex(i);

            QColor rowBg;
            QColor fg = toolbar_theme::textPrimary();
            QFont::Weight weight = QFont::Normal;
            if (isSelected) {
                rowBg = (pressedIndex_ == i) ? toolbar_theme::checkedPressedBg()
                                             : toolbar_theme::checkedBg();
                fg = toolbar_theme::checkedFg();
                weight = QFont::DemiBold;
            } else if (pressedIndex_ == i) {
                rowBg = toolbar_theme::pressedBg();
            } else if (isHovered) {
                rowBg = toolbar_theme::hoverBg();
            }

            if (rowBg.isValid()) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(rowBg);
                painter.drawRoundedRect(rowRect, 6.0, 6.0);
            }

            const QRectF previewRect(rowRect.left() + 8.0, rowRect.top() + 5.0, 28.0, rowRect.height() - 10.0);
            drawPresetPreview(painter, previewRect, preset, fg);

            const QRectF textRect(previewRect.right() + 8.0,
                                  rowRect.top(),
                                  rowRect.right() - (previewRect.right() + 14.0),
                                  rowRect.height());
            painter.setFont(toolbar_theme::uiFont(12, weight));
            painter.setPen(fg);
            painter.drawText(
                textRect, Qt::AlignVCenter | Qt::AlignLeft, presetDisplayQString(preset, localization_));
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        const int idx = rowIndexAt(event->position().toPoint());
        if (hoveredIndex_ != idx) {
            hoveredIndex_ = idx;
            update();
        }
        event->accept();
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            pressedIndex_ = rowIndexAt(event->position().toPoint());
            update();
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            const int releasedIdx = rowIndexAt(event->position().toPoint());
            const int pressed = pressedIndex_;
            pressedIndex_ = -1;
            update();
            if (releasedIdx >= 0 && releasedIdx == pressed &&
                releasedIdx < static_cast<int>(kArrowLinePresets.size())) {
                const core::ArrowLinePreset chosen =
                    kArrowLinePresets[static_cast<std::size_t>(releasedIdx)];
                if (onSelect_) {
                    onSelect_(chosen);
                }
            }
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        if (hoveredIndex_ != -1) {
            hoveredIndex_ = -1;
            update();
        }
        QWidget::leaveEvent(event);
    }

    void hideEvent(QHideEvent* event) override {
        hoveredIndex_ = -1;
        pressedIndex_ = -1;
        QWidget::hideEvent(event);
    }

private:
    [[nodiscard]] QRectF rowRectForIndex(int index) const {
        return QRectF(static_cast<qreal>(kPopupPadding),
                      static_cast<qreal>(kPopupPadding + index * kPopupRowHeight),
                      static_cast<qreal>(width() - kPopupPadding * 2),
                      static_cast<qreal>(kPopupRowHeight));
    }

    [[nodiscard]] int rowIndexAt(const QPoint& pos) const {
        for (int i = 0; i < static_cast<int>(kArrowLinePresets.size()); ++i) {
            if (rowRectForIndex(i).contains(QPointF(pos))) {
                return i;
            }
        }
        return -1;
    }

    const LocalizationManager& localization_;
    SelectCallback onSelect_;
    core::ArrowLinePreset selectedPreset_ = core::ArrowLinePreset::SolidArrow;
    int hoveredIndex_ = -1;
    int pressedIndex_ = -1;
};

class TextFormatTriggerButton final : public QAbstractButton {
public:
    TextFormatTriggerButton(const LocalizationManager& localization, QWidget* parent = nullptr)
        : QAbstractButton(parent),
          localization_(localization) {
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
        setAutoFillBackground(false);
        setFixedSize(kFormatTriggerWidth, kOptionHeight);
        refreshAccessibleName();
    }

    void setFormat(core::TextFormatStyle format) {
        if (format_ != format) {
            format_ = format;
            refreshAccessibleName();
            update();
        }
    }

    void refreshAccessibleName() {
        setAccessibleName(textFormatTooltipText(format_, localization_));
    }

    void setPopupOpen(bool open) {
        if (popupOpen_ != open) {
            popupOpen_ = open;
            update();
        }
    }

    [[nodiscard]] QSize sizeHint() const override {
        return {kFormatTriggerWidth, kOptionHeight};
    }

protected:
    void enterEvent(QEnterEvent* event) override {
        hovered_ = true;
        update();
        QAbstractButton::enterEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        hovered_ = false;
        update();
        QAbstractButton::leaveEvent(event);
    }

    void hideEvent(QHideEvent* event) override {
        hovered_ = false;
        QAbstractButton::hideEvent(event);
    }

    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);

        QColor bg;
        QColor border;
        QColor fg = toolbar_theme::textPrimary();
        const bool active = popupOpen_ || format_.anyActive();

        if (active) {
            bg = isDown() ? toolbar_theme::checkedPressedBg() : toolbar_theme::checkedBg();
            border = toolbar_theme::checkedBorderSoft();
            fg = toolbar_theme::checkedFg();
        } else if (isDown()) {
            bg = toolbar_theme::pressedBg();
            border = toolbar_theme::surfaceBorder();
        } else if (hovered_) {
            bg = toolbar_theme::hoverBg();
            border = toolbar_theme::surfaceBorder();
        } else {
            bg = toolbar_theme::subtleBg();
            border = toolbar_theme::dividerColor();
        }

        const QRectF pillRect = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setBrush(bg);
        painter.setPen(QPen(border, 1.0));
        painter.drawRoundedRect(pillRect, 6.0, 6.0);

        QFont previewFont =
            toolbar_theme::uiFont(12, format_.bold ? QFont::Bold : QFont::Medium);
        previewFont.setItalic(format_.italic);
        previewFont.setUnderline(format_.underline);
        previewFont.setStrikeOut(format_.strikethrough);
        painter.setFont(previewFont);
        painter.setPen(fg);
        painter.drawText(QRectF(4.0, 0.0, 26.0, static_cast<qreal>(height())),
                         Qt::AlignCenter,
                         QStringLiteral("Aa"));

        drawChevron(painter,
                    QPointF(static_cast<qreal>(width()) - 8.5, static_cast<qreal>(height()) * 0.5),
                    popupOpen_,
                    active ? toolbar_theme::checkedFg() : toolbar_theme::textMuted());
    }

private:
    const LocalizationManager& localization_;
    core::TextFormatStyle format_{};
    bool popupOpen_ = false;
    bool hovered_ = false;
};

class TextFormatPopup final : public QWidget {
public:
    using ToggleCallback = std::function<void(core::TextFormatStyle)>;

    TextFormatPopup(const LocalizationManager& localization, ToggleCallback onToggle)
        : QWidget(nullptr),
          localization_(localization),
          onToggle_(std::move(onToggle)) {
        setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                       Qt::WindowDoesNotAcceptFocus);
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_Hover, true);
        setAutoFillBackground(false);
        setFocusPolicy(Qt::NoFocus);
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        resize(sizeHint());
    }

    void setFormat(core::TextFormatStyle format) {
        if (format_ != format) {
            format_ = format;
            update();
        }
    }

    [[nodiscard]] QSize sizeHint() const override {
        const QFontMetrics fm(toolbar_theme::uiFont(12, QFont::Bold));
        const std::array<core::TextKey, 4> keys = {
            core::TextKey::FormatBold,
            core::TextKey::FormatItalic,
            core::TextKey::FormatUnderline,
            core::TextKey::FormatStrikethrough,
        };
        int maxTextW = 0;
        for (const auto key : keys) {
            maxTextW = std::max(maxTextW, fm.horizontalAdvance(localization_.tr(key)));
        }
        const int w = std::max(kFormatPopupMinWidth, kPopupPadding * 2 + 8 + 20 + 8 + maxTextW + 26);
        const int h = kPopupPadding * 2 + 4 * kPopupRowHeight;
        return {w, h};
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        toolbar_theme::paintRoundedSurface(painter, rect());
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);

        struct RowSpec {
            const char* glyph;
            core::TextKey labelKey;
            bool checked;
        };
        const std::array<RowSpec, 4> rows = {{
            {"B", core::TextKey::FormatBold, format_.bold},
            {"I", core::TextKey::FormatItalic, format_.italic},
            {"U", core::TextKey::FormatUnderline, format_.underline},
            {"S", core::TextKey::FormatStrikethrough, format_.strikethrough},
        }};

        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            const auto& row = rows[static_cast<std::size_t>(i)];
            const QRectF rowRect = rowRectForIndex(i);
            const bool isHovered = (i == hoveredIndex_);

            QColor rowBg;
            QColor fg = toolbar_theme::textPrimary();
            if (row.checked) {
                rowBg = (pressedIndex_ == i) ? toolbar_theme::checkedPressedBg()
                                             : toolbar_theme::checkedBg();
                fg = toolbar_theme::checkedFg();
            } else if (pressedIndex_ == i) {
                rowBg = toolbar_theme::pressedBg();
            } else if (isHovered) {
                rowBg = toolbar_theme::hoverBg();
            }

            if (rowBg.isValid()) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(rowBg);
                painter.drawRoundedRect(rowRect, 6.0, 6.0);
            }

            QFont rowFont = toolbar_theme::uiFont(12, i == 0 ? QFont::Bold : QFont::Normal);
            rowFont.setItalic(i == 1);
            rowFont.setUnderline(i == 2);
            rowFont.setStrikeOut(i == 3);

            const QRectF glyphRect(rowRect.left() + 6.0, rowRect.top(), 20.0, rowRect.height());
            painter.setFont(rowFont);
            painter.setPen(fg);
            painter.drawText(glyphRect, Qt::AlignCenter, QString::fromLatin1(row.glyph));

            const QRectF textRect(glyphRect.right() + 6.0,
                                  rowRect.top(),
                                  rowRect.right() - (glyphRect.right() + 26.0),
                                  rowRect.height());
            painter.drawText(
                textRect, Qt::AlignVCenter | Qt::AlignLeft, localization_.tr(row.labelKey));

            if (row.checked) {
                drawCheckmark(
                    painter, QPointF(rowRect.right() - 12.0, rowRect.center().y()), fg);
            }
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        const int idx = rowIndexAt(event->position().toPoint());
        if (hoveredIndex_ != idx) {
            hoveredIndex_ = idx;
            update();
        }
        event->accept();
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            pressedIndex_ = rowIndexAt(event->position().toPoint());
            update();
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            const int releasedIdx = rowIndexAt(event->position().toPoint());
            const int pressed = pressedIndex_;
            pressedIndex_ = -1;
            if (releasedIdx >= 0 && releasedIdx == pressed && releasedIdx < 4) {
                switch (releasedIdx) {
                case 0:
                    format_.bold = !format_.bold;
                    break;
                case 1:
                    format_.italic = !format_.italic;
                    break;
                case 2:
                    format_.underline = !format_.underline;
                    break;
                case 3:
                    format_.strikethrough = !format_.strikethrough;
                    break;
                default:
                    break;
                }
                update();
                if (onToggle_) {
                    onToggle_(format_);
                }
            } else {
                update();
            }
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        if (hoveredIndex_ != -1) {
            hoveredIndex_ = -1;
            update();
        }
        QWidget::leaveEvent(event);
    }

    void hideEvent(QHideEvent* event) override {
        hoveredIndex_ = -1;
        pressedIndex_ = -1;
        QWidget::hideEvent(event);
    }

private:
    [[nodiscard]] QRectF rowRectForIndex(int index) const {
        return QRectF(static_cast<qreal>(kPopupPadding),
                      static_cast<qreal>(kPopupPadding + index * kPopupRowHeight),
                      static_cast<qreal>(width() - kPopupPadding * 2),
                      static_cast<qreal>(kPopupRowHeight));
    }

    [[nodiscard]] int rowIndexAt(const QPoint& pos) const {
        for (int i = 0; i < 4; ++i) {
            if (rowRectForIndex(i).contains(QPointF(pos))) {
                return i;
            }
        }
        return -1;
    }

    const LocalizationManager& localization_;
    ToggleCallback onToggle_;
    core::TextFormatStyle format_{};
    int hoveredIndex_ = -1;
    int pressedIndex_ = -1;
};

class FontSizeDisplayButton final : public QAbstractButton {
public:
    explicit FontSizeDisplayButton(QWidget* parent = nullptr)
        : QAbstractButton(parent) {
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::IBeamCursor);
        setAttribute(Qt::WA_Hover, true);
        setAutoFillBackground(false);
        setFixedSize(kFontDisplayWidth, kOptionHeight);
    }

    void setFontSizeValue(int sizePx) {
        if (sizePx_ != sizePx) {
            sizePx_ = sizePx;
            update();
        }
    }

    void setEditingActive(bool editing) {
        if (editing_ != editing) {
            editing_ = editing;
            update();
        }
    }

    [[nodiscard]] QSize sizeHint() const override {
        return {kFontDisplayWidth, kOptionHeight};
    }

protected:
    void enterEvent(QEnterEvent* event) override {
        hovered_ = true;
        update();
        QAbstractButton::enterEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        hovered_ = false;
        update();
        QAbstractButton::leaveEvent(event);
    }

    void hideEvent(QHideEvent* event) override {
        hovered_ = false;
        QAbstractButton::hideEvent(event);
    }

    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);

        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, 0.0, -0.5);
        constexpr qreal rad = 6.0;
        QPainterPath path;
        path.moveTo(r.right(), r.top());
        path.lineTo(r.left() + rad, r.top());
        path.quadTo(r.left(), r.top(), r.left(), r.top() + rad);
        path.lineTo(r.left(), r.bottom() - rad);
        path.quadTo(r.left(), r.bottom(), r.left() + rad, r.bottom());
        path.lineTo(r.right(), r.bottom());
        path.closeSubpath();

        const QColor border = editing_
            ? toolbar_theme::checkedBorder()
            : (hovered_ ? toolbar_theme::surfaceBorder() : toolbar_theme::swatchBorderDefault());
        painter.fillPath(path, toolbar_theme::surfaceBg());
        painter.setPen(QPen(border, editing_ ? 1.4 : 1.0));
        painter.drawPath(path);

        painter.setFont(toolbar_theme::uiFont(kStyleOptionFontPx, QFont::DemiBold));
        painter.setPen(toolbar_theme::textPrimary());
        painter.drawText(rect(), Qt::AlignCenter, QString::number(sizePx_));
    }

private:
    int sizePx_ = core::kDefaultAnnotationFontSizePx;
    bool editing_ = false;
    bool hovered_ = false;
};

class FontSizeDropdownButton final : public QAbstractButton {
public:
    explicit FontSizeDropdownButton(QWidget* parent = nullptr)
        : QAbstractButton(parent) {
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
        setAutoFillBackground(false);
        setFixedSize(kFontChevronWidth, kOptionHeight);
    }

    void setPopupOpen(bool open) {
        if (popupOpen_ != open) {
            popupOpen_ = open;
            update();
        }
    }

    [[nodiscard]] QSize sizeHint() const override {
        return {kFontChevronWidth, kOptionHeight};
    }

protected:
    void enterEvent(QEnterEvent* event) override {
        hovered_ = true;
        update();
        QAbstractButton::enterEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        hovered_ = false;
        update();
        QAbstractButton::leaveEvent(event);
    }

    void hideEvent(QHideEvent* event) override {
        hovered_ = false;
        QAbstractButton::hideEvent(event);
    }

    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        constexpr qreal rad = 6.0;
        QPainterPath path;
        path.moveTo(r.left(), r.top());
        path.lineTo(r.right() - rad, r.top());
        path.quadTo(r.right(), r.top(), r.right(), r.top() + rad);
        path.lineTo(r.right(), r.bottom() - rad);
        path.quadTo(r.right(), r.bottom(), r.right() - rad, r.bottom());
        path.lineTo(r.left(), r.bottom());
        path.closeSubpath();

        QColor bg = toolbar_theme::subtleBg();
        QColor border = toolbar_theme::swatchBorderDefault();
        QColor chevColor = toolbar_theme::textMuted();
        if (popupOpen_) {
            bg = toolbar_theme::checkedBg();
            border = toolbar_theme::checkedBorderSoft();
            chevColor = toolbar_theme::checkedFg();
        } else if (isDown()) {
            bg = toolbar_theme::pressedBg();
            border = toolbar_theme::surfaceBorder();
        } else if (hovered_) {
            bg = toolbar_theme::hoverBg();
            border = toolbar_theme::surfaceBorder();
        }

        painter.fillPath(path, bg);
        painter.setPen(QPen(border, 1.0));
        painter.drawPath(path);

        drawChevron(painter,
                    QPointF(static_cast<qreal>(width()) * 0.5, static_cast<qreal>(height()) * 0.5),
                    popupOpen_,
                    chevColor);
    }

private:
    bool popupOpen_ = false;
    bool hovered_ = false;
};

class FontSizePresetPopup final : public QWidget {
public:
    using SelectCallback = std::function<void(int)>;

    explicit FontSizePresetPopup(SelectCallback onSelect)
        : QWidget(nullptr),
          onSelect_(std::move(onSelect)) {
        setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                       Qt::WindowDoesNotAcceptFocus);
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_Hover, true);
        setAutoFillBackground(false);
        setFocusPolicy(Qt::NoFocus);
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        resize(sizeHint());
    }

    void setSelectedSize(int sizePx) {
        if (selectedSize_ != sizePx) {
            selectedSize_ = sizePx;
            update();
        }
    }

    [[nodiscard]] QSize sizeHint() const override {
        const int h =
            kPopupPadding * 2 + static_cast<int>(kFontSizePresets.size()) * kFontPopupRowHeight;
        return {kFontPopupWidth, h};
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        toolbar_theme::paintRoundedSurface(painter, rect());
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);

        for (int i = 0; i < static_cast<int>(kFontSizePresets.size()); ++i) {
            const int preset = kFontSizePresets[static_cast<std::size_t>(i)];
            const bool isSelected = (preset == selectedSize_);
            const bool isHovered = (i == hoveredIndex_);
            const QRectF rowRect = rowRectForIndex(i);

            QColor rowBg;
            QColor fg = toolbar_theme::textPrimary();
            QFont::Weight weight = QFont::Normal;
            if (isSelected) {
                rowBg = (pressedIndex_ == i) ? toolbar_theme::checkedPressedBg()
                                             : toolbar_theme::checkedBg();
                fg = toolbar_theme::checkedFg();
                weight = QFont::DemiBold;
            } else if (pressedIndex_ == i) {
                rowBg = toolbar_theme::pressedBg();
            } else if (isHovered) {
                rowBg = toolbar_theme::hoverBg();
            }

            if (rowBg.isValid()) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(rowBg);
                painter.drawRoundedRect(rowRect, 6.0, 6.0);
            }

            const QRectF textRect(
                rowRect.left() + 10.0, rowRect.top(), rowRect.width() - 28.0, rowRect.height());
            painter.setFont(toolbar_theme::uiFont(12, weight));
            painter.setPen(fg);
            painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, QString::number(preset));

            if (isSelected) {
                drawCheckmark(
                    painter, QPointF(rowRect.right() - 11.0, rowRect.center().y()), fg);
            }
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        const int idx = rowIndexAt(event->position().toPoint());
        if (hoveredIndex_ != idx) {
            hoveredIndex_ = idx;
            update();
        }
        event->accept();
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            pressedIndex_ = rowIndexAt(event->position().toPoint());
            update();
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            const int releasedIdx = rowIndexAt(event->position().toPoint());
            const int pressed = pressedIndex_;
            pressedIndex_ = -1;
            update();
            if (releasedIdx >= 0 && releasedIdx == pressed &&
                releasedIdx < static_cast<int>(kFontSizePresets.size())) {
                const int chosen = kFontSizePresets[static_cast<std::size_t>(releasedIdx)];
                if (onSelect_) {
                    onSelect_(chosen);
                }
            }
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        if (hoveredIndex_ != -1) {
            hoveredIndex_ = -1;
            update();
        }
        QWidget::leaveEvent(event);
    }

    void hideEvent(QHideEvent* event) override {
        hoveredIndex_ = -1;
        pressedIndex_ = -1;
        QWidget::hideEvent(event);
    }

private:
    [[nodiscard]] QRectF rowRectForIndex(int index) const {
        return QRectF(static_cast<qreal>(kPopupPadding),
                      static_cast<qreal>(kPopupPadding + index * kFontPopupRowHeight),
                      static_cast<qreal>(width() - kPopupPadding * 2),
                      static_cast<qreal>(kFontPopupRowHeight));
    }

    [[nodiscard]] int rowIndexAt(const QPoint& pos) const {
        for (int i = 0; i < static_cast<int>(kFontSizePresets.size()); ++i) {
            if (rowRectForIndex(i).contains(QPointF(pos))) {
                return i;
            }
        }
        return -1;
    }

    SelectCallback onSelect_;
    int selectedSize_ = core::kDefaultAnnotationFontSizePx;
    int hoveredIndex_ = -1;
    int pressedIndex_ = -1;
};

// Focusable fixed-light top-level QLineEdit overlay opened strictly when the user clicks the
// Font Size display box, keeping AnnotationStyleBar WS_EX_NOACTIVATE (CJK IME safe).
class CustomFontSizeEditor final : public QLineEdit {
public:
    using CommitCallback = std::function<void(const QString&)>;
    using CancelCallback = std::function<void()>;

    CustomFontSizeEditor(CommitCallback onCommit, CancelCallback onCancel)
        : QLineEdit(nullptr),
          onCommit_(std::move(onCommit)),
          onCancel_(std::move(onCancel)) {
        setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
        setAlignment(Qt::AlignCenter);
        setFont(toolbar_theme::uiFont(kStyleOptionFontPx, QFont::DemiBold));
        setMaxLength(3);
        setValidator(new QRegularExpressionValidator(
            QRegularExpression(QStringLiteral("^[0-9]{0,3}$")), this));

        QPalette pal = palette();
        pal.setColor(QPalette::Base, toolbar_theme::surfaceBg());
        pal.setColor(QPalette::Window, toolbar_theme::surfaceBg());
        pal.setColor(QPalette::Text, toolbar_theme::textPrimary());
        pal.setColor(QPalette::Highlight, toolbar_theme::checkedBorder());
        pal.setColor(QPalette::HighlightedText, Qt::white);
        setPalette(pal);

        setStyleSheet(QStringLiteral(
            "QLineEdit { background-color: #FFFFFF; color: #252348; "
            "border: 1.5px solid #4C45B8; border-radius: 6px; padding: 0px 2px; "
            "selection-background-color: #4C45B8; selection-color: #FFFFFF; }"));
    }

    void commitAndClose() {
        // Safeguard 1: closing_ guard guarantees commit/cancel/focusOut never double-fire.
        if (closing_ || !isVisible()) {
            return;
        }
        closing_ = true;
        const QString raw = text();
        hide();
        closing_ = false;
        if (onCommit_) {
            onCommit_(raw);
        }
    }

    void cancelAndClose() {
        if (closing_ || !isVisible()) {
            return;
        }
        closing_ = true;
        hide();
        closing_ = false;
        if (onCancel_) {
            onCancel_();
        }
    }

    void closeSilently() {
        if (closing_ || !isVisible()) {
            return;
        }
        closing_ = true;
        hide();
        closing_ = false;
    }

protected:
    void keyPressEvent(QKeyEvent* event) override {
        const int key = event->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            event->accept();
            commitAndClose();
            return;
        }
        if (key == Qt::Key_Escape) {
            event->accept();
            cancelAndClose();
            return;
        }
        QLineEdit::keyPressEvent(event);
    }

    void focusOutEvent(QFocusEvent* event) override {
        QLineEdit::focusOutEvent(event);
        if (!closing_ && isVisible()) {
            commitAndClose();
        }
    }

private:
    CommitCallback onCommit_;
    CancelCallback onCancel_;
    bool closing_ = false;
};

class StyleSectionLabel final : public QWidget {
public:
    explicit StyleSectionLabel(const QString& text, QWidget* parent = nullptr)
        : QWidget(parent),
          text_(text) {
        setFocusPolicy(Qt::NoFocus);
        setAutoFillBackground(false);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
    }

    void setText(const QString& text) {
        if (text_ != text) {
            text_ = text;
            updateGeometry();
            update();
        }
    }

    [[nodiscard]] QSize sizeHint() const override {
        const QFontMetrics fm(toolbar_theme::uiFont(kStyleSectionFontPx, QFont::Medium));
        return {fm.horizontalAdvance(text_) + 2, std::max(kOptionHeight, fm.height() + 2)};
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::TextAntialiasing, true);
        painter.setFont(toolbar_theme::uiFont(kStyleSectionFontPx, QFont::Medium));
        painter.setPen(toolbar_theme::textMuted());
        painter.drawText(rect(), Qt::AlignVCenter | Qt::AlignLeft, text_);
    }

private:
    QString text_;
};

class StyleSwatchButton final : public QAbstractButton {
public:
    StyleSwatchButton(const QColor& color, const QString& accessibleName, QWidget* parent = nullptr)
        : QAbstractButton(parent),
          color_(color) {
        setAccessibleName(accessibleName);
        // Safeguard 4: never steal focus from InlineTextEditor or break CJK IME.
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
        setAutoFillBackground(false);
        setFixedSize(kSwatchWidgetSize, kSwatchWidgetSize);
    }

    void setSelected(bool selected) {
        if (selected_ != selected) {
            selected_ = selected;
            update();
        }
    }

    [[nodiscard]] QSize sizeHint() const override {
        return {kSwatchWidgetSize, kSwatchWidgetSize};
    }

protected:
    void enterEvent(QEnterEvent* event) override {
        hovered_ = true;
        update();
        QAbstractButton::enterEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        hovered_ = false;
        update();
        QAbstractButton::leaveEvent(event);
    }

    void hideEvent(QHideEvent* event) override {
        hovered_ = false;
        QAbstractButton::hideEvent(event);
    }

    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF full = QRectF(rect());
        if (hovered_ && !selected_) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(toolbar_theme::hoverBg());
            painter.drawEllipse(full.adjusted(0.5, 0.5, -0.5, -0.5));
        }

        // Crisp 14px color circle centered inside the 20x20 hit area.
        const QRectF circle = full.adjusted(3.0, 3.0, -3.0, -3.0);
        const QColor outline = toolbar_theme::isVeryLightColor(color_)
                                   ? toolbar_theme::swatchBorderLight()
                                   : toolbar_theme::swatchBorderDefault();
        painter.setBrush(color_);
        painter.setPen(QPen(outline, 1.0));
        painter.drawEllipse(circle);

        if (selected_) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(toolbar_theme::swatchSelectedRing(), 1.8));
            painter.drawEllipse(full.adjusted(1.2, 1.2, -1.2, -1.2));
        }
    }

private:
    QColor color_;
    bool selected_ = false;
    bool hovered_ = false;
};

class StyleOptionButton final : public QAbstractButton {
public:
    StyleOptionButton(const QString& label, QWidget* parent = nullptr)
        : QAbstractButton(parent),
          label_(label) {
        setAccessibleName(label);
        // Safeguard 4: never steal focus from InlineTextEditor or break CJK IME.
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
        setAutoFillBackground(false);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    void setActive(bool active) {
        if (active_ != active) {
            active_ = active;
            update();
        }
    }

    void setLabel(const QString& label) {
        if (label_ != label) {
            label_ = label;
            setAccessibleName(label_);
            updateGeometry();
            update();
        }
    }

    [[nodiscard]] QSize sizeHint() const override {
        const QFontMetrics fm(toolbar_theme::uiFont(kStyleOptionFontPx, QFont::DemiBold));
        const int w = std::max(24, fm.horizontalAdvance(label_) + 12);
        return {w, kOptionHeight};
    }

protected:
    void enterEvent(QEnterEvent* event) override {
        hovered_ = true;
        update();
        QAbstractButton::enterEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        hovered_ = false;
        update();
        QAbstractButton::leaveEvent(event);
    }

    void hideEvent(QHideEvent* event) override {
        hovered_ = false;
        QAbstractButton::hideEvent(event);
    }

    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);

        QColor bg;
        QColor border;
        QColor fg = toolbar_theme::textPrimary();
        QFont::Weight weight = QFont::Medium;

        if (active_) {
            bg = isDown() ? toolbar_theme::checkedPressedBg() : toolbar_theme::checkedBg();
            border = toolbar_theme::checkedBorderSoft();
            fg = toolbar_theme::checkedFg();
            weight = QFont::DemiBold;
        } else if (isDown()) {
            bg = toolbar_theme::pressedBg();
            border = toolbar_theme::surfaceBorder();
        } else if (hovered_) {
            bg = toolbar_theme::hoverBg();
            border = toolbar_theme::surfaceBorder();
        } else {
            bg = toolbar_theme::subtleBg();
            border = toolbar_theme::dividerColor();
        }

        const QRectF pillRect = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setBrush(bg);
        painter.setPen(QPen(border, 1.0));
        painter.drawRoundedRect(pillRect, 6.0, 6.0);

        painter.setFont(toolbar_theme::uiFont(kStyleOptionFontPx, weight));
        painter.setPen(fg);
        painter.drawText(rect(), Qt::AlignCenter, label_);
    }

private:
    QString label_;
    bool active_ = false;
    bool hovered_ = false;
};

// Compact fixed-width live "N px" readout pill beside preset buttons so wheel adjustments
// show exact values in real time without jittering AnnotationStyleBar width.
class StyleValueReadout final : public QWidget {
public:
    explicit StyleValueReadout(int initialValuePx, QWidget* parent = nullptr)
        : QWidget(parent),
          valuePx_(initialValuePx) {
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover, true);
        setAutoFillBackground(false);
        setFixedSize(kReadoutPillWidth, kOptionHeight);
    }

    void setValuePx(int valuePx, bool customNonPreset) {
        if (valuePx_ != valuePx || customNonPreset_ != customNonPreset) {
            valuePx_ = valuePx;
            customNonPreset_ = customNonPreset;
            update();
        }
    }

    [[nodiscard]] QSize sizeHint() const override {
        return {kReadoutPillWidth, kOptionHeight};
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);

        const QColor bg = customNonPreset_ ? toolbar_theme::checkedBg() : toolbar_theme::subtleBg();
        const QColor border = customNonPreset_ ? toolbar_theme::checkedBorderSoft()
                                               : toolbar_theme::dividerColor();
        const QColor fg = customNonPreset_ ? toolbar_theme::checkedFg() : toolbar_theme::textMuted();

        const QRectF pillRect = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setBrush(bg);
        painter.setPen(QPen(border, 1.0));
        painter.drawRoundedRect(pillRect, 6.0, 6.0);

        painter.setFont(toolbar_theme::uiFont(
            kStyleOptionFontPx, customNonPreset_ ? QFont::DemiBold : QFont::Medium));
        painter.setPen(fg);
        painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("%1 px").arg(valuePx_));
    }

private:
    int valuePx_ = 0;
    bool customNonPreset_ = false;
};

QWidget* makeTransparentGroup(QWidget* parent) {
    auto* group = new QWidget(parent);
    group->setAutoFillBackground(false);
    group->setFocusPolicy(Qt::NoFocus);
    return group;
}

} // namespace

AnnotationStyleBar::AnnotationStyleBar(LocalizationManager& localization,
                                       ActionTooltip* tooltip,
                                       QWidget* parent)
    : QWidget(parent),
      localization_(localization),
      tooltip_(tooltip) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                   Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_Hover, true);
    setAutoFillBackground(false);
    setFocusPolicy(Qt::NoFocus);

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(9, 6, 9, 7);
    root->setSpacing(10);

    // 0. Arrow / Line merged preset dropdown trigger (leftmost when Arrow tool is active)
    arrowPresetGroup_ = makeTransparentGroup(this);
    auto* presetLayout = new QHBoxLayout(arrowPresetGroup_);
    presetLayout->setContentsMargins(0, 0, 0, 0);
    presetLayout->setSpacing(4);

    auto* presetTrigger = new ArrowPresetTriggerButton(localization_, arrowPresetGroup_);
    arrowPresetTrigger_ = presetTrigger;
    connect(presetTrigger, &QAbstractButton::clicked, this, &AnnotationStyleBar::togglePresetPopup);
    registerTooltipTarget(presetTrigger, presetTooltipText(selectedArrowLinePreset_, localization_));
    presetLayout->addWidget(presetTrigger);
    root->addWidget(arrowPresetGroup_);

    presetPopup_ = new ArrowPresetPopup(localization_, [this](core::ArrowLinePreset chosen) {
        selectedArrowLinePreset_ = chosen;
        updateOptionStates();
        closeActivePopup();
        emit arrowLinePresetSelected(chosen);
    });
    presetPopup_->hide();
    registerManagedPopup(presetPopup_.data(), arrowPresetTrigger_);

    // 1. Preset color swatches (Box / Arrow / Text)
    colorGroup_ = makeTransparentGroup(this);
    auto* colorLayout = new QHBoxLayout(colorGroup_);
    colorLayout->setContentsMargins(0, 0, 0, 0);
    colorLayout->setSpacing(4);

    struct SwatchSpec {
        QColor color;
        core::TextKey nameKey;
    };
    const std::array<SwatchSpec, 7> kColors = {{
        {QColor(0xEF, 0x44, 0x44), core::TextKey::ColorRed},
        {QColor(0xF5, 0x9E, 0x0B), core::TextKey::ColorOrange},
        {QColor(0xEA, 0xB3, 0x08), core::TextKey::ColorYellow},
        {QColor(0x22, 0xC5, 0x5E), core::TextKey::ColorGreen},
        {QColor(0x3B, 0x82, 0xF6), core::TextKey::ColorBlue},
        {QColor(0xFF, 0xFF, 0xFF), core::TextKey::ColorWhite},
        {QColor(0x0F, 0x17, 0x2A), core::TextKey::ColorBlack},
    }};
    for (const auto& spec : kColors) {
        const QString name = localization_.tr(spec.nameKey);
        const QString tip = QStringLiteral("%1 (%2)").arg(name, spec.color.name().toUpper());
        auto* swatch = new StyleSwatchButton(spec.color, name, colorGroup_);
        connect(swatch, &QAbstractButton::clicked, this, [this, c = spec.color]() {
            selectedColor_ = c;
            updateSwatchStates();
            emit colorSelected(c);
        });
        registerTooltipTarget(swatch, tip);
        colorLayout->addWidget(swatch);
        colorSwatches_.push_back({spec.color, spec.nameKey, swatch});
    }
    root->addWidget(colorGroup_);

    // 2. Stroke thickness presets + live N px readout (Box / Arrow / Brush)
    strokeGroup_ = makeTransparentGroup(this);
    auto* strokeLayout = new QHBoxLayout(strokeGroup_);
    strokeLayout->setContentsMargins(0, 0, 0, 0);
    strokeLayout->setSpacing(4);
    sizeSectionLabel_ =
        new StyleSectionLabel(localization_.tr(core::TextKey::StyleSectionSize), strokeGroup_);
    strokeLayout->addWidget(sizeSectionLabel_);

    const std::array<std::pair<int, const char*>, 3> kStrokes = {
        std::pair{2, "S"},
        std::pair{4, "M"},
        std::pair{7, "L"},
    };
    for (const auto& [px, label] : kStrokes) {
        auto* btn = new StyleOptionButton(QString::fromLatin1(label), strokeGroup_);
        connect(btn, &QAbstractButton::clicked, this, [this, px]() {
            selectedStrokeWidth_ = px;
            updateOptionStates();
            emit strokeWidthSelected(px);
        });
        const QString tip = localization_.tr(core::TextKey::StyleStrokeWidthTooltip).arg(px);
        btn->setAccessibleName(tip);
        registerTooltipTarget(btn, tip);
        strokeLayout->addWidget(btn);
        strokeButtons_.push_back({px, btn});
    }
    strokeValueReadout_ = new StyleValueReadout(selectedStrokeWidth_, strokeGroup_);
    {
        const QString readoutTip =
            localization_.tr(core::TextKey::StyleStrokeWidthReadoutTooltip).arg(selectedStrokeWidth_);
        strokeValueReadout_->setAccessibleName(readoutTip);
        registerTooltipTarget(strokeValueReadout_, readoutTip);
    }
    strokeLayout->addWidget(strokeValueReadout_);
    root->addWidget(strokeGroup_);

    // 3. Text Format multi-toggle dropdown (Bold / Italic / Underline / Strikethrough)
    textFormatGroup_ = makeTransparentGroup(this);
    auto* formatLayout = new QHBoxLayout(textFormatGroup_);
    formatLayout->setContentsMargins(0, 0, 0, 0);
    formatLayout->setSpacing(4);

    auto* formatTrigger = new TextFormatTriggerButton(localization_, textFormatGroup_);
    textFormatTrigger_ = formatTrigger;
    connect(formatTrigger, &QAbstractButton::clicked, this, &AnnotationStyleBar::toggleTextFormatPopup);
    registerTooltipTarget(formatTrigger, textFormatTooltipText(selectedTextFormat_, localization_));
    formatLayout->addWidget(formatTrigger);
    root->addWidget(textFormatGroup_);

    textFormatPopup_ = new TextFormatPopup(localization_, [this](core::TextFormatStyle updated) {
        selectedTextFormat_ = updated;
        updateOptionStates();
        emit textFormatChanged(updated);
    });
    textFormatPopup_->hide();
    registerManagedPopup(textFormatPopup_.data(), textFormatTrigger_);

    // 4. Font Size split control: custom numeric input box + preset dropdown (Text)
    fontGroup_ = makeTransparentGroup(this);
    auto* fontLayout = new QHBoxLayout(fontGroup_);
    fontLayout->setContentsMargins(0, 0, 0, 0);
    fontLayout->setSpacing(4);
    fontSectionLabel_ =
        new StyleSectionLabel(localization_.tr(core::TextKey::StyleSectionFont), fontGroup_);
    fontLayout->addWidget(fontSectionLabel_);

    QWidget* fontCombo = makeTransparentGroup(fontGroup_);
    auto* fontComboLayout = new QHBoxLayout(fontCombo);
    fontComboLayout->setContentsMargins(0, 0, 0, 0);
    fontComboLayout->setSpacing(0);

    auto* sizeDisplay = new FontSizeDisplayButton(fontCombo);
    fontSizeDisplayBtn_ = sizeDisplay;
    connect(sizeDisplay,
            &QAbstractButton::clicked,
            this,
            &AnnotationStyleBar::openCustomFontSizeEditor);
    const QString sizeInputTip = localization_.tr(core::TextKey::StyleFontSizeInputTooltip)
                                     .arg(core::kMinAnnotationFontSizePx)
                                     .arg(core::kMaxAnnotationFontSizePx);
    sizeDisplay->setAccessibleName(sizeInputTip);
    registerTooltipTarget(sizeDisplay, sizeInputTip);
    fontComboLayout->addWidget(sizeDisplay);

    auto* sizeDrop = new FontSizeDropdownButton(fontCombo);
    fontSizeDropdownTrigger_ = sizeDrop;
    connect(sizeDrop, &QAbstractButton::clicked, this, &AnnotationStyleBar::toggleFontSizePopup);
    const QString sizePresetsTip = localization_.tr(core::TextKey::StyleFontSizePresetsTooltip);
    sizeDrop->setAccessibleName(sizePresetsTip);
    registerTooltipTarget(sizeDrop, sizePresetsTip);
    fontComboLayout->addWidget(sizeDrop);

    fontLayout->addWidget(fontCombo);
    root->addWidget(fontGroup_);

    fontSizePopup_ = new FontSizePresetPopup([this](int chosen) {
        selectedFontSize_ = core::clampAnnotationFontSize(chosen);
        updateOptionStates();
        closeActivePopup();
        emit fontSizeSelected(selectedFontSize_);
    });
    fontSizePopup_->hide();
    registerManagedPopup(fontSizePopup_.data(), fontSizeDropdownTrigger_);

    customFontSizeEditor_ = new CustomFontSizeEditor(
        [this](const QString& rawText) {
            if (auto* disp = static_cast<FontSizeDisplayButton*>(fontSizeDisplayBtn_)) {
                disp->setEditingActive(false);
            }
            if (const auto parsed = core::parseCustomFontSize(rawText.toStdString())) {
                selectedFontSize_ = *parsed;
                updateOptionStates();
                emit fontSizeSelected(selectedFontSize_);
            } else {
                updateOptionStates();
            }
            emit numericInputFinished();
        },
        [this]() {
            if (auto* disp = static_cast<FontSizeDisplayButton*>(fontSizeDisplayBtn_)) {
                disp->setEditingActive(false);
            }
            updateOptionStates();
            emit numericInputFinished();
        });
    customFontSizeEditor_->hide();

    // 4. Mosaic mode (Brush / Rect)
    mosaicShapeGroup_ = makeTransparentGroup(this);
    auto* shapeLayout = new QHBoxLayout(mosaicShapeGroup_);
    shapeLayout->setContentsMargins(0, 0, 0, 0);
    shapeLayout->setSpacing(4);

    brushModeBtn_ = new StyleOptionButton(
        localization_.tr(core::TextKey::StyleMosaicBrush), mosaicShapeGroup_);
    connect(brushModeBtn_, &QAbstractButton::clicked, this, [this]() {
        selectedMosaicShape_ = core::MosaicShape::Brush;
        mosaicBrushGroup_->setVisible(activeTool_ == core::AnnotationTool::Mosaic);
        updateOptionStates();
        adjustSize();
        emit mosaicShapeSelected(core::MosaicShape::Brush);
    });
    const QString brushTip = localization_.tr(core::TextKey::StyleMosaicBrushTooltip);
    brushModeBtn_->setAccessibleName(brushTip);
    registerTooltipTarget(brushModeBtn_, brushTip);
    shapeLayout->addWidget(brushModeBtn_);

    rectModeBtn_ = new StyleOptionButton(
        localization_.tr(core::TextKey::StyleMosaicRect), mosaicShapeGroup_);
    connect(rectModeBtn_, &QAbstractButton::clicked, this, [this]() {
        selectedMosaicShape_ = core::MosaicShape::Rect;
        mosaicBrushGroup_->setVisible(false);
        updateOptionStates();
        adjustSize();
        emit mosaicShapeSelected(core::MosaicShape::Rect);
    });
    const QString rectTip = localization_.tr(core::TextKey::StyleMosaicRectTooltip);
    rectModeBtn_->setAccessibleName(rectTip);
    registerTooltipTarget(rectModeBtn_, rectTip);
    shapeLayout->addWidget(rectModeBtn_);
    root->addWidget(mosaicShapeGroup_);

    // 5. Mosaic block size presets
    mosaicBlockGroup_ = makeTransparentGroup(this);
    auto* blockLayout = new QHBoxLayout(mosaicBlockGroup_);
    blockLayout->setContentsMargins(0, 0, 0, 0);
    blockLayout->setSpacing(4);
    blockSectionLabel_ =
        new StyleSectionLabel(localization_.tr(core::TextKey::StyleSectionBlock), mosaicBlockGroup_);
    blockLayout->addWidget(blockSectionLabel_);

    const std::array<int, 4> kBlocks = {8, 12, 18, 24};
    for (const int b : kBlocks) {
        auto* btn = new StyleOptionButton(QString::number(b), mosaicBlockGroup_);
        connect(btn, &QAbstractButton::clicked, this, [this, b]() {
            selectedMosaicBlockSize_ = b;
            updateOptionStates();
            emit mosaicBlockSizeSelected(b);
        });
        const QString tip = localization_.tr(core::TextKey::StyleBlockSizeTooltip).arg(b);
        btn->setAccessibleName(tip);
        registerTooltipTarget(btn, tip);
        blockLayout->addWidget(btn);
        blockButtons_.push_back({b, btn});
    }
    mosaicBlockValueReadout_ = new StyleValueReadout(selectedMosaicBlockSize_, mosaicBlockGroup_);
    {
        const QString readoutTip =
            localization_.tr(core::TextKey::StyleBlockSizeReadoutTooltip).arg(selectedMosaicBlockSize_);
        mosaicBlockValueReadout_->setAccessibleName(readoutTip);
        registerTooltipTarget(mosaicBlockValueReadout_, readoutTip);
    }
    blockLayout->addWidget(mosaicBlockValueReadout_);
    root->addWidget(mosaicBlockGroup_);

    // 6. Mosaic brush width presets + live N px readout (only in Brush mode)
    mosaicBrushGroup_ = makeTransparentGroup(this);
    auto* brushLayout = new QHBoxLayout(mosaicBrushGroup_);
    brushLayout->setContentsMargins(0, 0, 0, 0);
    brushLayout->setSpacing(4);
    brushWidthSectionLabel_ =
        new StyleSectionLabel(localization_.tr(core::TextKey::StyleSectionWidth), mosaicBrushGroup_);
    brushLayout->addWidget(brushWidthSectionLabel_);

    const std::array<std::pair<int, const char*>, 3> kBrushWidths = {
        std::pair{16, "S"},
        std::pair{28, "M"},
        std::pair{44, "L"},
    };
    for (const auto& [bw, label] : kBrushWidths) {
        auto* btn = new StyleOptionButton(QString::fromLatin1(label), mosaicBrushGroup_);
        connect(btn, &QAbstractButton::clicked, this, [this, bw]() {
            selectedMosaicBrushWidth_ = bw;
            updateOptionStates();
            emit mosaicBrushWidthSelected(bw);
        });
        const QString tip = localization_.tr(core::TextKey::StyleBrushWidthTooltip).arg(bw);
        btn->setAccessibleName(tip);
        registerTooltipTarget(btn, tip);
        brushLayout->addWidget(btn);
        brushButtons_.push_back({bw, btn});
    }
    mosaicBrushValueReadout_ = new StyleValueReadout(selectedMosaicBrushWidth_, mosaicBrushGroup_);
    {
        const QString readoutTip =
            localization_.tr(core::TextKey::StyleBrushWidthReadoutTooltip).arg(selectedMosaicBrushWidth_);
        mosaicBrushValueReadout_->setAccessibleName(readoutTip);
        registerTooltipTarget(mosaicBrushValueReadout_, readoutTip);
    }
    brushLayout->addWidget(mosaicBrushValueReadout_);
    root->addWidget(mosaicBrushGroup_);

    // 7. Eraser diameter presets (S / M / L = 12 / 20 / 36 logical px) + live N px readout
    eraserSizeGroup_ = makeTransparentGroup(this);
    auto* eraserLayout = new QHBoxLayout(eraserSizeGroup_);
    eraserLayout->setContentsMargins(0, 0, 0, 0);
    eraserLayout->setSpacing(4);
    eraserSizeSectionLabel_ = new StyleSectionLabel(
        localization_.tr(core::TextKey::StyleSectionEraserSize), eraserSizeGroup_);
    eraserLayout->addWidget(eraserSizeSectionLabel_);

    const std::array<std::pair<int, const char*>, 3> kEraserSizes = {
        std::pair{12, "S"},
        std::pair{20, "M"},
        std::pair{36, "L"},
    };
    for (const auto& [ew, label] : kEraserSizes) {
        auto* btn = new StyleOptionButton(QString::fromLatin1(label), eraserSizeGroup_);
        connect(btn, &QAbstractButton::clicked, this, [this, ew]() {
            selectedEraserWidth_ = ew;
            updateOptionStates();
            emit eraserWidthSelected(ew);
        });
        const QString tip = localization_.tr(core::TextKey::StyleEraserSizeTooltip).arg(ew);
        btn->setAccessibleName(tip);
        registerTooltipTarget(btn, tip);
        eraserLayout->addWidget(btn);
        eraserSizeButtons_.push_back({ew, btn});
    }
    eraserSizeValueReadout_ = new StyleValueReadout(selectedEraserWidth_, eraserSizeGroup_);
    {
        const QString readoutTip =
            localization_.tr(core::TextKey::StyleEraserSizeReadoutTooltip).arg(selectedEraserWidth_);
        eraserSizeValueReadout_->setAccessibleName(readoutTip);
        registerTooltipTarget(eraserSizeValueReadout_, readoutTip);
    }
    eraserLayout->addWidget(eraserSizeValueReadout_);
    root->addWidget(eraserSizeGroup_);

    connect(&localization_,
            &LocalizationManager::languageChanged,
            this,
            &AnnotationStyleBar::retranslateUi);

    updateSwatchStates();
    updateOptionStates();
    setActiveTool(core::AnnotationTool::None);
}

AnnotationStyleBar::~AnnotationStyleBar() {
    closeNumericInputSilently();
    if (customFontSizeEditor_) {
        delete customFontSizeEditor_;
        customFontSizeEditor_.clear();
    }
    if (fontSizePopup_) {
        fontSizePopup_->hide();
        delete fontSizePopup_;
        fontSizePopup_.clear();
    }
    if (textFormatPopup_) {
        textFormatPopup_->hide();
        delete textFormatPopup_;
        textFormatPopup_.clear();
    }
    if (presetPopup_) {
        presetPopup_->hide();
        delete presetPopup_;
        presetPopup_.clear();
    }
}

void AnnotationStyleBar::registerTooltipTarget(QWidget* widget, const QString& tooltipText) {
    if (widget == nullptr) {
        return;
    }
    widget->installEventFilter(this);
    tooltipBindings_.push_back({widget, tooltipText});
}

void AnnotationStyleBar::updateTooltipText(QWidget* widget, const QString& tooltipText) {
    for (auto& binding : tooltipBindings_) {
        if (binding.widget == widget) {
            binding.text = tooltipText;
            return;
        }
    }
}

void AnnotationStyleBar::registerManagedPopup(QWidget* popup, QAbstractButton* trigger) {
    if (popup == nullptr) {
        return;
    }
    managedPopups_.push_back(ManagedPopup{popup, trigger});
}

const AnnotationStyleBar::TooltipBinding* AnnotationStyleBar::tooltipTargetAtLocalPos(
    const QPoint& pos) const {
    for (const auto& binding : tooltipBindings_) {
        if (binding.widget != nullptr && binding.widget->isVisible()) {
            const QRect localRect(binding.widget->mapTo(this, QPoint(0, 0)),
                                  binding.widget->size());
            if (localRect.contains(pos)) {
                return &binding;
            }
        }
    }
    return nullptr;
}

const AnnotationStyleBar::TooltipBinding* AnnotationStyleBar::tooltipBindingFor(
    const QObject* obj) const {
    for (const auto& binding : tooltipBindings_) {
        if (binding.widget == obj) {
            return &binding;
        }
    }
    return nullptr;
}

void AnnotationStyleBar::setActiveTool(core::AnnotationTool tool) {
    closeActivePopup();
    closeNumericInputSilently();
    activeTool_ = tool;

    const bool isArrow = (tool == core::AnnotationTool::Arrow);
    const bool isStrokeTool = (tool == core::AnnotationTool::Box ||
                               tool == core::AnnotationTool::Arrow ||
                               tool == core::AnnotationTool::Brush);
    const bool isText = (tool == core::AnnotationTool::Text);
    const bool isMosaic = (tool == core::AnnotationTool::Mosaic);
    const bool isEraser = (tool == core::AnnotationTool::Eraser);

    arrowPresetGroup_->setVisible(isArrow);
    colorGroup_->setVisible(isStrokeTool || isText);
    strokeGroup_->setVisible(isStrokeTool);
    textFormatGroup_->setVisible(isText);
    fontGroup_->setVisible(isText);
    mosaicShapeGroup_->setVisible(isMosaic);
    mosaicBlockGroup_->setVisible(isMosaic);
    mosaicBrushGroup_->setVisible(isMosaic && selectedMosaicShape_ == core::MosaicShape::Brush);
    eraserSizeGroup_->setVisible(isEraser);

    updateSwatchStates();
    updateOptionStates();
    if (layout() != nullptr) {
        layout()->activate();
    }
    adjustSize();
}

void AnnotationStyleBar::setSelectedColor(const QColor& color) {
    selectedColor_ = color;
    updateSwatchStates();
}

void AnnotationStyleBar::setSelectedStrokeWidth(int widthLogicalPx) {
    selectedStrokeWidth_ = widthLogicalPx;
    updateOptionStates();
}

void AnnotationStyleBar::setSelectedArrowLinePreset(core::ArrowLinePreset preset) {
    selectedArrowLinePreset_ = preset;
    updateOptionStates();
}

void AnnotationStyleBar::setSelectedTextFormat(core::TextFormatStyle format) {
    selectedTextFormat_ = format;
    updateOptionStates();
}

bool AnnotationStyleBar::hasOpenPopup() const noexcept {
    for (const auto& entry : managedPopups_) {
        if (entry.popup && entry.popup->isVisible()) {
            return true;
        }
    }
    return false;
}

bool AnnotationStyleBar::isActivePopupSurface(const QObject* obj) const noexcept {
    if (obj == nullptr) {
        return false;
    }
    for (const auto& entry : managedPopups_) {
        if (!entry.popup || !entry.popup->isVisible()) {
            continue;
        }
        // Pass 1 (Qt 6 QWidgetWindow*): backing QWindow has parent() == nullptr, so match directly.
        if (entry.popup->windowHandle() != nullptr && obj == entry.popup->windowHandle()) {
            return true;
        }
        // Pass 2 (QWidget* or any child widget inside the popup).
        for (const QObject* cur = obj; cur != nullptr; cur = cur->parent()) {
            if (cur == entry.popup.data()) {
                return true;
            }
        }
    }
    return false;
}

bool AnnotationStyleBar::isActivePopupTrigger(const QObject* obj,
                                              const QEvent* event) const noexcept {
    if (obj == nullptr) {
        return false;
    }
    for (const auto& entry : managedPopups_) {
        if (!entry.popup || !entry.popup->isVisible() || !entry.trigger ||
            !entry.trigger->isVisible()) {
            continue;
        }
        // Pass 2 (QWidget* or descendant of the active trigger button).
        for (const QObject* cur = obj; cur != nullptr; cur = cur->parent()) {
            if (cur == entry.trigger.data()) {
                return true;
            }
        }
        // Pass 1 (style bar's backing QWidgetWindow*): match ONLY when the mouse press falls
        // inside the active trigger button so clicks on other style-bar buttons still dismiss
        // the popup and execute normally.
        if (windowHandle() != nullptr && obj == windowHandle() && event != nullptr) {
            const QEvent::Type t = event->type();
            if (t == QEvent::MouseButtonPress || t == QEvent::MouseButtonDblClick ||
                t == QEvent::MouseButtonRelease) {
                const auto* mouseEvent = static_cast<const QMouseEvent*>(event);
                const QPoint localPos = mouseEvent->position().toPoint();
                const QRect triggerRect(entry.trigger->mapTo(this, QPoint(0, 0)),
                                        entry.trigger->size());
                if (triggerRect.contains(localPos)) {
                    return true;
                }
            }
        }
    }
    return false;
}

void AnnotationStyleBar::closeActivePopup() {
    for (const auto& entry : managedPopups_) {
        if (entry.popup && entry.popup->isVisible()) {
            entry.popup->hide();
        }
    }
    if (auto* trigger = static_cast<ArrowPresetTriggerButton*>(arrowPresetTrigger_)) {
        trigger->setPopupOpen(false);
    }
    if (auto* trigger = static_cast<TextFormatTriggerButton*>(textFormatTrigger_)) {
        trigger->setPopupOpen(false);
    }
    if (auto* trigger = static_cast<FontSizeDropdownButton*>(fontSizeDropdownTrigger_)) {
        trigger->setPopupOpen(false);
    }
}

bool AnnotationStyleBar::isNumericInputOpen() const noexcept {
    return customFontSizeEditor_ && customFontSizeEditor_->isVisible();
}

bool AnnotationStyleBar::isNumericInputWidget(const QObject* obj) const noexcept {
    if (obj == nullptr || !customFontSizeEditor_ || !customFontSizeEditor_->isVisible()) {
        return false;
    }
    if (customFontSizeEditor_->windowHandle() != nullptr &&
        obj == customFontSizeEditor_->windowHandle()) {
        return true;
    }
    for (const QObject* cur = obj; cur != nullptr; cur = cur->parent()) {
        if (cur == customFontSizeEditor_.data()) {
            return true;
        }
    }
    return false;
}

void AnnotationStyleBar::commitNumericInput() {
    if (auto* editor = static_cast<CustomFontSizeEditor*>(customFontSizeEditor_.data())) {
        editor->commitAndClose();
    }
}

void AnnotationStyleBar::cancelNumericInput() {
    if (auto* editor = static_cast<CustomFontSizeEditor*>(customFontSizeEditor_.data())) {
        editor->cancelAndClose();
    }
}

void AnnotationStyleBar::closeNumericInputSilently() {
    if (auto* editor = static_cast<CustomFontSizeEditor*>(customFontSizeEditor_.data())) {
        editor->closeSilently();
    }
    if (auto* disp = static_cast<FontSizeDisplayButton*>(fontSizeDisplayBtn_)) {
        disp->setEditingActive(false);
    }
}

QScreen* AnnotationStyleBar::resolveTargetScreen(const QPoint& globalAnchorCenter) const {
    QScreen* targetScreen = lastTargetScreen_.data();
    if (targetScreen == nullptr) {
        targetScreen = screen();
    }
    if (targetScreen == nullptr) {
        targetScreen = QGuiApplication::screenAt(globalAnchorCenter);
    }
    if (targetScreen == nullptr) {
        targetScreen = QGuiApplication::primaryScreen();
    }
    return targetScreen;
}

void AnnotationStyleBar::positionPopupBelowTrigger(QWidget* popup, QAbstractButton* trigger) {
    if (popup == nullptr || trigger == nullptr) {
        return;
    }

    const QRect anchorGlobal(trigger->mapToGlobal(QPoint(0, 0)), trigger->size());
    QScreen* targetScreen = resolveTargetScreen(anchorGlobal.center());
    if (targetScreen != nullptr) {
        if (popup->windowHandle() == nullptr) {
            popup->createWinId();
        }
        if (QWindow* handle = popup->windowHandle()) {
            handle->setScreen(targetScreen);
        }
    }

    const QSize popupSize = popup->sizeHint();
    popup->resize(popupSize);

    const QRect monitorGeom = (targetScreen != nullptr)
                                  ? targetScreen->geometry()
                                  : (!lastMonitorLogicalBounds_.isEmpty()
                                         ? lastMonitorLogicalBounds_
                                         : QRect(0, 0, 1920, 1080));
    const core::LogicalRect anchorRect{
        anchorGlobal.x(), anchorGlobal.y(), anchorGlobal.width(), anchorGlobal.height()};
    const core::LogicalRect monitorRect{
        monitorGeom.x(), monitorGeom.y(), monitorGeom.width(), monitorGeom.height()};

    const core::LogicalPoint pos = core::computeDropdownPosition(
        anchorRect,
        popupSize.width(),
        popupSize.height(),
        monitorRect,
        kPopupGap,
        toolbar_theme::kScreenMargin);

    popup->move(pos.x, pos.y);
    popup->show();
    popup->raise();
    popup->update();
}

void AnnotationStyleBar::togglePresetPopup() {
    if (presetPopup_ && presetPopup_->isVisible()) {
        closeActivePopup();
    } else {
        openPresetPopup();
    }
}

void AnnotationStyleBar::openPresetPopup() {
    if (!presetPopup_ || arrowPresetTrigger_ == nullptr || !arrowPresetTrigger_->isVisible()) {
        return;
    }

    closeActivePopup();
    closeNumericInputSilently();
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }

    auto* popup = static_cast<ArrowPresetPopup*>(presetPopup_.data());
    popup->setSelectedPreset(selectedArrowLinePreset_);
    positionPopupBelowTrigger(popup, arrowPresetTrigger_);

    if (auto* trigger = static_cast<ArrowPresetTriggerButton*>(arrowPresetTrigger_)) {
        trigger->setPopupOpen(true);
    }
}

void AnnotationStyleBar::toggleTextFormatPopup() {
    if (textFormatPopup_ && textFormatPopup_->isVisible()) {
        closeActivePopup();
    } else {
        openTextFormatPopup();
    }
}

void AnnotationStyleBar::openTextFormatPopup() {
    if (!textFormatPopup_ || textFormatTrigger_ == nullptr || !textFormatTrigger_->isVisible()) {
        return;
    }

    closeActivePopup();
    closeNumericInputSilently();
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }

    auto* popup = static_cast<TextFormatPopup*>(textFormatPopup_.data());
    popup->setFormat(selectedTextFormat_);
    positionPopupBelowTrigger(popup, textFormatTrigger_);

    if (auto* trigger = static_cast<TextFormatTriggerButton*>(textFormatTrigger_)) {
        trigger->setPopupOpen(true);
    }
}

void AnnotationStyleBar::toggleFontSizePopup() {
    if (fontSizePopup_ && fontSizePopup_->isVisible()) {
        closeActivePopup();
    } else {
        openFontSizePopup();
    }
}

void AnnotationStyleBar::openFontSizePopup() {
    if (!fontSizePopup_ || fontSizeDropdownTrigger_ == nullptr ||
        !fontSizeDropdownTrigger_->isVisible()) {
        return;
    }

    closeActivePopup();
    closeNumericInputSilently();
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }

    auto* popup = static_cast<FontSizePresetPopup*>(fontSizePopup_.data());
    popup->setSelectedSize(selectedFontSize_);
    positionPopupBelowTrigger(popup, fontSizeDisplayBtn_ != nullptr ? fontSizeDisplayBtn_
                                                                    : fontSizeDropdownTrigger_);

    if (auto* trigger = static_cast<FontSizeDropdownButton*>(fontSizeDropdownTrigger_)) {
        trigger->setPopupOpen(true);
    }
}

void AnnotationStyleBar::openCustomFontSizeEditor() {
    if (!customFontSizeEditor_ || fontSizeDisplayBtn_ == nullptr ||
        !fontSizeDisplayBtn_->isVisible()) {
        return;
    }

    closeActivePopup();
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }

    auto* editor = static_cast<CustomFontSizeEditor*>(customFontSizeEditor_.data());
    const QRect anchorGlobal(fontSizeDisplayBtn_->mapToGlobal(QPoint(0, 0)),
                             fontSizeDisplayBtn_->size());
    QScreen* targetScreen = resolveTargetScreen(anchorGlobal.center());

    // Safeguard 1: bind native window handle to targetScreen before setGeometry()/show()
    // for pixel-exact alignment on mixed-DPI secondary monitors.
    if (targetScreen != nullptr) {
        if (editor->windowHandle() == nullptr) {
            editor->createWinId();
        }
        if (QWindow* handle = editor->windowHandle()) {
            handle->setScreen(targetScreen);
        }
    }

    if (auto* disp = static_cast<FontSizeDisplayButton*>(fontSizeDisplayBtn_)) {
        disp->setEditingActive(true);
    }
    editor->setGeometry(anchorGlobal);
    editor->setText(QString::number(selectedFontSize_));
    editor->selectAll();
    editor->show();
    editor->raise();
    editor->activateWindow();
    editor->setFocus(Qt::MouseFocusReason);
}

void AnnotationStyleBar::setSelectedFontSize(int fontSizeLogicalPx) {
    selectedFontSize_ = core::clampAnnotationFontSize(fontSizeLogicalPx);
    updateOptionStates();
}

void AnnotationStyleBar::setSelectedMosaicShape(core::MosaicShape shape) {
    selectedMosaicShape_ = shape;
    mosaicBrushGroup_->setVisible(activeTool_ == core::AnnotationTool::Mosaic &&
                                  selectedMosaicShape_ == core::MosaicShape::Brush);
    updateOptionStates();
    adjustSize();
}

void AnnotationStyleBar::setSelectedMosaicBlockSize(int blockSizePx) {
    selectedMosaicBlockSize_ = blockSizePx;
    updateOptionStates();
}

void AnnotationStyleBar::setSelectedMosaicBrushWidth(int brushWidthLogicalPx) {
    selectedMosaicBrushWidth_ = brushWidthLogicalPx;
    updateOptionStates();
}

void AnnotationStyleBar::setSelectedEraserWidth(int widthLogicalPx) {
    selectedEraserWidth_ = core::clampEraserDiameter(widthLogicalPx);
    updateOptionStates();
}

void AnnotationStyleBar::updateSwatchStates() {
    for (const auto& entry : colorSwatches_) {
        if (auto* btn = static_cast<StyleSwatchButton*>(entry.button)) {
            btn->setSelected(entry.color.rgb() == selectedColor_.rgb());
        }
    }
}

void AnnotationStyleBar::updateOptionStates() {
    const auto setBtnActive = [](QAbstractButton* raw, bool active) {
        if (auto* btn = static_cast<StyleOptionButton*>(raw)) {
            btn->setActive(active);
        }
    };

    bool strokeMatchesPreset = false;
    for (const auto& entry : strokeButtons_) {
        const bool match = (entry.value == selectedStrokeWidth_);
        setBtnActive(entry.button, match);
        strokeMatchesPreset = strokeMatchesPreset || match;
    }
    if (auto* readout = static_cast<StyleValueReadout*>(strokeValueReadout_)) {
        readout->setValuePx(selectedStrokeWidth_, !strokeMatchesPreset);
        const QString tip =
            localization_.tr(core::TextKey::StyleStrokeWidthReadoutTooltip).arg(selectedStrokeWidth_);
        readout->setAccessibleName(tip);
        updateTooltipText(readout, tip);
    }

    bool blockMatchesPreset = false;
    for (const auto& entry : blockButtons_) {
        const bool match = (entry.value == selectedMosaicBlockSize_);
        setBtnActive(entry.button, match);
        blockMatchesPreset = blockMatchesPreset || match;
    }
    if (auto* readout = static_cast<StyleValueReadout*>(mosaicBlockValueReadout_)) {
        readout->setValuePx(selectedMosaicBlockSize_, !blockMatchesPreset);
        const QString tip =
            localization_.tr(core::TextKey::StyleBlockSizeReadoutTooltip).arg(selectedMosaicBlockSize_);
        readout->setAccessibleName(tip);
        updateTooltipText(readout, tip);
    }

    bool brushMatchesPreset = false;
    for (const auto& entry : brushButtons_) {
        const bool match = (entry.value == selectedMosaicBrushWidth_);
        setBtnActive(entry.button, match);
        brushMatchesPreset = brushMatchesPreset || match;
    }
    if (auto* readout = static_cast<StyleValueReadout*>(mosaicBrushValueReadout_)) {
        readout->setValuePx(selectedMosaicBrushWidth_, !brushMatchesPreset);
        const QString tip =
            localization_.tr(core::TextKey::StyleBrushWidthReadoutTooltip).arg(selectedMosaicBrushWidth_);
        readout->setAccessibleName(tip);
        updateTooltipText(readout, tip);
    }
    setBtnActive(brushModeBtn_, selectedMosaicShape_ == core::MosaicShape::Brush);
    setBtnActive(rectModeBtn_, selectedMosaicShape_ == core::MosaicShape::Rect);

    bool eraserMatchesPreset = false;
    for (const auto& entry : eraserSizeButtons_) {
        const bool match = (entry.value == selectedEraserWidth_);
        setBtnActive(entry.button, match);
        eraserMatchesPreset = eraserMatchesPreset || match;
    }
    if (auto* readout = static_cast<StyleValueReadout*>(eraserSizeValueReadout_)) {
        readout->setValuePx(selectedEraserWidth_, !eraserMatchesPreset);
        const QString tip =
            localization_.tr(core::TextKey::StyleEraserSizeReadoutTooltip).arg(selectedEraserWidth_);
        readout->setAccessibleName(tip);
        updateTooltipText(readout, tip);
    }

    if (auto* trigger = static_cast<ArrowPresetTriggerButton*>(arrowPresetTrigger_)) {
        trigger->setPreset(selectedArrowLinePreset_);
        trigger->refreshAccessibleName();
        updateTooltipText(trigger, presetTooltipText(selectedArrowLinePreset_, localization_));
    }
    if (presetPopup_) {
        static_cast<ArrowPresetPopup*>(presetPopup_.data())
            ->setSelectedPreset(selectedArrowLinePreset_);
    }
    if (auto* trigger = static_cast<TextFormatTriggerButton*>(textFormatTrigger_)) {
        trigger->setFormat(selectedTextFormat_);
        trigger->refreshAccessibleName();
        updateTooltipText(trigger, textFormatTooltipText(selectedTextFormat_, localization_));
    }
    if (textFormatPopup_) {
        static_cast<TextFormatPopup*>(textFormatPopup_.data())->setFormat(selectedTextFormat_);
    }
    if (auto* disp = static_cast<FontSizeDisplayButton*>(fontSizeDisplayBtn_)) {
        disp->setFontSizeValue(selectedFontSize_);
    }
    if (fontSizePopup_) {
        static_cast<FontSizePresetPopup*>(fontSizePopup_.data())->setSelectedSize(selectedFontSize_);
    }
}

void AnnotationStyleBar::retranslateUi() {
    closeActivePopup();
    closeNumericInputSilently();
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }

    if (auto* lbl = static_cast<StyleSectionLabel*>(sizeSectionLabel_)) {
        lbl->setText(localization_.tr(core::TextKey::StyleSectionSize));
    }
    if (auto* lbl = static_cast<StyleSectionLabel*>(fontSectionLabel_)) {
        lbl->setText(localization_.tr(core::TextKey::StyleSectionFont));
    }
    if (auto* lbl = static_cast<StyleSectionLabel*>(blockSectionLabel_)) {
        lbl->setText(localization_.tr(core::TextKey::StyleSectionBlock));
    }
    if (auto* lbl = static_cast<StyleSectionLabel*>(brushWidthSectionLabel_)) {
        lbl->setText(localization_.tr(core::TextKey::StyleSectionWidth));
    }
    if (auto* lbl = static_cast<StyleSectionLabel*>(eraserSizeSectionLabel_)) {
        lbl->setText(localization_.tr(core::TextKey::StyleSectionEraserSize));
    }

    for (const auto& entry : colorSwatches_) {
        if (entry.button != nullptr) {
            const QString name = localization_.tr(entry.nameKey);
            const QString tip = QStringLiteral("%1 (%2)").arg(name, entry.color.name().toUpper());
            entry.button->setAccessibleName(name);
            updateTooltipText(entry.button, tip);
        }
    }
    for (const auto& entry : strokeButtons_) {
        if (entry.button != nullptr) {
            const QString tip =
                localization_.tr(core::TextKey::StyleStrokeWidthTooltip).arg(entry.value);
            entry.button->setAccessibleName(tip);
            updateTooltipText(entry.button, tip);
        }
    }
    if (fontSizeDisplayBtn_ != nullptr) {
        const QString tip = localization_.tr(core::TextKey::StyleFontSizeInputTooltip)
                                .arg(core::kMinAnnotationFontSizePx)
                                .arg(core::kMaxAnnotationFontSizePx);
        fontSizeDisplayBtn_->setAccessibleName(tip);
        updateTooltipText(fontSizeDisplayBtn_, tip);
    }
    if (fontSizeDropdownTrigger_ != nullptr) {
        const QString tip = localization_.tr(core::TextKey::StyleFontSizePresetsTooltip);
        fontSizeDropdownTrigger_->setAccessibleName(tip);
        updateTooltipText(fontSizeDropdownTrigger_, tip);
    }
    if (auto* btn = static_cast<StyleOptionButton*>(brushModeBtn_)) {
        btn->setLabel(localization_.tr(core::TextKey::StyleMosaicBrush));
        const QString tip = localization_.tr(core::TextKey::StyleMosaicBrushTooltip);
        btn->setAccessibleName(tip);
        updateTooltipText(btn, tip);
    }
    if (auto* btn = static_cast<StyleOptionButton*>(rectModeBtn_)) {
        btn->setLabel(localization_.tr(core::TextKey::StyleMosaicRect));
        const QString tip = localization_.tr(core::TextKey::StyleMosaicRectTooltip);
        btn->setAccessibleName(tip);
        updateTooltipText(btn, tip);
    }
    for (const auto& entry : blockButtons_) {
        if (entry.button != nullptr) {
            const QString tip =
                localization_.tr(core::TextKey::StyleBlockSizeTooltip).arg(entry.value);
            entry.button->setAccessibleName(tip);
            updateTooltipText(entry.button, tip);
        }
    }
    for (const auto& entry : brushButtons_) {
        if (entry.button != nullptr) {
            const QString tip =
                localization_.tr(core::TextKey::StyleBrushWidthTooltip).arg(entry.value);
            entry.button->setAccessibleName(tip);
            updateTooltipText(entry.button, tip);
        }
    }
    for (const auto& entry : eraserSizeButtons_) {
        if (entry.button != nullptr) {
            const QString tip =
                localization_.tr(core::TextKey::StyleEraserSizeTooltip).arg(entry.value);
            entry.button->setAccessibleName(tip);
            updateTooltipText(entry.button, tip);
        }
    }

    updateOptionStates();
    if (presetPopup_) {
        presetPopup_->resize(presetPopup_->sizeHint());
        presetPopup_->update();
    }
    if (textFormatPopup_) {
        textFormatPopup_->resize(textFormatPopup_->sizeHint());
        textFormatPopup_->update();
    }
    if (fontSizePopup_) {
        fontSizePopup_->resize(fontSizePopup_->sizeHint());
        fontSizePopup_->update();
    }
    if (layout() != nullptr) {
        layout()->activate();
    }
    adjustSize();
}

void AnnotationStyleBar::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    toolbar_theme::paintRoundedSurface(painter, rect(), toolbar_theme::kStyleBarRadius);
}

bool AnnotationStyleBar::event(QEvent* event) {
    if (event != nullptr && tooltip_) {
        switch (event->type()) {
        case QEvent::HoverMove: {
            if (hasOpenPopup() || isNumericInputOpen()) {
                tooltip_->dismissImmediately();
                break;
            }
            const auto* hoverEvent = static_cast<const QHoverEvent*>(event);
            const QPoint pos = hoverEvent->position().toPoint();
            if (const TooltipBinding* binding = tooltipTargetAtLocalPos(pos)) {
                tooltip_->requestForWidget(binding->widget, binding->text);
            } else {
                tooltip_->cancelPendingHover();
            }
            break;
        }
        case QEvent::HoverLeave:
        case QEvent::Leave:
            tooltip_->leaveHostBar();
            break;
        default:
            break;
        }
    }
    return QWidget::event(event);
}

bool AnnotationStyleBar::eventFilter(QObject* watched, QEvent* event) {
    if (event != nullptr && tooltip_) {
        if (const TooltipBinding* binding = tooltipBindingFor(watched)) {
            switch (event->type()) {
            case QEvent::Enter:
            case QEvent::HoverEnter:
            case QEvent::HoverMove:
                if (hasOpenPopup() || isNumericInputOpen()) {
                    tooltip_->dismissImmediately();
                } else {
                    tooltip_->requestForWidget(binding->widget, binding->text);
                }
                break;
            case QEvent::MouseButtonPress:
                tooltip_->dismissImmediately();
                break;
            default:
                break;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void AnnotationStyleBar::hideEvent(QHideEvent* event) {
    closeActivePopup();
    closeNumericInputSilently();
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    QWidget::hideEvent(event);
}

void AnnotationStyleBar::moveEvent(QMoveEvent* event) {
    closeActivePopup();
    closeNumericInputSilently();
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    QWidget::moveEvent(event);
}

void AnnotationStyleBar::positionRelativeToActionBar(const QRect& actionBarGeometry,
                                                     const QRect& monitorLogicalBounds,
                                                     QScreen* targetScreen) {
    closeActivePopup();
    closeNumericInputSilently();
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }

    lastTargetScreen_ = targetScreen;
    lastMonitorLogicalBounds_ = monitorLogicalBounds;

    if (targetScreen != nullptr) {
        if (windowHandle() == nullptr) {
            createWinId();
        }
        if (QWindow* handle = windowHandle()) {
            handle->setScreen(targetScreen);
        }
    }

    // Activate layout and adjustSize() before clamping so Box <-> Arrow width deltas clamp cleanly.
    if (layout() != nullptr) {
        layout()->activate();
    }
    adjustSize();
    const QSize barSize = sizeHint();

    int x = actionBarGeometry.left();
    int y = actionBarGeometry.bottom() + toolbar_theme::kSubBarGap + 1;

    // Flip above CaptureActionBar if bottom overflows monitor bounds.
    if (y + barSize.height() > monitorLogicalBounds.bottom() - toolbar_theme::kScreenMargin) {
        y = actionBarGeometry.top() - barSize.height() - toolbar_theme::kSubBarGap;
    }

    const int minX = monitorLogicalBounds.left() + toolbar_theme::kScreenMargin;
    const int maxX = std::max(
        minX, monitorLogicalBounds.right() - barSize.width() - toolbar_theme::kScreenMargin + 1);
    const int minY = monitorLogicalBounds.top() + toolbar_theme::kScreenMargin;
    const int maxY = std::max(
        minY, monitorLogicalBounds.bottom() - barSize.height() - toolbar_theme::kScreenMargin + 1);

    x = std::clamp(x, minX, maxX);
    y = std::clamp(y, minY, maxY);

    move(x, y);
}

} // namespace aidiediepaste::ui
