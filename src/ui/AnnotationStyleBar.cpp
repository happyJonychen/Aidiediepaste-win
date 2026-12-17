#include "ui/AnnotationStyleBar.h"

#include "ui/ActionTooltip.h"
#include "ui/CaptureToolbarTheme.h"

#include <QAbstractButton>
#include <QEnterEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QHoverEvent>
#include <QMoveEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QScreen>
#include <QWindow>

#include <algorithm>
#include <array>

namespace aidiediepaste::ui {
namespace {

constexpr int kStyleSectionFontPx = 11;
constexpr int kStyleOptionFontPx = 11;
constexpr int kSwatchWidgetSize = 20;
constexpr int kOptionHeight = 22;

class StyleSectionLabel final : public QWidget {
public:
    explicit StyleSectionLabel(const QString& text, QWidget* parent = nullptr)
        : QWidget(parent),
          text_(text) {
        setFocusPolicy(Qt::NoFocus);
        setAutoFillBackground(false);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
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

AnnotationStyleBar::AnnotationStyleBar(ActionTooltip* tooltip, QWidget* parent)
    : QWidget(parent),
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

    // 1. Preset color swatches (Box / Arrow / Text)
    colorGroup_ = makeTransparentGroup(this);
    auto* colorLayout = new QHBoxLayout(colorGroup_);
    colorLayout->setContentsMargins(0, 0, 0, 0);
    colorLayout->setSpacing(4);

    struct SwatchSpec {
        QColor color;
        const char* nameZh;
    };
    const std::array<SwatchSpec, 7> kColors = {{
        {QColor(0xEF, 0x44, 0x44), "红色"},
        {QColor(0xF5, 0x9E, 0x0B), "橙色"},
        {QColor(0xEA, 0xB3, 0x08), "黄色"},
        {QColor(0x22, 0xC5, 0x5E), "绿色"},
        {QColor(0x3B, 0x82, 0xF6), "蓝色"},
        {QColor(0xFF, 0xFF, 0xFF), "白色"},
        {QColor(0x0F, 0x17, 0x2A), "黑色"},
    }};
    for (const auto& spec : kColors) {
        const QString name = QString::fromUtf8(spec.nameZh);
        const QString tip = QStringLiteral("%1 (%2)").arg(name, spec.color.name().toUpper());
        auto* swatch = new StyleSwatchButton(spec.color, name, colorGroup_);
        connect(swatch, &QAbstractButton::clicked, this, [this, c = spec.color]() {
            selectedColor_ = c;
            updateSwatchStates();
            emit colorSelected(c);
        });
        registerTooltipTarget(swatch, tip);
        colorLayout->addWidget(swatch);
        colorSwatches_.push_back({spec.color, swatch});
    }
    root->addWidget(colorGroup_);

    // 2. Stroke thickness presets (Box / Arrow)
    strokeGroup_ = makeTransparentGroup(this);
    auto* strokeLayout = new QHBoxLayout(strokeGroup_);
    strokeLayout->setContentsMargins(0, 0, 0, 0);
    strokeLayout->setSpacing(4);
    strokeLayout->addWidget(new StyleSectionLabel(QStringLiteral("Size"), strokeGroup_));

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
        registerTooltipTarget(btn, QStringLiteral("线宽 %1 px").arg(px));
        strokeLayout->addWidget(btn);
        strokeButtons_.push_back({px, btn});
    }
    root->addWidget(strokeGroup_);

    // 3. Font size presets (Text)
    fontGroup_ = makeTransparentGroup(this);
    auto* fontLayout = new QHBoxLayout(fontGroup_);
    fontLayout->setContentsMargins(0, 0, 0, 0);
    fontLayout->setSpacing(4);
    fontLayout->addWidget(new StyleSectionLabel(QStringLiteral("Font"), fontGroup_));

    const std::array<int, 4> kFonts = {14, 18, 24, 34};
    for (const int sz : kFonts) {
        auto* btn = new StyleOptionButton(QString::number(sz), fontGroup_);
        connect(btn, &QAbstractButton::clicked, this, [this, sz]() {
            selectedFontSize_ = sz;
            updateOptionStates();
            emit fontSizeSelected(sz);
        });
        registerTooltipTarget(btn, QStringLiteral("字号 %1 px").arg(sz));
        fontLayout->addWidget(btn);
        fontButtons_.push_back({sz, btn});
    }
    root->addWidget(fontGroup_);

    // 4. Mosaic mode (Brush / Rect)
    mosaicShapeGroup_ = makeTransparentGroup(this);
    auto* shapeLayout = new QHBoxLayout(mosaicShapeGroup_);
    shapeLayout->setContentsMargins(0, 0, 0, 0);
    shapeLayout->setSpacing(4);

    brushModeBtn_ = new StyleOptionButton(QStringLiteral("Brush"), mosaicShapeGroup_);
    connect(brushModeBtn_, &QAbstractButton::clicked, this, [this]() {
        selectedMosaicShape_ = core::MosaicShape::Brush;
        mosaicBrushGroup_->setVisible(activeTool_ == core::AnnotationTool::Mosaic);
        updateOptionStates();
        adjustSize();
        emit mosaicShapeSelected(core::MosaicShape::Brush);
    });
    registerTooltipTarget(brushModeBtn_, QStringLiteral("马赛克画笔"));
    shapeLayout->addWidget(brushModeBtn_);

    rectModeBtn_ = new StyleOptionButton(QStringLiteral("Rect"), mosaicShapeGroup_);
    connect(rectModeBtn_, &QAbstractButton::clicked, this, [this]() {
        selectedMosaicShape_ = core::MosaicShape::Rect;
        mosaicBrushGroup_->setVisible(false);
        updateOptionStates();
        adjustSize();
        emit mosaicShapeSelected(core::MosaicShape::Rect);
    });
    registerTooltipTarget(rectModeBtn_, QStringLiteral("矩形马赛克"));
    shapeLayout->addWidget(rectModeBtn_);
    root->addWidget(mosaicShapeGroup_);

    // 5. Mosaic block size presets
    mosaicBlockGroup_ = makeTransparentGroup(this);
    auto* blockLayout = new QHBoxLayout(mosaicBlockGroup_);
    blockLayout->setContentsMargins(0, 0, 0, 0);
    blockLayout->setSpacing(4);
    blockLayout->addWidget(new StyleSectionLabel(QStringLiteral("Block"), mosaicBlockGroup_));

    const std::array<int, 4> kBlocks = {8, 12, 18, 24};
    for (const int b : kBlocks) {
        auto* btn = new StyleOptionButton(QString::number(b), mosaicBlockGroup_);
        connect(btn, &QAbstractButton::clicked, this, [this, b]() {
            selectedMosaicBlockSize_ = b;
            updateOptionStates();
            emit mosaicBlockSizeSelected(b);
        });
        registerTooltipTarget(btn, QStringLiteral("像素块大小 %1 px").arg(b));
        blockLayout->addWidget(btn);
        blockButtons_.push_back({b, btn});
    }
    root->addWidget(mosaicBlockGroup_);

    // 6. Mosaic brush width presets (only in Brush mode)
    mosaicBrushGroup_ = makeTransparentGroup(this);
    auto* brushLayout = new QHBoxLayout(mosaicBrushGroup_);
    brushLayout->setContentsMargins(0, 0, 0, 0);
    brushLayout->setSpacing(4);
    brushLayout->addWidget(new StyleSectionLabel(QStringLiteral("Width"), mosaicBrushGroup_));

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
        registerTooltipTarget(btn, QStringLiteral("画笔粗细 %1 px").arg(bw));
        brushLayout->addWidget(btn);
        brushButtons_.push_back({bw, btn});
    }
    root->addWidget(mosaicBrushGroup_);

    updateSwatchStates();
    updateOptionStates();
    setActiveTool(core::AnnotationTool::None);
}

void AnnotationStyleBar::registerTooltipTarget(QWidget* widget, const QString& tooltipText) {
    if (widget == nullptr) {
        return;
    }
    widget->installEventFilter(this);
    tooltipBindings_.push_back({widget, tooltipText});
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
    activeTool_ = tool;

    const bool isBoxOrArrow =
        (tool == core::AnnotationTool::Box || tool == core::AnnotationTool::Arrow);
    const bool isText = (tool == core::AnnotationTool::Text);
    const bool isMosaic = (tool == core::AnnotationTool::Mosaic);

    colorGroup_->setVisible(isBoxOrArrow || isText);
    strokeGroup_->setVisible(isBoxOrArrow);
    fontGroup_->setVisible(isText);
    mosaicShapeGroup_->setVisible(isMosaic);
    mosaicBlockGroup_->setVisible(isMosaic);
    mosaicBrushGroup_->setVisible(isMosaic && selectedMosaicShape_ == core::MosaicShape::Brush);

    updateSwatchStates();
    updateOptionStates();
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
}

void AnnotationStyleBar::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    toolbar_theme::paintRoundedSurface(painter, rect());
}

bool AnnotationStyleBar::event(QEvent* event) {
    if (event != nullptr && tooltip_) {
        switch (event->type()) {
        case QEvent::HoverMove: {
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
                tooltip_->requestForWidget(binding->widget, binding->text);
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
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    QWidget::hideEvent(event);
}

void AnnotationStyleBar::moveEvent(QMoveEvent* event) {
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    QWidget::moveEvent(event);
}

void AnnotationStyleBar::positionRelativeToActionBar(const QRect& actionBarGeometry,
                                                     const QRect& monitorLogicalBounds,
                                                     QScreen* targetScreen) {
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }

    if (targetScreen != nullptr) {
        if (windowHandle() == nullptr) {
            createWinId();
        }
        if (QWindow* handle = windowHandle()) {
            handle->setScreen(targetScreen);
        }
    }

    // Safeguard 5: always adjustSize() before clamping after tool/mode layout changes.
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
