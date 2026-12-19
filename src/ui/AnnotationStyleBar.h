#pragma once

#include "core/annotation/AnnotationTypes.h"
#include "core/i18n/TranslationCatalog.h"

#include <QColor>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QWidget>

#include <vector>

class QAbstractButton;
class QScreen;

namespace aidiediepaste::ui {

class ActionTooltip;
class LocalizationManager;

// Floating style sub-bar shown alongside CaptureActionBar when an annotation tool is active.
// Uses the same theme-independent fixed-light QPainter surface and never steals keyboard focus
// so live color/font updates work seamlessly while InlineTextEditor / CJK IME is active.
class AnnotationStyleBar final : public QWidget {
    Q_OBJECT

public:
    AnnotationStyleBar(LocalizationManager& localization,
                       ActionTooltip* tooltip = nullptr,
                       QWidget* parent = nullptr);
    ~AnnotationStyleBar() override;

    void setActionTooltip(ActionTooltip* tooltip) noexcept { tooltip_ = tooltip; }

    void setActiveTool(core::AnnotationTool tool);
    void setSelectedColor(const QColor& color);
    void setSelectedStrokeWidth(int widthLogicalPx);
    void setSelectedArrowLinePreset(core::ArrowLinePreset preset);
    void setSelectedFontSize(int fontSizeLogicalPx);
    void setSelectedMosaicShape(core::MosaicShape shape);
    void setSelectedMosaicBlockSize(int blockSizePx);
    void setSelectedMosaicBrushWidth(int brushWidthLogicalPx);

    [[nodiscard]] bool isPresetPopupOpen() const noexcept;
    [[nodiscard]] bool isPresetPopupWidget(const QObject* obj) const noexcept;
    void closePresetPopup();

    void positionRelativeToActionBar(const QRect& actionBarGeometry,
                                     const QRect& monitorLogicalBounds,
                                     QScreen* targetScreen);

signals:
    void colorSelected(const QColor& color);
    void strokeWidthSelected(int widthLogicalPx);
    void arrowLinePresetSelected(core::ArrowLinePreset preset);
    void fontSizeSelected(int fontSizeLogicalPx);
    void mosaicShapeSelected(core::MosaicShape shape);
    void mosaicBlockSizeSelected(int blockSizePx);
    void mosaicBrushWidthSelected(int brushWidthLogicalPx);

protected:
    void paintEvent(QPaintEvent* event) override;
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void moveEvent(QMoveEvent* event) override;

private:
    struct SwatchEntry {
        QColor color;
        core::TextKey nameKey = core::TextKey::ColorRed;
        QAbstractButton* button = nullptr;
    };
    struct IntButtonEntry {
        int value = 0;
        QAbstractButton* button = nullptr;
    };
    struct TooltipBinding {
        QWidget* widget = nullptr;
        QString text;
    };

    void registerTooltipTarget(QWidget* widget, const QString& tooltipText);
    void updateTooltipText(QWidget* widget, const QString& tooltipText);
    [[nodiscard]] const TooltipBinding* tooltipTargetAtLocalPos(const QPoint& pos) const;
    [[nodiscard]] const TooltipBinding* tooltipBindingFor(const QObject* obj) const;
    void togglePresetPopup();
    void openPresetPopup();
    void updateSwatchStates();
    void updateOptionStates();
    void retranslateUi();

    LocalizationManager& localization_;
    QPointer<ActionTooltip> tooltip_;
    QPointer<QScreen> lastTargetScreen_;
    QRect lastMonitorLogicalBounds_;

    core::AnnotationTool activeTool_ = core::AnnotationTool::None;
    QColor selectedColor_{0xEF, 0x44, 0x44};
    int selectedStrokeWidth_ = 4;
    core::ArrowLinePreset selectedArrowLinePreset_ = core::ArrowLinePreset::SolidArrow;
    int selectedFontSize_ = 18;
    core::MosaicShape selectedMosaicShape_ = core::MosaicShape::Brush;
    int selectedMosaicBlockSize_ = 12;
    int selectedMosaicBrushWidth_ = 28;

    QWidget* arrowPresetGroup_ = nullptr;
    QWidget* colorGroup_ = nullptr;
    QWidget* strokeGroup_ = nullptr;
    QWidget* fontGroup_ = nullptr;
    QWidget* mosaicShapeGroup_ = nullptr;
    QWidget* mosaicBlockGroup_ = nullptr;
    QWidget* mosaicBrushGroup_ = nullptr;

    QWidget* sizeSectionLabel_ = nullptr;
    QWidget* fontSectionLabel_ = nullptr;
    QWidget* blockSectionLabel_ = nullptr;
    QWidget* brushWidthSectionLabel_ = nullptr;

    QAbstractButton* arrowPresetTrigger_ = nullptr;
    QPointer<QWidget> presetPopup_;
    std::vector<SwatchEntry> colorSwatches_;
    std::vector<IntButtonEntry> strokeButtons_;
    std::vector<IntButtonEntry> fontButtons_;
    std::vector<IntButtonEntry> blockButtons_;
    std::vector<IntButtonEntry> brushButtons_;
    QAbstractButton* brushModeBtn_ = nullptr;
    QAbstractButton* rectModeBtn_ = nullptr;
    std::vector<TooltipBinding> tooltipBindings_;
};

} // namespace aidiediepaste::ui
