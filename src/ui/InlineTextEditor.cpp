#include "ui/InlineTextEditor.h"

#include "ui/AnnotationRenderer.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QFont>
#include <QFontMetricsF>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QPlainTextDocumentLayout>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QShowEvent>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace aidiediepaste::ui {
namespace {

constexpr int kChromeMargin = 7; // 2 px inner pad + 5 px outer halo for 8 px circular handles
constexpr int kFrameInset = 5;   // frame border lies at kChromeMargin - 2
constexpr int kHandleDiameter = 8;
constexpr int kHandleHitRadius = 7;
constexpr int kMinInnerWidth = core::kMinTextWrapWidthLogicalPx;
constexpr int kVerticalSlackPx = 4;

class PlainTextCanvas final : public QPlainTextEdit {
public:
    PlainTextCanvas(std::function<void()> onCommit,
                    std::function<void()> onCancel,
                    std::function<void()> onMetricsChanged,
                    QWidget* parent)
        : QPlainTextEdit(parent),
          onCommit_(std::move(onCommit)),
          onCancel_(std::move(onCancel)),
          onMetricsChanged_(std::move(onMetricsChanged)) {
        setViewportMargins(0, 0, 0, 0);
    }

protected:
    void keyPressEvent(QKeyEvent* event) override {
        const int key = event->key();
        const Qt::KeyboardModifiers cleanMods =
            event->modifiers() &
            (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier);

        if (key == Qt::Key_Escape) {
            event->accept();
            if (onCancel_) {
                onCancel_();
            }
            return;
        }

        if ((key == Qt::Key_Return || key == Qt::Key_Enter) && cleanMods == Qt::ControlModifier) {
            event->accept();
            if (onCommit_) {
                onCommit_();
            }
            return;
        }

        // Plain Enter/Return, numpad Enter, Shift+Enter, editing keys, and CJK IME stay strictly
        // inside QPlainTextEdit; trigger metrics update immediately so top lines never scroll off.
        QPlainTextEdit::keyPressEvent(event);
        if (onMetricsChanged_) {
            onMetricsChanged_();
        }
    }

    void inputMethodEvent(QInputMethodEvent* event) override {
        QPlainTextEdit::inputMethodEvent(event);
        if (onMetricsChanged_) {
            onMetricsChanged_();
        }
    }

private:
    std::function<void()> onCommit_;
    std::function<void()> onCancel_;
    std::function<void()> onMetricsChanged_;
};

} // namespace

InlineTextEditor::InlineTextEditor(const QPoint& topLeftLogical,
                                   const QRect& selectionBoundsLogical,
                                   const QRect& monitorBoundsLogical,
                                   const QColor& textColor,
                                   int fontLogicalPixelSize,
                                   core::TextFormatStyle textFormat,
                                   QWidget* parent,
                                   const QString& initialText,
                                   int initialWrapWidthLogical)
    : QWidget(parent),
      desiredTextOriginLogical_(topLeftLogical),
      selectionBoundsLogical_(selectionBoundsLogical),
      monitorBoundsLogical_(monitorBoundsLogical.isValid() ? monitorBoundsLogical
                                                           : selectionBoundsLogical),
      textColor_(textColor),
      fontLogicalPixelSize_(core::clampAnnotationFontSize(fontLogicalPixelSize)),
      textFormat_(textFormat),
      explicitWrapWidthLogical_(initialWrapWidthLogical > 0
                                    ? std::max(kMinInnerWidth, initialWrapWidthLogical)
                                    : 0) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAutoFillBackground(false);
    setMouseTracking(true);

    textEdit_ = new PlainTextCanvas(
        [this]() { emit commitRequested(); },
        [this]() { emit cancelRequested(); },
        [this]() { updateAutoSize(); },
        this);
    textEdit_->setFrameShape(QFrame::NoFrame);
    textEdit_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    textEdit_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    textEdit_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    textEdit_->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    textEdit_->setContentsMargins(0, 0, 0, 0);
    textEdit_->document()->setDocumentMargin(0.0);
    textEdit_->setAttribute(Qt::WA_TranslucentBackground, true);
    textEdit_->viewport()->setAutoFillBackground(false);
    textEdit_->viewport()->setCursor(Qt::IBeamCursor);
    textEdit_->setGeometry(kChromeMargin, kChromeMargin, kMinInnerWidth, 24);
    setFocusProxy(textEdit_);

    // Safeguard 2: zero-scroll lock prevents QPlainTextEdit::ensureCursorVisible() from ever
    // scrolling top lines out of view while the box still fits on the monitor.
    connect(textEdit_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        if (!overflowScrollingEnabled_ && value != 0) {
            textEdit_->verticalScrollBar()->setValue(0);
        }
    });
    connect(textEdit_->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        if (value != 0) {
            textEdit_->horizontalScrollBar()->setValue(0);
        }
    });
    connect(textEdit_, &QPlainTextEdit::textChanged, this, &InlineTextEditor::updateAutoSize);
    connect(
        textEdit_, &QPlainTextEdit::cursorPositionChanged, this, &InlineTextEditor::pinScrollbarsIfNoOverflow);
    if (QAbstractTextDocumentLayout* layout = textEdit_->document()->documentLayout()) {
        connect(layout,
                &QAbstractTextDocumentLayout::documentSizeChanged,
                this,
                [this](const QSizeF&) { updateAutoSize(); });
    }

    applyStyle(textColor_, fontLogicalPixelSize_, textFormat_);
    if (!initialText.isEmpty()) {
        textEdit_->setPlainText(initialText);
        textEdit_->moveCursor(QTextCursor::End);
    }
    alignToTextOrigin();
}

void InlineTextEditor::focusEditor(Qt::FocusReason reason) {
    if (textEdit_ != nullptr) {
        textEdit_->setFocus(reason);
    }
}

QString InlineTextEditor::toPlainText() const {
    return textEdit_ != nullptr ? textEdit_->toPlainText() : QString();
}

QPoint InlineTextEditor::textOriginInParent() const {
    if (parentWidget() == nullptr || textEdit_ == nullptr || textEdit_->viewport() == nullptr) {
        return pos() + QPoint(kChromeMargin, kChromeMargin);
    }
    return textEdit_->viewport()->mapTo(parentWidget(), QPoint(0, 0));
}

int InlineTextEditor::effectiveWrapWidthLogical() const noexcept {
    if (explicitWrapWidthLogical_ > 0) {
        return currentInnerWidthLogical_;
    }
    return hasSoftWrapped_ ? currentInnerWidthLogical_ : 0;
}

bool InlineTextEditor::hasEditorFocus() const noexcept {
    if (textEdit_ == nullptr) {
        return false;
    }
    if (textEdit_->hasFocus()) {
        return true;
    }
    const QWidget* focused = QApplication::focusWidget();
    for (const QObject* cur = focused; cur != nullptr; cur = cur->parent()) {
        if (cur == this) {
            return true;
        }
    }
    return false;
}

QWidget* InlineTextEditor::inputWidget() const noexcept {
    return textEdit_;
}

QRect InlineTextEditor::frameRect() const noexcept {
    return rect().adjusted(kFrameInset, kFrameInset, -kFrameInset, -kFrameInset);
}

QPoint InlineTextEditor::viewportOffsetInSelf() const {
    if (textEdit_ == nullptr || textEdit_->viewport() == nullptr) {
        return {kChromeMargin, kChromeMargin};
    }
    const QPoint mapped = textEdit_->viewport()->mapTo(this, QPoint(0, 0));
    return (mapped.x() < kChromeMargin || mapped.y() < kChromeMargin)
        ? QPoint(kChromeMargin, kChromeMargin)
        : mapped;
}

void InlineTextEditor::alignToTextOrigin() {
    // Safeguard 3: invert the full viewport-to-container offset (including kChromeMargin = 7)
    // so re-opened committed Text stays pixel-locked with zero jump.
    const QPoint vpOffset = viewportOffsetInSelf();
    const int minOuterW = kMinInnerWidth + kChromeMargin * 2;
    const int minOuterH = std::max(24, fontLogicalPixelSize_ + 8) + kChromeMargin * 2;

    const int minX = monitorBoundsLogical_.left();
    const int maxX = std::max(minX, monitorBoundsLogical_.right() - minOuterW + 1);
    const int minY = monitorBoundsLogical_.top();
    const int maxY = std::max(minY, monitorBoundsLogical_.bottom() - minOuterH + 1);

    const int clampedX = std::clamp(desiredTextOriginLogical_.x() - vpOffset.x(), minX, maxX);
    const int clampedY = std::clamp(desiredTextOriginLogical_.y() - vpOffset.y(), minY, maxY);
    move(clampedX, clampedY);
    desiredTextOriginLogical_ = QPoint(clampedX + vpOffset.x(), clampedY + vpOffset.y());
    updateAutoSize();
}

void InlineTextEditor::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (!alignedOnShow_) {
        alignedOnShow_ = true;
        alignToTextOrigin();
    }
}

void InlineTextEditor::applyStyle(const QColor& textColor,
                                  int fontLogicalPixelSize,
                                  core::TextFormatStyle textFormat) {
    textColor_ = textColor;
    fontLogicalPixelSize_ = core::clampAnnotationFontSize(fontLogicalPixelSize);
    textFormat_ = textFormat;

    if (textEdit_ == nullptr) {
        return;
    }

    const QFont f = AnnotationRenderer::buildTextFont(fontLogicalPixelSize_, textFormat_);
    textEdit_->setFont(f);
    textEdit_->document()->setDefaultFont(f);

    QTextOption opt = textEdit_->document()->defaultTextOption();
    opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    textEdit_->document()->setDefaultTextOption(opt);

    textEdit_->setStyleSheet(QStringLiteral(
                                 "QPlainTextEdit { background: transparent; color: %1; "
                                 "border: none; padding: 0px; margin: 0px; }")
                                 .arg(textColor_.name()));

    updateAutoSize();
}

void InlineTextEditor::pinScrollbarsIfNoOverflow() {
    if (textEdit_ == nullptr) {
        return;
    }
    if (!overflowScrollingEnabled_) {
        if (textEdit_->verticalScrollBar()->value() != 0) {
            textEdit_->verticalScrollBar()->setValue(0);
        }
        if (textEdit_->horizontalScrollBar()->value() != 0) {
            textEdit_->horizontalScrollBar()->setValue(0);
        }
    }
}

void InlineTextEditor::updateAutoSize() {
    if (updatingAutoSize_ || textEdit_ == nullptr) {
        return;
    }
    updatingAutoSize_ = true;

    const QPoint vpOffset = viewportOffsetInSelf();
    const QFontMetricsF fm(textEdit_->font());
    const qreal minLineHeight =
        std::max(static_cast<qreal>(fontLogicalPixelSize_) * 1.25, fm.lineSpacing());

    const int textOriginX = x() + vpOffset.x();
    const int monitorMaxInnerW =
        std::max(kMinInnerWidth, monitorBoundsLogical_.right() - kChromeMargin + 1 - textOriginX);
    const int selectionInnerSpace = selectionBoundsLogical_.right() + 1 - textOriginX;
    const int autoMaxInnerW =
        (selectionInnerSpace >= kMinInnerWidth)
            ? std::min(monitorMaxInnerW, selectionInnerSpace)
            : monitorMaxInnerW;

    int targetInnerW = kMinInnerWidth;
    if (explicitWrapWidthLogical_ > 0) {
        targetInnerW = std::clamp(explicitWrapWidthLogical_, kMinInnerWidth, monitorMaxInnerW);
    } else {
        qreal maxUnwrappedW = static_cast<qreal>(kMinInnerWidth);
        const qreal caretAndOverhangPad = std::max(14.0, std::ceil(fm.averageCharWidth()) + 10.0);
        for (QTextBlock block = textEdit_->document()->begin(); block.isValid();
             block = block.next()) {
            QString lineText = block.text();
            if (const QTextLayout* tl = block.layout()) {
                const QString preedit = tl->preeditAreaText();
                if (!preedit.isEmpty()) {
                    const qsizetype insertPos = std::clamp<qsizetype>(
                        static_cast<qsizetype>(tl->preeditAreaPosition()), 0, lineText.size());
                    lineText.insert(insertPos, preedit);
                }
            }
            const qreal adv = fm.horizontalAdvance(lineText) + caretAndOverhangPad;
            maxUnwrappedW = std::max(maxUnwrappedW, adv);
        }
        targetInnerW = std::clamp(
            static_cast<int>(std::ceil(maxUnwrappedW)), kMinInnerWidth, autoMaxInnerW);
    }

    currentInnerWidthLogical_ = targetInnerW;

    // Lay out wrapped text blocks at exact targetInnerW BEFORE measuring true pixel height.
    if (textEdit_->width() != targetInnerW) {
        textEdit_->resize(targetInnerW, std::max(textEdit_->height(), 1));
    }
    textEdit_->document()->setTextWidth(static_cast<qreal>(targetInnerW));

    qreal totalHeightPx = 0.0;
    int blockCount = 0;
    int totalVisualLines = 0;
    auto* docLayout =
        qobject_cast<QPlainTextDocumentLayout*>(textEdit_->document()->documentLayout());
    for (QTextBlock block = textEdit_->document()->begin(); block.isValid(); block = block.next()) {
        ++blockCount;
        // Safeguard 2: clamp every block (including freshly created empty trailing line after Enter)
        // to at least minLineHeight so Enter expands immediately on frame 1.
        qreal blockH = minLineHeight;
        if (docLayout != nullptr) {
            docLayout->ensureBlockLayout(block);
            const QRectF br = docLayout->blockBoundingRect(block);
            if (br.isValid()) {
                blockH = std::max(br.height(), minLineHeight);
            }
        }
        if (const QTextLayout* tl = block.layout()) {
            totalVisualLines += std::max(1, tl->lineCount());
        } else {
            totalVisualLines += 1;
        }
        totalHeightPx += blockH;
    }

    hasSoftWrapped_ = (totalVisualLines > std::max(1, blockCount));

    const int minSingleLineH =
        std::max(1, static_cast<int>(std::ceil(minLineHeight))) + kVerticalSlackPx;
    const int requiredContentH =
        std::max(minSingleLineH, static_cast<int>(std::ceil(totalHeightPx)) + kVerticalSlackPx);
    const int desiredInnerH = std::max(requiredContentH, minBoxHeightLogical_);

    const int maxMonitorInnerH =
        std::max(minSingleLineH, monitorBoundsLogical_.height() - kChromeMargin * 2);
    overflowScrollingEnabled_ = (desiredInnerH > maxMonitorInnerH);
    const int finalInnerH = overflowScrollingEnabled_ ? maxMonitorInnerH : desiredInnerH;

    const int outerW = targetInnerW + kChromeMargin * 2;
    const int outerH = finalInnerH + kChromeMargin * 2;

    // Bottom-edge growth safety + Safeguard 4 (calm upward-shift anchoring):
    // shift upward when new lines hit selection or monitor bottom, and keep shifted origin stable.
    int newY = y();
    const int selBottomOuter = selectionBoundsLogical_.bottom() + kChromeMargin + 1;
    const int selTopOuter = std::max(monitorBoundsLogical_.top(),
                                     selectionBoundsLogical_.top() - kChromeMargin);
    if (newY + outerH > selBottomOuter && newY > selTopOuter) {
        newY = std::max(selTopOuter, selBottomOuter - outerH);
    }
    const int monBottomOuter = monitorBoundsLogical_.bottom() + 1;
    if (newY + outerH > monBottomOuter) {
        newY = std::max(monitorBoundsLogical_.top(), monBottomOuter - outerH);
    }
    if (newY < y()) {
        move(x(), newY);
        desiredTextOriginLogical_.setY(newY + vpOffset.y());
    }

    resize(outerW, outerH);
    textEdit_->setGeometry(kChromeMargin, kChromeMargin, targetInnerW, finalInnerH);

    if (overflowScrollingEnabled_) {
        textEdit_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        textEdit_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        textEdit_->ensureCursorVisible();
    } else {
        textEdit_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        textEdit_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        if (textEdit_->verticalScrollBar()->value() != 0) {
            textEdit_->verticalScrollBar()->setValue(0);
        }
        if (textEdit_->horizontalScrollBar()->value() != 0) {
            textEdit_->horizontalScrollBar()->setValue(0);
        }
    }

    update();
    updatingAutoSize_ = false;
}

InlineTextEditor::DragHandle InlineTextEditor::hitTestHandle(const QPoint& localPos) const noexcept {
    const QRect f = frameRect();
    const int l = f.left();
    const int r = f.right();
    const int t = f.top();
    const int b = f.bottom();
    const int mx = (l + r) / 2;
    const int my = (t + b) / 2;

    const auto hitCircle = [&](int cx, int cy) noexcept {
        const int dx = localPos.x() - cx;
        const int dy = localPos.y() - cy;
        return dx * dx + dy * dy <= kHandleHitRadius * kHandleHitRadius;
    };

    if (hitCircle(l, t)) {
        return DragHandle::TopLeft;
    }
    if (hitCircle(r, t)) {
        return DragHandle::TopRight;
    }
    if (hitCircle(l, b)) {
        return DragHandle::BottomLeft;
    }
    if (hitCircle(r, b)) {
        return DragHandle::BottomRight;
    }
    if (hitCircle(l, my)) {
        return DragHandle::Left;
    }
    if (hitCircle(r, my)) {
        return DragHandle::Right;
    }
    if (hitCircle(mx, t)) {
        return DragHandle::Top;
    }
    if (hitCircle(mx, b)) {
        return DragHandle::Bottom;
    }

    // Any remaining point in the chrome border outside textEdit_ moves the box cleanly.
    if (textEdit_ != nullptr && !textEdit_->geometry().contains(localPos)) {
        return DragHandle::MoveBorder;
    }
    return DragHandle::None;
}

void InlineTextEditor::updateHoverCursor(DragHandle handle) {
    Qt::CursorShape desired = Qt::ArrowCursor;
    switch (handle) {
    case DragHandle::TopLeft:
    case DragHandle::BottomRight:
        desired = Qt::SizeFDiagCursor;
        break;
    case DragHandle::TopRight:
    case DragHandle::BottomLeft:
        desired = Qt::SizeBDiagCursor;
        break;
    case DragHandle::Left:
    case DragHandle::Right:
        desired = Qt::SizeHorCursor;
        break;
    case DragHandle::Top:
    case DragHandle::Bottom:
        desired = Qt::SizeVerCursor;
        break;
    case DragHandle::MoveBorder:
        desired = Qt::SizeAllCursor;
        break;
    case DragHandle::None:
        desired = Qt::IBeamCursor;
        break;
    }
    if (cursor().shape() != desired) {
        setCursor(desired);
    }
}

void InlineTextEditor::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF f = QRectF(frameRect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPen framePen(QColor(0x25, 0x63, 0xEB), 1.25, Qt::DashLine);
    framePen.setCosmetic(true);
    painter.setPen(framePen);
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(f, 2.0, 2.0);

    const qreal l = f.left();
    const qreal r = f.right();
    const qreal t = f.top();
    const qreal b = f.bottom();
    const qreal mx = (l + r) * 0.5;
    const qreal my = (t + b) * 0.5;
    const qreal radius = static_cast<qreal>(kHandleDiameter) * 0.5;

    const std::array<QPointF, 8> handles = {{
        {l, t},
        {mx, t},
        {r, t},
        {l, my},
        {r, my},
        {l, b},
        {mx, b},
        {r, b},
    }};

    painter.setPen(QPen(QColor(0x25, 0x63, 0xEB), 1.5));
    painter.setBrush(Qt::white);
    for (const QPointF& center : handles) {
        painter.drawEllipse(center, radius, radius);
    }
}

void InlineTextEditor::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        const DragHandle handle = hitTestHandle(event->position().toPoint());
        if (handle != DragHandle::None) {
            activeDragHandle_ = handle;
            dragStartParentPos_ = mapToParent(event->position().toPoint());
            dragStartOuterGeometry_ = geometry();
            dragStartInnerWidth_ =
                textEdit_ != nullptr ? textEdit_->width() : currentInnerWidthLogical_;
            dragStartInnerHeight_ = textEdit_ != nullptr ? textEdit_->height() : 24;
            updateHoverCursor(handle);
            event->accept();
            return;
        }
    }
    QWidget::mousePressEvent(event);
}

void InlineTextEditor::mouseMoveEvent(QMouseEvent* event) {
    if (activeDragHandle_ == DragHandle::None) {
        updateHoverCursor(hitTestHandle(event->position().toPoint()));
        event->accept();
        return;
    }

    if ((event->buttons() & Qt::LeftButton) == 0) {
        activeDragHandle_ = DragHandle::None;
        focusEditor(Qt::MouseFocusReason);
        event->accept();
        return;
    }

    const QPoint curParent = mapToParent(event->position().toPoint());
    const int dx = curParent.x() - dragStartParentPos_.x();
    const int dy = curParent.y() - dragStartParentPos_.y();
    const QPoint vpOffset = viewportOffsetInSelf();

    if (activeDragHandle_ == DragHandle::MoveBorder) {
        const int minX = monitorBoundsLogical_.left();
        const int maxX = std::max(minX, monitorBoundsLogical_.right() - width() + 1);
        const int minY = monitorBoundsLogical_.top();
        const int maxY = std::max(minY, monitorBoundsLogical_.bottom() - height() + 1);
        const int nx = std::clamp(dragStartOuterGeometry_.x() + dx, minX, maxX);
        const int ny = std::clamp(dragStartOuterGeometry_.y() + dy, minY, maxY);
        move(nx, ny);
        desiredTextOriginLogical_ = QPoint(nx + vpOffset.x(), ny + vpOffset.y());
        event->accept();
        return;
    }

    const bool affectsLeft = (activeDragHandle_ == DragHandle::Left ||
                              activeDragHandle_ == DragHandle::TopLeft ||
                              activeDragHandle_ == DragHandle::BottomLeft);
    const bool affectsRight = (activeDragHandle_ == DragHandle::Right ||
                               activeDragHandle_ == DragHandle::TopRight ||
                               activeDragHandle_ == DragHandle::BottomRight);
    const bool affectsTop = (activeDragHandle_ == DragHandle::Top ||
                             activeDragHandle_ == DragHandle::TopLeft ||
                             activeDragHandle_ == DragHandle::TopRight);
    const bool affectsBottom = (activeDragHandle_ == DragHandle::Bottom ||
                                activeDragHandle_ == DragHandle::BottomLeft ||
                                activeDragHandle_ == DragHandle::BottomRight);

    if (affectsLeft) {
        const int pinnedRightOuter = dragStartOuterGeometry_.x() + dragStartOuterGeometry_.width();
        const int minX = monitorBoundsLogical_.left();
        const int maxX = std::max(minX, pinnedRightOuter - (kMinInnerWidth + kChromeMargin * 2));
        const int newX = std::clamp(dragStartOuterGeometry_.x() + dx, minX, maxX);
        const int newInnerW = std::max(kMinInnerWidth, pinnedRightOuter - newX - kChromeMargin * 2);
        explicitWrapWidthLogical_ = newInnerW;
        move(newX, y());
        desiredTextOriginLogical_.setX(newX + vpOffset.x());
    } else if (affectsRight) {
        const int maxInnerW = std::max(
            kMinInnerWidth,
            monitorBoundsLogical_.right() - kChromeMargin + 1 - (x() + vpOffset.x()));
        explicitWrapWidthLogical_ = std::clamp(dragStartInnerWidth_ + dx, kMinInnerWidth, maxInnerW);
    }

    if (affectsBottom) {
        const int maxInnerH = std::max(24, monitorBoundsLogical_.height() - kChromeMargin * 2);
        minBoxHeightLogical_ = std::clamp(dragStartInnerHeight_ + dy, 0, maxInnerH);
    } else if (affectsTop) {
        const int pinnedBottomOuter =
            dragStartOuterGeometry_.y() + dragStartOuterGeometry_.height();
        const int minY = monitorBoundsLogical_.top();
        const int maxY = std::max(minY, pinnedBottomOuter - (24 + kChromeMargin * 2));
        const int newY = std::clamp(dragStartOuterGeometry_.y() + dy, minY, maxY);
        const int newMinH = std::max(0, pinnedBottomOuter - newY - kChromeMargin * 2);
        minBoxHeightLogical_ = newMinH;
        move(x(), newY);
        desiredTextOriginLogical_.setY(newY + vpOffset.y());
    }

    updateAutoSize();
    event->accept();
}

void InlineTextEditor::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && activeDragHandle_ != DragHandle::None) {
        activeDragHandle_ = DragHandle::None;
        updateHoverCursor(hitTestHandle(event->position().toPoint()));
        focusEditor(Qt::MouseFocusReason);
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void InlineTextEditor::leaveEvent(QEvent* event) {
    if (activeDragHandle_ == DragHandle::None) {
        setCursor(Qt::ArrowCursor);
    }
    QWidget::leaveEvent(event);
}

} // namespace aidiediepaste::ui
