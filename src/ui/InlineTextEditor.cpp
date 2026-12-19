#include "ui/InlineTextEditor.h"

#include <QFont>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QShowEvent>
#include <QTextCursor>
#include <QTextDocument>

#include <algorithm>
#include <cmath>

namespace aidiediepaste::ui {
namespace {

constexpr int kMinEditorWidth = 48;
constexpr int kFrameBorderPx = 1;

} // namespace

InlineTextEditor::InlineTextEditor(const QPoint& topLeftLogical,
                                   const QRect& maxBoundsLogical,
                                   const QColor& textColor,
                                   int fontLogicalPixelSize,
                                   QWidget* parent,
                                   const QString& initialText)
    : QPlainTextEdit(parent),
      desiredTextOriginLogical_(topLeftLogical),
      maxBoundsLogical_(maxBoundsLogical),
      textColor_(textColor),
      fontLogicalPixelSize_(std::max(10, fontLogicalPixelSize)) {
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setContentsMargins(0, 0, 0, 0);
    setViewportMargins(0, 0, 0, 0);
    document()->setDocumentMargin(0.0);
    setAttribute(Qt::WA_TranslucentBackground, true);
    viewport()->setAutoFillBackground(false);

    applyStyle(textColor_, fontLogicalPixelSize_);
    if (!initialText.isEmpty()) {
        setPlainText(initialText);
        moveCursor(QTextCursor::End);
        updateAutoSize();
    }
    alignToTextOrigin();

    connect(this, &QPlainTextEdit::textChanged, this, &InlineTextEditor::updateAutoSize);
}

void InlineTextEditor::alignToTextOrigin() {
    // Safeguard 4: invert viewport offset so re-opened text stays pixel-locked with zero jump.
    const QPoint vpOffset =
        viewport()->pos().isNull() ? QPoint(kFrameBorderPx, kFrameBorderPx) : viewport()->pos();
    const int clampedX = std::clamp(desiredTextOriginLogical_.x() - vpOffset.x(),
                                    maxBoundsLogical_.left(),
                                    std::max(maxBoundsLogical_.left(),
                                             maxBoundsLogical_.right() - kMinEditorWidth));
    const int clampedY = std::clamp(desiredTextOriginLogical_.y() - vpOffset.y(),
                                    maxBoundsLogical_.top(),
                                    std::max(maxBoundsLogical_.top(),
                                             maxBoundsLogical_.bottom() - 24));
    move(clampedX, clampedY);
    updateAutoSize();
}

void InlineTextEditor::showEvent(QShowEvent* event) {
    QPlainTextEdit::showEvent(event);
    if (!alignedOnShow_) {
        alignedOnShow_ = true;
        alignToTextOrigin();
    }
}

void InlineTextEditor::applyStyle(const QColor& textColor, int fontLogicalPixelSize) {
    textColor_ = textColor;
    fontLogicalPixelSize_ = std::max(10, fontLogicalPixelSize);

    QFont f(QStringLiteral("Segoe UI"));
    f.setPixelSize(fontLogicalPixelSize_);
    setFont(f);
    document()->setDefaultFont(f);

    setStyleSheet(QStringLiteral(
                      "QPlainTextEdit { background: transparent; color: %1; "
                      "border: 1px dashed #38BDF8; padding: 0px; margin: 0px; }")
                      .arg(textColor_.name()));

    updateAutoSize();
}

QPoint InlineTextEditor::textOriginInParent() const {
    if (parentWidget() == nullptr) {
        return pos();
    }
    return viewport()->mapTo(parentWidget(), QPoint(0, 0));
}

void InlineTextEditor::keyPressEvent(QKeyEvent* event) {
    const int key = event->key();
    const Qt::KeyboardModifiers cleanMods =
        event->modifiers() &
        (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier);

    if (key == Qt::Key_Escape) {
        event->accept();
        emit cancelRequested();
        return;
    }

    if ((key == Qt::Key_Return || key == Qt::Key_Enter) && cleanMods == Qt::ControlModifier) {
        event->accept();
        emit commitRequested();
        return;
    }

    // Plain Enter/Return, numpad Key_Enter, Shift+Enter, Ctrl+C/V/X/A/Z/Y, Backspace/Delete,
    // punctuation, and CJK IME keys stay strictly inside QPlainTextEdit.
    QPlainTextEdit::keyPressEvent(event);
}

void InlineTextEditor::updateAutoSize() {
    const QFontMetrics fm(font());
    const QString text = toPlainText();
    const QStringList lines = text.split(QLatin1Char('\n'));

    int maxLineW = kMinEditorWidth;
    for (const QString& line : lines) {
        maxLineW = std::max(maxLineW, fm.horizontalAdvance(line) + fm.maxWidth() + 8);
    }

    const int lineCount = std::max(1, static_cast<int>(lines.size()));
    const int contentH = static_cast<int>(std::ceil(lineCount * fm.lineSpacing())) + 6;

    const int maxAvailW = std::max(kMinEditorWidth, maxBoundsLogical_.right() - x() + 1);
    const int maxAvailH = std::max(fm.height() + 8, maxBoundsLogical_.bottom() - y() + 1);

    const int targetW = std::clamp(maxLineW + kFrameBorderPx * 2, kMinEditorWidth, maxAvailW);
    const int targetH = std::clamp(contentH + kFrameBorderPx * 2, fm.height() + 6, maxAvailH);
    resize(targetW, targetH);
}

} // namespace aidiediepaste::ui
