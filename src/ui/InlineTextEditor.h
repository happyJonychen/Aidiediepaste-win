#pragma once

#include "core/annotation/AnnotationTypes.h"

#include <QColor>
#include <QPlainTextEdit>
#include <QRect>
#include <QString>

namespace aidiediepaste::ui {

// Frameless transparent plain-text inline editor hosted directly on CaptureOverlayWidget.
// Handles Esc / Ctrl+Enter in keyPressEvent directly so CJK IME composition is never broken.
class InlineTextEditor final : public QPlainTextEdit {
    Q_OBJECT

public:
    InlineTextEditor(const QPoint& topLeftLogical,
                     const QRect& maxBoundsLogical,
                     const QColor& textColor,
                     int fontLogicalPixelSize,
                     QWidget* parent,
                     const QString& initialText = QString());

    void applyStyle(const QColor& textColor, int fontLogicalPixelSize);

    [[nodiscard]] QColor textColor() const noexcept { return textColor_; }
    [[nodiscard]] int fontLogicalPixelSize() const noexcept { return fontLogicalPixelSize_; }
    [[nodiscard]] QPoint textOriginInParent() const;

signals:
    void commitRequested();
    void cancelRequested();

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void alignToTextOrigin();
    void updateAutoSize();

    QPoint desiredTextOriginLogical_;
    QRect maxBoundsLogical_;
    QColor textColor_;
    int fontLogicalPixelSize_ = 18;
    bool alignedOnShow_ = false;
};

} // namespace aidiediepaste::ui
