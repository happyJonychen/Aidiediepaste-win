#pragma once

#include "core/capture/FloatingUiPlacement.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QWidget>

namespace aidiediepaste::ui {

// Theme-independent, non-activating frameless hover tooltip shared by CaptureActionBar
// and AnnotationStyleBar. Uses a 700 ms initial dwell delay, smooth immediate switching
// between adjacent buttons once active, multi-monitor mixed-DPI clamping, and immediate
// dismissal on click / bar move / hide / session end.
class ActionTooltip final : public QWidget {
    Q_OBJECT

public:
    explicit ActionTooltip(QWidget* parent = nullptr);

    void requestForWidget(QWidget* anchor, const QString& text);
    void cancelPendingHover();
    void leaveHostBar();
    void dismissImmediately();

    [[nodiscard]] QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void showForPendingAnchor();

    QTimer delayTimer_;
    QElapsedTimer clock_;
    core::TooltipHoverState hoverState_;

    QPointer<QWidget> pendingAnchor_;
    QPointer<QWidget> activeAnchor_;
    QString pendingText_;
    QString text_;
};

} // namespace aidiediepaste::ui
