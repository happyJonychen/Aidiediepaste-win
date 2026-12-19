#include "ui/CaptureActionBar.h"

#include "ui/ActionTooltip.h"
#include "ui/CaptureToolbarTheme.h"
#include "ui/ToolbarIconButton.h"

#include <QEvent>
#include <QHideEvent>
#include <QHoverEvent>
#include <QMoveEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QScreen>
#include <QWindow>

#include <algorithm>

namespace aidiediepaste::ui {
namespace {

class ToolbarDivider final : public QWidget {
public:
    explicit ToolbarDivider(QWidget* parent = nullptr)
        : QWidget(parent) {
        setFixedSize(toolbar_theme::kDividerWidth, toolbar_theme::kDividerHeight);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setFocusPolicy(Qt::NoFocus);
        setAutoFillBackground(false);
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        painter.fillRect(rect(), toolbar_theme::dividerColor());
    }
};

} // namespace

CaptureActionBar::CaptureActionBar(ActionTooltip* tooltip, QWidget* parent)
    : QWidget(parent),
      tooltip_(tooltip) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                   Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_Hover, true);
    setAutoFillBackground(false);
    setFocusPolicy(Qt::NoFocus);

    auto* mainLayout = new QHBoxLayout(this);
    mainLayout->setContentsMargins(toolbar_theme::kBarMarginH,
                                   toolbar_theme::kBarMarginV,
                                   toolbar_theme::kBarMarginH,
                                   toolbar_theme::kBarMarginV);
    mainLayout->setSpacing(toolbar_theme::kBarSpacing);

    const auto registerButton = [this](ToolbarIconButton* btn) -> ToolbarIconButton* {
        btn->installEventFilter(this);
        trackedButtons_.push_back(btn);
        return btn;
    };

    const auto addToolButton = [this, mainLayout, &registerButton](
                                   ToolbarIconKind kind,
                                   const QString& accessibleName,
                                   const QString& hoverTooltip,
                                   core::AnnotationTool tool) -> ToolbarIconButton* {
        auto* btn = new ToolbarIconButton(
            kind, accessibleName, hoverTooltip, ToolbarButtonRole::Normal, this);
        btn->setCheckable(true);
        connect(btn, &QAbstractButton::clicked, this, [this, tool]() { onToolButtonClicked(tool); });
        mainLayout->addWidget(btn);
        return registerButton(btn);
    };

    boxButton_ = addToolButton(ToolbarIconKind::Box,
                               QStringLiteral("Box"),
                               QStringLiteral("Box"),
                               core::AnnotationTool::Box);
    arrowButton_ = addToolButton(ToolbarIconKind::Arrow,
                                 QStringLiteral("Arrow / Line"),
                                 QStringLiteral("Arrow / Line"),
                                 core::AnnotationTool::Arrow);
    textButton_ = addToolButton(ToolbarIconKind::Text,
                                QStringLiteral("Text"),
                                QStringLiteral("Text"),
                                core::AnnotationTool::Text);
    mosaicButton_ = addToolButton(ToolbarIconKind::Mosaic,
                                  QStringLiteral("Mosaic"),
                                  QStringLiteral("Mosaic"),
                                  core::AnnotationTool::Mosaic);

    mainLayout->addWidget(new ToolbarDivider(this));

    undoButton_ = registerButton(new ToolbarIconButton(ToolbarIconKind::Undo,
                                                       QStringLiteral("Undo"),
                                                       QStringLiteral("Undo (Ctrl+Z)"),
                                                       ToolbarButtonRole::Normal,
                                                       this));
    undoButton_->setEnabled(false);
    connect(undoButton_, &QAbstractButton::clicked, this, &CaptureActionBar::undoRequested);
    mainLayout->addWidget(undoButton_);

    redoButton_ = registerButton(new ToolbarIconButton(ToolbarIconKind::Redo,
                                                       QStringLiteral("Redo"),
                                                       QStringLiteral("Redo (Ctrl+Y)"),
                                                       ToolbarButtonRole::Normal,
                                                       this));
    redoButton_->setEnabled(false);
    connect(redoButton_, &QAbstractButton::clicked, this, &CaptureActionBar::redoRequested);
    mainLayout->addWidget(redoButton_);

    mainLayout->addWidget(new ToolbarDivider(this));

    // Extension slot preserved for Pin and future output actions.
    extensionLayout_ = new QHBoxLayout();
    extensionLayout_->setContentsMargins(0, 0, 0, 0);
    extensionLayout_->setSpacing(toolbar_theme::kBarSpacing);
    mainLayout->addLayout(extensionLayout_);

    auto* pinButton = registerButton(new ToolbarIconButton(ToolbarIconKind::Pin,
                                                           QStringLiteral("Pin to Screen"),
                                                           QStringLiteral("Pin to Screen (Ctrl+T)"),
                                                           ToolbarButtonRole::Normal,
                                                           this));
    connect(pinButton, &QAbstractButton::clicked, this, &CaptureActionBar::pinRequested);
    extensionLayout_->addWidget(pinButton);

    auto* saveButton = registerButton(new ToolbarIconButton(ToolbarIconKind::Save,
                                                            QStringLiteral("Save to File"),
                                                            QStringLiteral("Save to File (Ctrl+S)"),
                                                            ToolbarButtonRole::Normal,
                                                            this));
    connect(saveButton, &QAbstractButton::clicked, this, &CaptureActionBar::saveRequested);
    mainLayout->addWidget(saveButton);

    auto* copyAsFileButton =
        registerButton(new ToolbarIconButton(ToolbarIconKind::CopyAsFile,
                                             QStringLiteral("Copy as File"),
                                             QStringLiteral("Copy as File (Ctrl+Shift+C)"),
                                             ToolbarButtonRole::Normal,
                                             this));
    connect(copyAsFileButton, &QAbstractButton::clicked, this, &CaptureActionBar::copyAsFileRequested);
    mainLayout->addWidget(copyAsFileButton);

    auto* cancelButton = registerButton(new ToolbarIconButton(ToolbarIconKind::Cancel,
                                                              QStringLiteral("Cancel Capture"),
                                                              QStringLiteral("Cancel Capture (Esc)"),
                                                              ToolbarButtonRole::Danger,
                                                              this));
    connect(cancelButton, &QAbstractButton::clicked, this, &CaptureActionBar::cancelRequested);
    mainLayout->addWidget(cancelButton);

    auto* copyButton =
        registerButton(new ToolbarIconButton(ToolbarIconKind::Copy,
                                             QStringLiteral("Copy to Clipboard"),
                                             QStringLiteral("Copy to Clipboard (Ctrl+C / Enter)"),
                                             ToolbarButtonRole::PrimaryConfirm,
                                             this));
    connect(copyButton, &QAbstractButton::clicked, this, &CaptureActionBar::copyRequested);
    mainLayout->addWidget(copyButton);

    adjustSize();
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

ToolbarIconButton* CaptureActionBar::buttonAtLocalPos(const QPoint& pos) const {
    if (QWidget* hit = childAt(pos)) {
        if (auto* btn = qobject_cast<ToolbarIconButton*>(hit)) {
            return btn;
        }
    }
    // Fallback check guarantees disabled Undo/Redo buttons are hit-tested cleanly.
    for (ToolbarIconButton* btn : trackedButtons_) {
        if (btn != nullptr && btn->isVisible()) {
            const QRect localRect(btn->mapTo(this, QPoint(0, 0)), btn->size());
            if (localRect.contains(pos)) {
                return btn;
            }
        }
    }
    return nullptr;
}

void CaptureActionBar::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    toolbar_theme::paintRoundedSurface(painter, rect());
}

bool CaptureActionBar::event(QEvent* event) {
    if (event != nullptr && tooltip_) {
        switch (event->type()) {
        case QEvent::HoverMove: {
            const auto* hoverEvent = static_cast<const QHoverEvent*>(event);
            const QPoint pos = hoverEvent->position().toPoint();
            if (ToolbarIconButton* btn = buttonAtLocalPos(pos)) {
                tooltip_->requestForWidget(btn, btn->hoverTooltip());
            } else {
                // Crossing the 3 px gap between adjacent buttons cancels unshown dwell timers
                // without flickering/hiding an already-visible tooltip.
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

bool CaptureActionBar::eventFilter(QObject* watched, QEvent* event) {
    if (event != nullptr && tooltip_) {
        if (auto* btn = qobject_cast<ToolbarIconButton*>(watched)) {
            switch (event->type()) {
            case QEvent::Enter:
            case QEvent::HoverEnter:
            case QEvent::HoverMove:
                tooltip_->requestForWidget(btn, btn->hoverTooltip());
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

void CaptureActionBar::hideEvent(QHideEvent* event) {
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    QWidget::hideEvent(event);
}

void CaptureActionBar::moveEvent(QMoveEvent* event) {
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    QWidget::moveEvent(event);
}

void CaptureActionBar::positionForSelection(const QRect& selectionLogicalInDesktop,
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

    adjustSize();
    const QSize barSize = sizeHint();

    int x = selectionLogicalInDesktop.right() - barSize.width() + 1;
    int y = selectionLogicalInDesktop.bottom() + toolbar_theme::kToolbarGap + 1;

    if (y + barSize.height() > monitorLogicalBounds.bottom() - toolbar_theme::kScreenMargin) {
        y = selectionLogicalInDesktop.top() - barSize.height() - toolbar_theme::kToolbarGap;
    }

    if (y < monitorLogicalBounds.top() + toolbar_theme::kScreenMargin) {
        y = selectionLogicalInDesktop.bottom() - barSize.height() - toolbar_theme::kToolbarGap;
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
