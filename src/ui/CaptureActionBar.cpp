#include "ui/CaptureActionBar.h"

#include "ui/ActionTooltip.h"
#include "ui/CaptureToolbarTheme.h"
#include "ui/LocalizationManager.h"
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
        setFixedSize(toolbar_theme::kDividerContainerWidth, toolbar_theme::kDividerHeight);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setFocusPolicy(Qt::NoFocus);
        setAutoFillBackground(false);
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const qreal x = static_cast<qreal>(width()) * 0.5;
        QPen pen(toolbar_theme::dividerColor(),
                 static_cast<qreal>(toolbar_theme::kDividerWidth),
                 Qt::SolidLine,
                 Qt::RoundCap);
        painter.setPen(pen);
        painter.drawLine(QPointF(x, 1.0), QPointF(x, static_cast<qreal>(height()) - 1.0));
    }
};

} // namespace

CaptureActionBar::CaptureActionBar(LocalizationManager& localization,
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

    auto* mainLayout = new QHBoxLayout(this);
    mainLayout->setContentsMargins(toolbar_theme::kBarMarginH,
                                   toolbar_theme::kBarMarginTop,
                                   toolbar_theme::kBarMarginH,
                                   toolbar_theme::kBarMarginBottom);
    mainLayout->setSpacing(toolbar_theme::kBarSpacing);

    const auto registerButton = [this](ToolbarIconButton* btn,
                                       core::TextKey nameKey,
                                       core::TextKey tipKey) -> ToolbarIconButton* {
        btn->installEventFilter(this);
        trackedButtons_.push_back(btn);
        localizedButtons_.push_back({btn, nameKey, tipKey});
        return btn;
    };

    const auto addToolButton = [this, mainLayout, &registerButton](
                                   ToolbarIconKind kind,
                                   core::TextKey nameKey,
                                   core::TextKey tipKey,
                                   core::AnnotationTool tool) -> ToolbarIconButton* {
        auto* btn = new ToolbarIconButton(kind,
                                          localization_.tr(nameKey),
                                          localization_.tr(tipKey),
                                          ToolbarButtonRole::Normal,
                                          this);
        btn->setCheckable(true);
        connect(btn, &QAbstractButton::clicked, this, [this, tool]() { onToolButtonClicked(tool); });
        mainLayout->addWidget(btn);
        return registerButton(btn, nameKey, tipKey);
    };

    boxButton_ = addToolButton(
        ToolbarIconKind::Box, core::TextKey::ToolBox, core::TextKey::ToolBox, core::AnnotationTool::Box);
    arrowButton_ = addToolButton(ToolbarIconKind::Arrow,
                                 core::TextKey::ToolArrowLine,
                                 core::TextKey::ToolArrowLine,
                                 core::AnnotationTool::Arrow);
    brushButton_ = addToolButton(ToolbarIconKind::Brush,
                                 core::TextKey::ToolBrushName,
                                 core::TextKey::ToolBrushTooltip,
                                 core::AnnotationTool::Brush);
    textButton_ = addToolButton(
        ToolbarIconKind::Text, core::TextKey::ToolText, core::TextKey::ToolText, core::AnnotationTool::Text);
    mosaicButton_ = addToolButton(ToolbarIconKind::Mosaic,
                                  core::TextKey::ToolMosaic,
                                  core::TextKey::ToolMosaic,
                                  core::AnnotationTool::Mosaic);
    eraserButton_ = addToolButton(ToolbarIconKind::Eraser,
                                  core::TextKey::ToolEraserName,
                                  core::TextKey::ToolEraserTooltip,
                                  core::AnnotationTool::Eraser);

    undoButton_ = registerButton(
        new ToolbarIconButton(ToolbarIconKind::Undo,
                              localization_.tr(core::TextKey::ToolUndoName),
                              localization_.tr(core::TextKey::ToolUndoTooltip),
                              ToolbarButtonRole::Normal,
                              this),
        core::TextKey::ToolUndoName,
        core::TextKey::ToolUndoTooltip);
    undoButton_->setEnabled(false);
    connect(undoButton_, &QAbstractButton::clicked, this, &CaptureActionBar::undoRequested);
    mainLayout->addWidget(undoButton_);

    redoButton_ = registerButton(
        new ToolbarIconButton(ToolbarIconKind::Redo,
                              localization_.tr(core::TextKey::ToolRedoName),
                              localization_.tr(core::TextKey::ToolRedoTooltip),
                              ToolbarButtonRole::Normal,
                              this),
        core::TextKey::ToolRedoName,
        core::TextKey::ToolRedoTooltip);
    redoButton_->setEnabled(false);
    connect(redoButton_, &QAbstractButton::clicked, this, &CaptureActionBar::redoRequested);
    mainLayout->addWidget(redoButton_);

    mainLayout->addWidget(new ToolbarDivider(this));

    // Extension slot preserved for Scroll Capture, Pin, OCR, and future output actions.
    extensionLayout_ = new QHBoxLayout();
    extensionLayout_->setContentsMargins(0, 0, 0, 0);
    extensionLayout_->setSpacing(toolbar_theme::kBarSpacing);
    mainLayout->addLayout(extensionLayout_);

    auto* scrollButton = registerButton(
        new ToolbarIconButton(ToolbarIconKind::ScrollCapture,
                              localization_.tr(core::TextKey::ToolScrollName),
                              localization_.tr(core::TextKey::ToolScrollTooltip),
                              ToolbarButtonRole::Normal,
                              this),
        core::TextKey::ToolScrollName,
        core::TextKey::ToolScrollTooltip);
    connect(scrollButton,
            &QAbstractButton::clicked,
            this,
            &CaptureActionBar::scrollCaptureRequested);
    extensionLayout_->addWidget(scrollButton);

    auto* pinButton = registerButton(
        new ToolbarIconButton(ToolbarIconKind::Pin,
                              localization_.tr(core::TextKey::ToolPinName),
                              localization_.tr(core::TextKey::ToolPinTooltip),
                              ToolbarButtonRole::Normal,
                              this),
        core::TextKey::ToolPinName,
        core::TextKey::ToolPinTooltip);
    connect(pinButton, &QAbstractButton::clicked, this, &CaptureActionBar::pinRequested);
    extensionLayout_->addWidget(pinButton);

    auto* ocrButton = registerButton(
        new ToolbarIconButton(ToolbarIconKind::Ocr,
                              localization_.tr(core::TextKey::ToolOcrName),
                              localization_.tr(core::TextKey::ToolOcrTooltip),
                              ToolbarButtonRole::Normal,
                              this),
        core::TextKey::ToolOcrName,
        core::TextKey::ToolOcrTooltip);
    connect(ocrButton, &QAbstractButton::clicked, this, &CaptureActionBar::ocrRequested);
    extensionLayout_->addWidget(ocrButton);

    auto* saveButton = registerButton(
        new ToolbarIconButton(ToolbarIconKind::Save,
                              localization_.tr(core::TextKey::ToolSaveName),
                              localization_.tr(core::TextKey::ToolSaveTooltip),
                              ToolbarButtonRole::Normal,
                              this),
        core::TextKey::ToolSaveName,
        core::TextKey::ToolSaveTooltip);
    connect(saveButton, &QAbstractButton::clicked, this, &CaptureActionBar::saveRequested);
    mainLayout->addWidget(saveButton);

    auto* copyAsFileButton = registerButton(
        new ToolbarIconButton(ToolbarIconKind::CopyAsFile,
                              localization_.tr(core::TextKey::ToolCopyAsFileName),
                              localization_.tr(core::TextKey::ToolCopyAsFileTooltip),
                              ToolbarButtonRole::Normal,
                              this),
        core::TextKey::ToolCopyAsFileName,
        core::TextKey::ToolCopyAsFileTooltip);
    connect(copyAsFileButton, &QAbstractButton::clicked, this, &CaptureActionBar::copyAsFileRequested);
    mainLayout->addWidget(copyAsFileButton);

    auto* cancelButton = registerButton(
        new ToolbarIconButton(ToolbarIconKind::Cancel,
                              localization_.tr(core::TextKey::ToolCancelName),
                              localization_.tr(core::TextKey::ToolCancelTooltip),
                              ToolbarButtonRole::Danger,
                              this),
        core::TextKey::ToolCancelName,
        core::TextKey::ToolCancelTooltip);
    connect(cancelButton, &QAbstractButton::clicked, this, &CaptureActionBar::cancelRequested);
    mainLayout->addWidget(cancelButton);

    auto* copyButton = registerButton(
        new ToolbarIconButton(ToolbarIconKind::Copy,
                              localization_.tr(core::TextKey::ToolCopyName),
                              localization_.tr(core::TextKey::ToolCopyTooltip),
                              ToolbarButtonRole::PrimaryConfirm,
                              this),
        core::TextKey::ToolCopyName,
        core::TextKey::ToolCopyTooltip);
    connect(copyButton, &QAbstractButton::clicked, this, &CaptureActionBar::copyRequested);
    mainLayout->addWidget(copyButton);

    connect(&localization_,
            &LocalizationManager::languageChanged,
            this,
            &CaptureActionBar::retranslateUi);

    adjustSize();
}

void CaptureActionBar::retranslateUi() {
    if (tooltip_) {
        tooltip_->dismissImmediately();
    }
    for (const auto& entry : localizedButtons_) {
        if (entry.button != nullptr) {
            entry.button->setLabels(localization_.tr(entry.accessibleNameKey),
                                    localization_.tr(entry.tooltipKey));
        }
    }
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
    if (brushButton_ != nullptr) {
        brushButton_->setChecked(activeTool_ == core::AnnotationTool::Brush);
    }
    if (textButton_ != nullptr) {
        textButton_->setChecked(activeTool_ == core::AnnotationTool::Text);
    }
    if (mosaicButton_ != nullptr) {
        mosaicButton_->setChecked(activeTool_ == core::AnnotationTool::Mosaic);
    }
    if (eraserButton_ != nullptr) {
        eraserButton_->setChecked(activeTool_ == core::AnnotationTool::Eraser);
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
    toolbar_theme::paintRoundedSurface(painter, rect(), toolbar_theme::kActionBarRadius);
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
