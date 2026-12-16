#include "ui/CaptureActionBar.h"

#include <QFrame>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QWindow>

#include <algorithm>
#include <array>

namespace aidiediepaste::ui {
namespace {

constexpr int kToolbarGap = 8;
constexpr int kScreenMargin = 6;

QFrame* makeDivider(QWidget* parent) {
    auto* line = new QFrame(parent);
    line->setFixedSize(1, 18);
    line->setStyleSheet(QStringLiteral("background-color: #475569; border: none;"));
    return line;
}

} // namespace

CaptureActionBar::CaptureActionBar(QWidget* parent)
    : QWidget(parent) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                   Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_TranslucentBackground, false);

    setStyleSheet(QStringLiteral(
        "CaptureActionBar { background-color: #1E293B; border: 1px solid #475569; border-radius: 6px; }"
        "QPushButton { background-color: transparent; color: #F8FAFC; border: none; "
        "              border-radius: 4px; padding: 5px 8px; font-size: 12px; font-weight: 500; }"
        "QPushButton:hover { background-color: #334155; }"
        "QPushButton:pressed { background-color: #2563EB; }"
        "QPushButton:checked { background-color: #2563EB; color: #FFFFFF; }"
        "QPushButton:disabled { color: #64748B; }"
        "QPushButton#copyButton { background-color: #2563EB; color: #FFFFFF; padding: 5px 10px; }"
        "QPushButton#copyButton:hover { background-color: #1D4ED8; }"));

    auto* mainLayout = new QHBoxLayout(this);
    mainLayout->setContentsMargins(6, 5, 6, 5);
    mainLayout->setSpacing(3);

    const auto addToolButton = [this, mainLayout](IconKind kind,
                                                  const QString& tooltip,
                                                  core::AnnotationTool tool) -> QPushButton* {
        auto* btn = new QPushButton(this);
        btn->setIcon(makeToolIcon(kind));
        btn->setIconSize(QSize(16, 16));
        btn->setFixedSize(28, 28);
        btn->setCheckable(true);
        btn->setToolTip(tooltip);
        btn->setFocusPolicy(Qt::NoFocus);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, tool]() { onToolButtonClicked(tool); });
        mainLayout->addWidget(btn);
        return btn;
    };

    boxButton_ = addToolButton(
        IconKind::Box, QStringLiteral("Rectangle / Box"), core::AnnotationTool::Box);
    arrowButton_ = addToolButton(
        IconKind::Arrow, QStringLiteral("Arrow"), core::AnnotationTool::Arrow);
    textButton_ = addToolButton(
        IconKind::Text, QStringLiteral("Text"), core::AnnotationTool::Text);
    mosaicButton_ = addToolButton(
        IconKind::Mosaic, QStringLiteral("Mosaic"), core::AnnotationTool::Mosaic);

    mainLayout->addWidget(makeDivider(this));

    undoButton_ = new QPushButton(this);
    undoButton_->setIcon(makeToolIcon(IconKind::Undo));
    undoButton_->setIconSize(QSize(16, 16));
    undoButton_->setFixedSize(28, 28);
    undoButton_->setToolTip(QStringLiteral("Undo (Ctrl+Z)"));
    undoButton_->setFocusPolicy(Qt::NoFocus);
    undoButton_->setCursor(Qt::PointingHandCursor);
    undoButton_->setEnabled(false);
    connect(undoButton_, &QPushButton::clicked, this, &CaptureActionBar::undoRequested);
    mainLayout->addWidget(undoButton_);

    redoButton_ = new QPushButton(this);
    redoButton_->setIcon(makeToolIcon(IconKind::Redo));
    redoButton_->setIconSize(QSize(16, 16));
    redoButton_->setFixedSize(28, 28);
    redoButton_->setToolTip(QStringLiteral("Redo (Ctrl+Y / Ctrl+Shift+Z)"));
    redoButton_->setFocusPolicy(Qt::NoFocus);
    redoButton_->setCursor(Qt::PointingHandCursor);
    redoButton_->setEnabled(false);
    connect(redoButton_, &QPushButton::clicked, this, &CaptureActionBar::redoRequested);
    mainLayout->addWidget(redoButton_);

    // Extension slot: M4 Pin to Screen button
    extensionLayout_ = new QHBoxLayout();
    extensionLayout_->setContentsMargins(0, 0, 0, 0);
    extensionLayout_->setSpacing(3);
    mainLayout->addLayout(extensionLayout_);

    auto* pinButton = new QPushButton(QStringLiteral("Pin"), this);
    pinButton->setIcon(makeToolIcon(IconKind::Pin));
    pinButton->setIconSize(QSize(14, 14));
    pinButton->setToolTip(QStringLiteral("Pin to Screen (Ctrl+T)"));
    pinButton->setFocusPolicy(Qt::NoFocus);
    pinButton->setCursor(Qt::PointingHandCursor);
    connect(pinButton, &QPushButton::clicked, this, &CaptureActionBar::pinRequested);
    extensionLayout_->addWidget(pinButton);

    mainLayout->addWidget(makeDivider(this));

    auto* saveButton = new QPushButton(QStringLiteral("Save"), this);
    saveButton->setToolTip(QStringLiteral("Save to File (Ctrl+S)"));
    saveButton->setFocusPolicy(Qt::NoFocus);
    saveButton->setCursor(Qt::PointingHandCursor);
    connect(saveButton, &QPushButton::clicked, this, &CaptureActionBar::saveRequested);
    mainLayout->addWidget(saveButton);

    auto* cancelButton = new QPushButton(QStringLiteral("Cancel"), this);
    cancelButton->setToolTip(QStringLiteral("Cancel Capture (Esc)"));
    cancelButton->setFocusPolicy(Qt::NoFocus);
    cancelButton->setCursor(Qt::PointingHandCursor);
    connect(cancelButton, &QPushButton::clicked, this, &CaptureActionBar::cancelRequested);
    mainLayout->addWidget(cancelButton);

    auto* copyButton = new QPushButton(QStringLiteral("Copy"), this);
    copyButton->setObjectName(QStringLiteral("copyButton"));
    copyButton->setToolTip(QStringLiteral("Copy to Clipboard (Enter / Ctrl+C)"));
    copyButton->setFocusPolicy(Qt::NoFocus);
    copyButton->setCursor(Qt::PointingHandCursor);
    connect(copyButton, &QPushButton::clicked, this, &CaptureActionBar::copyRequested);
    mainLayout->addWidget(copyButton);

    adjustSize();
}

QIcon CaptureActionBar::makeToolIcon(IconKind kind) {
    QIcon icon;
    constexpr std::array<int, 2> kSizes = {16, 32};

    for (const int size : kSizes) {
        for (const bool disabled : {false, true}) {
            QPixmap pm(size, size);
            pm.fill(Qt::transparent);

            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);

            const qreal s = static_cast<qreal>(size);
            const QColor fg = disabled ? QColor(0x64, 0x74, 0x8B) : QColor(0xF8, 0xFA, 0xFC);
            const qreal sw = std::max(1.4, s * 0.11);
            QPen pen(fg, sw, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);

            switch (kind) {
            case IconKind::Box:
                p.drawRoundedRect(QRectF(s * 0.16, s * 0.2, s * 0.68, s * 0.6), s * 0.08, s * 0.08);
                break;

            case IconKind::Arrow: {
                p.drawLine(QPointF(s * 0.2, s * 0.8), QPointF(s * 0.78, s * 0.22));
                p.drawLine(QPointF(s * 0.45, s * 0.22), QPointF(s * 0.78, s * 0.22));
                p.drawLine(QPointF(s * 0.78, s * 0.55), QPointF(s * 0.78, s * 0.22));
                break;
            }

            case IconKind::Text: {
                QFont f(QStringLiteral("Segoe UI"));
                f.setPixelSize(static_cast<int>(s * 0.78));
                f.setBold(true);
                p.setFont(f);
                p.setPen(fg);
                p.drawText(QRectF(0, 0, s, s), Qt::AlignCenter, QStringLiteral("T"));
                break;
            }

            case IconKind::Mosaic: {
                p.setPen(Qt::NoPen);
                const qreal cell = s * 0.24;
                const qreal start = s * 0.14;
                for (int r = 0; r < 3; ++r) {
                    for (int c = 0; c < 3; ++c) {
                        const bool bright = ((r + c) % 2 == 0);
                        QColor cellColor = fg;
                        cellColor.setAlpha(bright ? (disabled ? 110 : 235) : (disabled ? 50 : 95));
                        p.setBrush(cellColor);
                        p.drawRect(QRectF(start + c * cell, start + r * cell, cell - 0.5, cell - 0.5));
                    }
                }
                break;
            }

            case IconKind::Undo: {
                QPainterPath path;
                path.moveTo(s * 0.22, s * 0.42);
                path.lineTo(s * 0.62, s * 0.42);
                path.cubicTo(s * 0.84, s * 0.42, s * 0.84, s * 0.76, s * 0.60, s * 0.76);
                path.lineTo(s * 0.42, s * 0.76);
                p.drawPath(path);
                p.drawLine(QPointF(s * 0.38, s * 0.24), QPointF(s * 0.20, s * 0.42));
                p.drawLine(QPointF(s * 0.38, s * 0.60), QPointF(s * 0.20, s * 0.42));
                break;
            }

            case IconKind::Redo: {
                QPainterPath path;
                path.moveTo(s * 0.78, s * 0.42);
                path.lineTo(s * 0.38, s * 0.42);
                path.cubicTo(s * 0.16, s * 0.42, s * 0.16, s * 0.76, s * 0.40, s * 0.76);
                path.lineTo(s * 0.58, s * 0.76);
                p.drawPath(path);
                p.drawLine(QPointF(s * 0.62, s * 0.24), QPointF(s * 0.80, s * 0.42));
                p.drawLine(QPointF(s * 0.62, s * 0.60), QPointF(s * 0.80, s * 0.42));
                break;
            }

            case IconKind::Pin: {
                // Stylized pushpin tilted at 45 degrees
                p.drawLine(QPointF(s * 0.52, s * 0.18), QPointF(s * 0.82, s * 0.48));
                p.drawLine(QPointF(s * 0.60, s * 0.26), QPointF(s * 0.36, s * 0.50));
                p.drawLine(QPointF(s * 0.74, s * 0.40), QPointF(s * 0.50, s * 0.64));
                p.drawLine(QPointF(s * 0.30, s * 0.44), QPointF(s * 0.56, s * 0.70));
                p.drawLine(QPointF(s * 0.43, s * 0.57), QPointF(s * 0.20, s * 0.80));
                break;
            }
            }

            icon.addPixmap(pm, disabled ? QIcon::Disabled : QIcon::Normal);
        }
    }

    return icon;
}

void CaptureActionBar::setActiveTool(core::AnnotationTool tool) {
    if (activeTool_ == tool) {
        return;
    }
    activeTool_ = tool;
    syncToolButtonStates();
}

void CaptureActionBar::setUndoRedoState(bool canUndo, bool canRedo) {
    if (undoButton_ != nullptr) {
        undoButton_->setEnabled(canUndo);
    }
    if (redoButton_ != nullptr) {
        redoButton_->setEnabled(canRedo);
    }
}

void CaptureActionBar::onToolButtonClicked(core::AnnotationTool clickedTool) {
    // Clicking the already-active tool exits tool mode back to None (selection adjust mode).
    const core::AnnotationTool next =
        (activeTool_ == clickedTool) ? core::AnnotationTool::None : clickedTool;
    activeTool_ = next;
    syncToolButtonStates();
    emit activeToolChanged(activeTool_);
}

void CaptureActionBar::syncToolButtonStates() {
    if (boxButton_ != nullptr) {
        boxButton_->setChecked(activeTool_ == core::AnnotationTool::Box);
    }
    if (arrowButton_ != nullptr) {
        arrowButton_->setChecked(activeTool_ == core::AnnotationTool::Arrow);
    }
    if (textButton_ != nullptr) {
        textButton_->setChecked(activeTool_ == core::AnnotationTool::Text);
    }
    if (mosaicButton_ != nullptr) {
        mosaicButton_->setChecked(activeTool_ == core::AnnotationTool::Mosaic);
    }
}

void CaptureActionBar::positionForSelection(const QRect& selectionLogicalInDesktop,
                                            const QRect& monitorLogicalBounds,
                                            QScreen* targetScreen) {
    adjustSize();
    const QSize barSize = sizeHint();

    int x = selectionLogicalInDesktop.right() - barSize.width() + 1;
    int y = selectionLogicalInDesktop.bottom() + kToolbarGap + 1;

    if (y + barSize.height() > monitorLogicalBounds.bottom() - kScreenMargin) {
        y = selectionLogicalInDesktop.top() - barSize.height() - kToolbarGap;
    }

    if (y < monitorLogicalBounds.top() + kScreenMargin) {
        y = selectionLogicalInDesktop.bottom() - barSize.height() - kToolbarGap;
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
