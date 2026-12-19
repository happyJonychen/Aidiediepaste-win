#include "ui/AnnotationStyleBar.h"

#include "core/capture/FloatingUiPlacement.h"
#include "ui/ActionTooltip.h"
#include "ui/CaptureToolbarTheme.h"
#include "ui/LocalizationManager.h"

#include <QAbstractButton>
#include <QEnterEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QMoveEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QPolygonF>
#include <QScreen>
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
constexpr int kPresetTriggerWidth = 46;
constexpr int kPopupRowHeight = 28;
constexpr int kPopupPadding = 4;
constexpr int kPopupMinWidth = 128;
constexpr int kPopupGap = 4;

constexpr std::array<core::ArrowLinePreset, 4> kArrowLinePresets = {{
    core::ArrowLinePreset::SolidArrow,
    core::ArrowLinePreset::DashedArrow,
    core::ArrowLinePreset::SolidLine,
    core::ArrowLinePreset::DashedLine,
}};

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
            border = toolbar_theme::checkedBorder();
            fg = toolbar_theme::checkedFg();
        } else if (isDown()) {
            bg = toolbar_theme::pressedBg();
            border = toolbar_theme::surfaceBorder();
        } else if (hovered_) {
            bg = toolbar_theme::hoverBg();
            border = toolbar_theme::surfaceBorder();
        } else {
            bg = QColor(0xF8, 0xFA, 0xFC);
            border = toolbar_theme::dividerColor();
        }

        const QRectF pillRect = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setBrush(bg);
        painter.setPen(QPen(border, 1.0));
        painter.drawRoundedRect(pillRect, 4.0, 4.0);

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
                rowBg = (pressedIndex_ == i) ? toolbar_theme::primaryPressedBg()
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
                painter.drawRoundedRect(rowRect, 4.0, 4.0);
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
        if (hoveredIndex_ != -1 || pressedIndex_ != -1) {
            hoveredIndex_ = -1;
            pressedIndex_ = -1;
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
            bg = isDown() ? toolbar_theme::primaryPressedBg() : toolbar_theme::checkedBg();
            border = toolbar_theme::checkedBorder();
            fg = toolbar_theme::checkedFg();
            weight = QFont::DemiBold;
        } else if (isDown()) {
            bg = toolbar_theme::pressedBg();
            border = toolbar_theme::surfaceBorder();
        } else if (hovered_) {
            bg = toolbar_theme::hoverBg();
            border = toolbar_theme::surfaceBorder();
        } else {
            bg = QColor(0xF8, 0xFA, 0xFC);
            border = toolbar_theme::dividerColor();
        }

        const QRectF pillRect = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setBrush(bg);
        painter.setPen(QPen(border, 1.0));
        painter.drawRoundedRect(pillRect, 4.0, 4.0);

        painter.setFont(toolbar_theme::uiFont(kStyleOptionFontPx, weight));
        painter.setPen(fg);
        painter.drawText(rect(), Qt::AlignCenter, label_);
    }

private:
    QString label_;
    bool active_ = false;
    bool hovered_ = false;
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
    root->setContentsMargins(8, 5, 8, 5);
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
        closePresetPopup();
        emit arrowLinePresetSelected(chosen);
    });
    presetPopup_->hide();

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

    // 2. Stroke thickness presets (Box / Arrow)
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
    root->addWidget(strokeGroup_);

    // 3. Font size presets (Text)
    fontGroup_ = makeTransparentGroup(this);
    auto* fontLayout = new QHBoxLayout(fontGroup_);
    fontLayout->setContentsMargins(0, 0, 0, 0);
    fontLayout->setSpacing(4);
    fontSectionLabel_ =
        new StyleSectionLabel(localization_.tr(core::TextKey::StyleSectionFont), fontGroup_);
    fontLayout->addWidget(fontSectionLabel_);

    const std::array<int, 4> kFonts = {14, 18, 24, 34};
    for (const int sz : kFonts) {
        auto* btn = new StyleOptionButton(QString::number(sz), fontGroup_);
        connect(btn, &QAbstractButton::clicked, this, [this, sz]() {
            selectedFontSize_ = sz;
            updateOptionStates();
            emit fontSizeSelected(sz);
        });
        const QString tip = localization_.tr(core::TextKey::StyleFontSizeTooltip).arg(sz);
        btn->setAccessibleName(tip);
        registerTooltipTarget(btn, tip);
        fontLayout->addWidget(btn);
        fontButtons_.push_back({sz, btn});
    }
    root->addWidget(fontGroup_);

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
    root->addWidget(mosaicBlockGroup_);

    // 6. Mosaic brush width presets (only in Brush mode)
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
    root->addWidget(mosaicBrushGroup_);

    connect(&localization_,
            &LocalizationManager::languageChanged,
            this,
            &AnnotationStyleBar::retranslateUi);

    updateSwatchStates();
    updateOptionStates();
    setActiveTool(core::AnnotationTool::None);
}

AnnotationStyleBar::~AnnotationStyleBar() {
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
    closePresetPopup();
    activeTool_ = tool;

    const bool isArrow = (tool == core::AnnotationTool::Arrow);
    const bool isBoxOrArrow =
        (tool == core::AnnotationTool::Box || tool == core::AnnotationTool::Arrow);
    const bool isText = (tool == core::AnnotationTool::Text);
    const bool isMosaic = (tool == core::AnnotationTool::Mosaic);

    arrowPresetGroup_->setVisible(isArrow);
    colorGroup_->setVisible(isBoxOrArrow || isText);
    strokeGroup_->setVisible(isBoxOrArrow);
    fontGroup_->setVisible(isText);
    mosaicShapeGroup_->setVisible(isMosaic);
    mosaicBlockGroup_->setVisible(isMosaic);
    mosaicBrushGroup_->setVisible(isMosaic && selectedMosaicShape_ == core::MosaicShape::Brush);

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

bool AnnotationStyleBar::isPresetPopupOpen() const noexcept {
    return presetPopup_ && presetPopup_->isVisible();
}

bool AnnotationStyleBar::isPresetPopupWidget(const QObject* obj) const noexcept {
    if (obj == nullptr) {
        return false;
    }
    if (obj == arrowPresetTrigger_) {
        return true;
    }
    if (!presetPopup_) {
        return false;
    }
    for (const QObject* cur = obj; cur != nullptr; cur = cur->parent()) {
        if (cur == presetPopup_.data()) {
            return true;
        }
    }
    return false;
}

void AnnotationStyleBar::closePresetPopup() {
    if (presetPopup_ && presetPopup_->isVisible()) {
        presetPopup_->hide();
    }
    if (auto* trigger = static_cast<ArrowPresetTriggerButton*>(arrowPresetTrigger_)) {
        trigger->setPopupOpen(false);
    }
}

void AnnotationStyleBar::togglePresetPopup() {
    if (isPresetPopupOpen()) {
        closePresetPopup();
    } else {
        openPresetPopup();
    }
}

void AnnotationStyleBar::openPresetPopup() {
    if (!presetPopup_ || arrowPresetTrigger_ == nullptr || !arrowPresetTrigger_->isVisible()) {
        return;
    }

    if (tooltip_) {
        tooltip_->dismissImmediately();
    }

    auto* popup = static_cast<ArrowPresetPopup*>(presetPopup_.data());
    popup->setSelectedPreset(selectedArrowLinePreset_);

    const QRect anchorGlobal(arrowPresetTrigger_->mapToGlobal(QPoint(0, 0)),
                             arrowPresetTrigger_->size());
    QScreen* targetScreen = lastTargetScreen_.data();
    if (targetScreen == nullptr) {
        targetScreen = screen();
    }
    if (targetScreen == nullptr) {
        targetScreen = QGuiApplication::screenAt(anchorGlobal.center());
    }
    if (targetScreen == nullptr) {
        targetScreen = QGuiApplication::primaryScreen();
    }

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

    if (auto* trigger = static_cast<ArrowPresetTriggerButton*>(arrowPresetTrigger_)) {
        trigger->setPopupOpen(true);
    }
}

void AnnotationStyleBar::setSelectedFontSize(int fontSizeLogicalPx) {
    selectedFontSize_ = fontSizeLogicalPx;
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

    for (const auto& entry : strokeButtons_) {
        setBtnActive(entry.button, entry.value == selectedStrokeWidth_);
    }
    for (const auto& entry : fontButtons_) {
        setBtnActive(entry.button, entry.value == selectedFontSize_);
    }
    for (const auto& entry : blockButtons_) {
        setBtnActive(entry.button, entry.value == selectedMosaicBlockSize_);
    }
    for (const auto& entry : brushButtons_) {
        setBtnActive(entry.button, entry.value == selectedMosaicBrushWidth_);
    }
    setBtnActive(brushModeBtn_, selectedMosaicShape_ == core::MosaicShape::Brush);
    setBtnActive(rectModeBtn_, selectedMosaicShape_ == core::MosaicShape::Rect);

    if (auto* trigger = static_cast<ArrowPresetTriggerButton*>(arrowPresetTrigger_)) {
        trigger->setPreset(selectedArrowLinePreset_);
        trigger->refreshAccessibleName();
        updateTooltipText(trigger, presetTooltipText(selectedArrowLinePreset_, localization_));
    }
    if (presetPopup_) {
        static_cast<ArrowPresetPopup*>(presetPopup_.data())
            ->setSelectedPreset(selectedArrowLinePreset_);
    }
}

void AnnotationStyleBar::retranslateUi() {
    closePresetPopup();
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
    for (const auto& entry : fontButtons_) {
        if (entry.button != nullptr) {
            const QString tip =
                localization_.tr(core::TextKey::StyleFontSizeTooltip).arg(entry.value);
            entry.button->setAccessibleName(tip);
            updateTooltipText(entry.button, tip);
        }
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

    updateOptionStates();
    if (presetPopup_) {
        presetPopup_->resize(presetPopup_->sizeHint());
        presetPopup_->update();
    }
    if (layout() != nullptr) {
        layout()->activate();
    }
    adjustSize();
}

void AnnotationStyleBar::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    toolbar_theme::paintRoundedSurface(painter, rect());
}

bool AnnotationStyleBar::event(QEvent* event) {
    if (event != nullptr && tooltip_) {
        switch (event->type()) {
        case QEvent::HoverMove: {
            if (isPresetPopupOpen()) {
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
                if (isPresetPopupOpen()) {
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
    closePresetPopup();
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    QWidget::hideEvent(event);
}

void AnnotationStyleBar::moveEvent(QMoveEvent* event) {
    closePresetPopup();
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    QWidget::moveEvent(event);
}

void AnnotationStyleBar::positionRelativeToActionBar(const QRect& actionBarGeometry,
                                                     const QRect& monitorLogicalBounds,
                                                     QScreen* targetScreen) {
    closePresetPopup();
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
