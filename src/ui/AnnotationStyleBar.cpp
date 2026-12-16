#include "ui/AnnotationStyleBar.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QWindow>

#include <algorithm>
#include <array>

namespace aidiediepaste::ui {
namespace {

constexpr int kSubBarGap = 6;
constexpr int kScreenMargin = 6;

QLabel* makeSectionLabel(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setStyleSheet(QStringLiteral(
        "QLabel { color: #94A3B8; font-size: 11px; border: none; background: transparent; }"));
    return label;
}

QPushButton* makeOptionButton(const QString& text, const QString& tooltip, QWidget* parent) {
    auto* btn = new QPushButton(text, parent);
    btn->setToolTip(tooltip);
    btn->setFocusPolicy(Qt::NoFocus);
    btn->setCursor(Qt::PointingHandCursor);
    return btn;
}

} // namespace

AnnotationStyleBar::AnnotationStyleBar(QWidget* parent)
    : QWidget(parent) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                   Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_TranslucentBackground, false);

    setStyleSheet(QStringLiteral(
        "AnnotationStyleBar { background-color: #1E293B; border: 1px solid #475569; "
        "                     border-radius: 6px; }"));

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(8, 5, 8, 5);
    root->setSpacing(10);

    // 1. Preset color swatches (Box / Arrow / Text)
    colorGroup_ = new QWidget(this);
    colorGroup_->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    auto* colorLayout = new QHBoxLayout(colorGroup_);
    colorLayout->setContentsMargins(0, 0, 0, 0);
    colorLayout->setSpacing(5);

    const std::array<QColor, 7> kColors = {
        QColor(0xEF, 0x44, 0x44), // Red
        QColor(0xF5, 0x9E, 0x0B), // Orange
        QColor(0xEA, 0xB3, 0x08), // Yellow
        QColor(0x22, 0xC5, 0x5E), // Green
        QColor(0x3B, 0x82, 0xF6), // Blue
        QColor(0xFF, 0xFF, 0xFF), // White
        QColor(0x0F, 0x17, 0x2A), // Dark Slate / Black
    };
    for (const QColor& c : kColors) {
        auto* swatch = new QPushButton(colorGroup_);
        swatch->setFixedSize(18, 18);
        swatch->setFocusPolicy(Qt::NoFocus);
        swatch->setCursor(Qt::PointingHandCursor);
        swatch->setToolTip(c.name().toUpper());
        connect(swatch, &QPushButton::clicked, this, [this, c]() {
            selectedColor_ = c;
            updateSwatchStyles();
            emit colorSelected(c);
        });
        colorLayout->addWidget(swatch);
        colorSwatches_.push_back({c, swatch});
    }
    root->addWidget(colorGroup_);

    // 2. Stroke thickness presets (Box / Arrow)
    strokeGroup_ = new QWidget(this);
    strokeGroup_->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    auto* strokeLayout = new QHBoxLayout(strokeGroup_);
    strokeLayout->setContentsMargins(0, 0, 0, 0);
    strokeLayout->setSpacing(4);
    strokeLayout->addWidget(makeSectionLabel(QStringLiteral("Size"), strokeGroup_));

    const std::array<std::pair<int, const char*>, 3> kStrokes = {
        std::pair{2, "S"},
        std::pair{4, "M"},
        std::pair{7, "L"},
    };
    for (const auto& [px, label] : kStrokes) {
        auto* btn = makeOptionButton(
            QString::fromLatin1(label), QStringLiteral("Stroke width %1 px").arg(px), strokeGroup_);
        connect(btn, &QPushButton::clicked, this, [this, px]() {
            selectedStrokeWidth_ = px;
            updateOptionStyles();
            emit strokeWidthSelected(px);
        });
        strokeLayout->addWidget(btn);
        strokeButtons_.push_back({px, btn});
    }
    root->addWidget(strokeGroup_);

    // 3. Font size presets (Text)
    fontGroup_ = new QWidget(this);
    fontGroup_->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    auto* fontLayout = new QHBoxLayout(fontGroup_);
    fontLayout->setContentsMargins(0, 0, 0, 0);
    fontLayout->setSpacing(4);
    fontLayout->addWidget(makeSectionLabel(QStringLiteral("Font"), fontGroup_));

    const std::array<int, 4> kFonts = {14, 18, 24, 34};
    for (const int sz : kFonts) {
        auto* btn = makeOptionButton(
            QString::number(sz), QStringLiteral("Font size %1 px").arg(sz), fontGroup_);
        connect(btn, &QPushButton::clicked, this, [this, sz]() {
            selectedFontSize_ = sz;
            updateOptionStyles();
            emit fontSizeSelected(sz);
        });
        fontLayout->addWidget(btn);
        fontButtons_.push_back({sz, btn});
    }
    root->addWidget(fontGroup_);

    // 4. Mosaic mode (Brush / Rect)
    mosaicShapeGroup_ = new QWidget(this);
    mosaicShapeGroup_->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    auto* shapeLayout = new QHBoxLayout(mosaicShapeGroup_);
    shapeLayout->setContentsMargins(0, 0, 0, 0);
    shapeLayout->setSpacing(4);

    brushModeBtn_ = makeOptionButton(
        QStringLiteral("Brush"), QStringLiteral("Freehand mosaic brush"), mosaicShapeGroup_);
    connect(brushModeBtn_, &QPushButton::clicked, this, [this]() {
        selectedMosaicShape_ = core::MosaicShape::Brush;
        mosaicBrushGroup_->setVisible(activeTool_ == core::AnnotationTool::Mosaic);
        updateOptionStyles();
        adjustSize();
        emit mosaicShapeSelected(core::MosaicShape::Brush);
    });
    shapeLayout->addWidget(brushModeBtn_);

    rectModeBtn_ = makeOptionButton(
        QStringLiteral("Rect"), QStringLiteral("Rectangular mosaic region"), mosaicShapeGroup_);
    connect(rectModeBtn_, &QPushButton::clicked, this, [this]() {
        selectedMosaicShape_ = core::MosaicShape::Rect;
        mosaicBrushGroup_->setVisible(false);
        updateOptionStyles();
        adjustSize();
        emit mosaicShapeSelected(core::MosaicShape::Rect);
    });
    shapeLayout->addWidget(rectModeBtn_);
    root->addWidget(mosaicShapeGroup_);

    // 5. Mosaic block size presets
    mosaicBlockGroup_ = new QWidget(this);
    mosaicBlockGroup_->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    auto* blockLayout = new QHBoxLayout(mosaicBlockGroup_);
    blockLayout->setContentsMargins(0, 0, 0, 0);
    blockLayout->setSpacing(4);
    blockLayout->addWidget(makeSectionLabel(QStringLiteral("Block"), mosaicBlockGroup_));

    const std::array<int, 4> kBlocks = {8, 12, 18, 24};
    for (const int b : kBlocks) {
        auto* btn = makeOptionButton(
            QString::number(b), QStringLiteral("Pixelation block size %1 px").arg(b), mosaicBlockGroup_);
        connect(btn, &QPushButton::clicked, this, [this, b]() {
            selectedMosaicBlockSize_ = b;
            updateOptionStyles();
            emit mosaicBlockSizeSelected(b);
        });
        blockLayout->addWidget(btn);
        blockButtons_.push_back({b, btn});
    }
    root->addWidget(mosaicBlockGroup_);

    // 6. Mosaic brush width presets (only in Brush mode)
    mosaicBrushGroup_ = new QWidget(this);
    mosaicBrushGroup_->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    auto* brushLayout = new QHBoxLayout(mosaicBrushGroup_);
    brushLayout->setContentsMargins(0, 0, 0, 0);
    brushLayout->setSpacing(4);
    brushLayout->addWidget(makeSectionLabel(QStringLiteral("Width"), mosaicBrushGroup_));

    const std::array<std::pair<int, const char*>, 3> kBrushWidths = {
        std::pair{16, "S"},
        std::pair{28, "M"},
        std::pair{44, "L"},
    };
    for (const auto& [bw, label] : kBrushWidths) {
        auto* btn = makeOptionButton(
            QString::fromLatin1(label), QStringLiteral("Brush width %1 px").arg(bw), mosaicBrushGroup_);
        connect(btn, &QPushButton::clicked, this, [this, bw]() {
            selectedMosaicBrushWidth_ = bw;
            updateOptionStyles();
            emit mosaicBrushWidthSelected(bw);
        });
        brushLayout->addWidget(btn);
        brushButtons_.push_back({bw, btn});
    }
    root->addWidget(mosaicBrushGroup_);

    updateSwatchStyles();
    updateOptionStyles();
    setActiveTool(core::AnnotationTool::None);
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

    updateSwatchStyles();
    updateOptionStyles();
    adjustSize();
}

void AnnotationStyleBar::setSelectedColor(const QColor& color) {
    selectedColor_ = color;
    updateSwatchStyles();
}

void AnnotationStyleBar::setSelectedStrokeWidth(int widthLogicalPx) {
    selectedStrokeWidth_ = widthLogicalPx;
    updateOptionStyles();
}

void AnnotationStyleBar::setSelectedFontSize(int fontSizeLogicalPx) {
    selectedFontSize_ = fontSizeLogicalPx;
    updateOptionStyles();
}

void AnnotationStyleBar::setSelectedMosaicShape(core::MosaicShape shape) {
    selectedMosaicShape_ = shape;
    mosaicBrushGroup_->setVisible(activeTool_ == core::AnnotationTool::Mosaic &&
                                  selectedMosaicShape_ == core::MosaicShape::Brush);
    updateOptionStyles();
    adjustSize();
}

void AnnotationStyleBar::setSelectedMosaicBlockSize(int blockSizePx) {
    selectedMosaicBlockSize_ = blockSizePx;
    updateOptionStyles();
}

void AnnotationStyleBar::setSelectedMosaicBrushWidth(int brushWidthLogicalPx) {
    selectedMosaicBrushWidth_ = brushWidthLogicalPx;
    updateOptionStyles();
}

void AnnotationStyleBar::updateSwatchStyles() {
    for (const auto& entry : colorSwatches_) {
        const bool selected = (entry.color.rgb() == selectedColor_.rgb());
        const QString border = selected ? QStringLiteral("2px solid #38BDF8")
                                        : QStringLiteral("1px solid #64748B");
        entry.button->setStyleSheet(QStringLiteral(
                                        "QPushButton { background-color: %1; border: %2; "
                                        "border-radius: 9px; padding: 0px; }")
                                        .arg(entry.color.name(), border));
    }
}

void AnnotationStyleBar::updateOptionStyles() {
    const auto styleBtn = [](QPushButton* btn, bool active) {
        if (btn == nullptr) {
            return;
        }
        if (active) {
            btn->setStyleSheet(QStringLiteral(
                "QPushButton { background-color: #2563EB; color: #FFFFFF; border: none; "
                "border-radius: 4px; padding: 3px 7px; font-size: 11px; font-weight: 600; }"));
        } else {
            btn->setStyleSheet(QStringLiteral(
                "QPushButton { background-color: #334155; color: #E2E8F0; border: none; "
                "border-radius: 4px; padding: 3px 7px; font-size: 11px; font-weight: 500; }"
                "QPushButton:hover { background-color: #475569; }"));
        }
    };

    for (const auto& entry : strokeButtons_) {
        styleBtn(entry.button, entry.value == selectedStrokeWidth_);
    }
    for (const auto& entry : fontButtons_) {
        styleBtn(entry.button, entry.value == selectedFontSize_);
    }
    for (const auto& entry : blockButtons_) {
        styleBtn(entry.button, entry.value == selectedMosaicBlockSize_);
    }
    for (const auto& entry : brushButtons_) {
        styleBtn(entry.button, entry.value == selectedMosaicBrushWidth_);
    }
    styleBtn(brushModeBtn_, selectedMosaicShape_ == core::MosaicShape::Brush);
    styleBtn(rectModeBtn_, selectedMosaicShape_ == core::MosaicShape::Rect);
}

void AnnotationStyleBar::positionRelativeToActionBar(const QRect& actionBarGeometry,
                                                     const QRect& monitorLogicalBounds,
                                                     QScreen* targetScreen) {
    adjustSize();
    const QSize barSize = sizeHint();

    int x = actionBarGeometry.left();
    int y = actionBarGeometry.bottom() + kSubBarGap + 1;

    // Flip above CaptureActionBar if bottom overflows monitor bounds.
    if (y + barSize.height() > monitorLogicalBounds.bottom() - kScreenMargin) {
        y = actionBarGeometry.top() - barSize.height() - kSubBarGap;
    }

    const int minX = monitorLogicalBounds.left() + kScreenMargin;
    const int maxX =
        std::max(minX, monitorLogicalBounds.right() - barSize.width() - kScreenMargin + 1);
    const int minY = monitorLogicalBounds.top() + kScreenMargin;
    const int maxY =
        std::max(minY, monitorLogicalBounds.bottom() - barSize.height() - kScreenMargin + 1);

    x = std::clamp(x, minX, maxX);
    y = std::clamp(y, minY, maxY);

    if (targetScreen != nullptr) {
        winId();
        if (QWindow* handle = windowHandle()) {
            handle->setScreen(targetScreen);
        }
    }

    move(x, y);
}

} // namespace aidiediepaste::ui
