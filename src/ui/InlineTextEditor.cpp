#include "ui/InlineTextEditor.h"

#include <QFont>
#include <QFontMetrics>
#include <QKeyEvent>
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
                                   QWidget* parent)
    : QPlainTextEdit(parent),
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

    // Position so the viewport top-left lands on the clicked point (accounting for 1px dashed border).
    const int clampedX = std::clamp(topLeftLogical.x() - kFrameBorderPx,
                                    maxBoundsLogical_.left(),
                                    std::max(maxBoundsLogical_.left(),
                                             maxBoundsLogical_.right() - kMinEditorWidth));
    const int clampedY = std::clamp(topLeftLogical.y() - kFrameBorderPx,
                                    maxBoundsLogical_.top(),
                                    std::max(maxBoundsLogical_.top(),
                                             maxBoundsLogical_.bottom() - 24));
    move(clampedX, clampedY);

    applyStyle(textColor_, fontLogicalPixelSize_);
    connect(this, &QPlainTextEdit::textChanged, this, &InlineTextEditor::updateAutoSize);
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
    if (event->key() == Qt::Key_Escape) {
        event->accept();
        emit cancelRequested();
        return;
    }

    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
        (event->modifiers() & Qt::ControlModifier)) {
        event->accept();
        emit commitRequested();
        return;
    }

    // Standard editing keys (Enter newline, Ctrl+C/V/X/A/Z/Y, IME keys) stay in QPlainTextEdit.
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
