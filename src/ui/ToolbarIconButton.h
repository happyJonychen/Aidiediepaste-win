#pragma once

#include <QAbstractButton>
#include <QString>

namespace aidiediepaste::ui {

enum class ToolbarIconKind {
    Box,
    Arrow,
    Brush,
    Text,
    Mosaic,
    Eraser,
    Undo,
    Redo,
    Pin,
    Ocr,
    ScrollCapture,
    Save,
    CopyAsFile,
    Cancel,
    Copy,
};

enum class ToolbarButtonRole {
    Normal,
    Danger,
    PrimaryConfirm,
};

// Custom-painted icon-only button for CaptureActionBar (32x32 logical px; 34x32 for PrimaryConfirm).
// Draws crisp DPR-aware monoline vector icons directly via QPainter using CaptureToolbarTheme
// with zero QPalette / native style dependence and zero text labels.
class ToolbarIconButton final : public QAbstractButton {
    Q_OBJECT

public:
    ToolbarIconButton(ToolbarIconKind kind,
                      const QString& accessibleName,
                      const QString& hoverTooltip,
                      ToolbarButtonRole role = ToolbarButtonRole::Normal,
                      QWidget* parent = nullptr);

    [[nodiscard]] const QString& hoverTooltip() const noexcept { return hoverTooltip_; }
    [[nodiscard]] ToolbarIconKind iconKind() const noexcept { return kind_; }
    void setLabels(const QString& accessibleName, const QString& hoverTooltip) {
        setAccessibleName(accessibleName);
        hoverTooltip_ = hoverTooltip;
    }

    [[nodiscard]] QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void changeEvent(QEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    static void drawIcon(QPainter& painter,
                         ToolbarIconKind kind,
                         const QRectF& iconRect,
                         const QColor& fg,
                         bool disabled);

    ToolbarIconKind kind_;
    ToolbarButtonRole role_;
    QString hoverTooltip_;
    bool hovered_ = false;
};

} // namespace aidiediepaste::ui
