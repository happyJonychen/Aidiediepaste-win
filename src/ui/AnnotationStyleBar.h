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
    void setRecentCustomColors(const std::vector<core::RgbaColor>& colors);
    void setSelectedStrokeWidth(int widthLogicalPx);
    void setSelectedArrowLinePreset(core::ArrowLinePreset preset);
    void setSelectedTextFormat(core::TextFormatStyle format);
    void setSelectedFontSize(int fontSizeLogicalPx);
    void setSelectedMosaicShape(core::MosaicShape shape);
    void setSelectedMosaicBlockSize(int blockSizePx);
    void setSelectedMosaicBrushWidth(int brushWidthLogicalPx);
    void setSelectedEraserWidth(int widthLogicalPx);

    [[nodiscard]] bool hasOpenPopup() const noexcept;
    [[nodiscard]] bool isActivePopupSurface(const QObject* obj) const noexcept;
    [[nodiscard]] bool isActivePopupTrigger(const QObject* obj,
                                            const QEvent* event = nullptr) const noexcept;
    void closeActivePopup();
    void raiseActivePopup();

    [[nodiscard]] bool isNumericInputOpen() const noexcept;
    [[nodiscard]] bool isNumericInputWidget(const QObject* obj) const noexcept;
    void commitNumericInput();
    void cancelNumericInput();

    [[nodiscard]] bool isHexInputOpen() const noexcept;
    [[nodiscard]] bool isHexInputWidget(const QObject* obj) const noexcept;
    void commitHexInput(bool restoreFocus = false);
    void cancelHexInput(bool restoreFocus = false);

    [[nodiscard]] bool isPresetPopupOpen() const noexcept { return hasOpenPopup(); }
    void closePresetPopup() { closeActivePopup(); }

    void positionRelativeToActionBar(const QRect& actionBarGeometry,
                                     const QRect& monitorLogicalBounds,
                                     QScreen* targetScreen);

signals:
    void colorPreviewChanged(const QColor& color);
    void colorSelected(const QColor& color);
    void hexInputFinished();
    void eyedropperRequested();
    void strokeWidthSelected(int widthLogicalPx);
    void arrowLinePresetSelected(core::ArrowLinePreset preset);
    void textFormatChanged(core::TextFormatStyle format);
    void fontSizeSelected(int fontSizeLogicalPx);
    void numericInputFinished();
    void mosaicShapeSelected(core::MosaicShape shape);
    void mosaicBlockSizeSelected(int blockSizePx);
    void mosaicBrushWidthSelected(int brushWidthLogicalPx);
    void eraserWidthSelected(int widthLogicalPx);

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
    struct ManagedPopup {
        QPointer<QWidget> popup;
        QPointer<QAbstractButton> trigger;
    };

    void registerTooltipTarget(QWidget* widget, const QString& tooltipText);
    void updateTooltipText(QWidget* widget, const QString& tooltipText);
    void registerManagedPopup(QWidget* popup, QAbstractButton* trigger);
    [[nodiscard]] const TooltipBinding* tooltipTargetAtLocalPos(const QPoint& pos) const;
    [[nodiscard]] const TooltipBinding* tooltipBindingFor(const QObject* obj) const;
    [[nodiscard]] QScreen* resolveTargetScreen(const QPoint& globalAnchorCenter) const;
    void positionPopupBelowTrigger(QWidget* popup, QAbstractButton* trigger);
    void togglePresetPopup();
    void openPresetPopup();
    void toggleTextFormatPopup();
    void openTextFormatPopup();
    void toggleFontSizePopup();
    void openFontSizePopup();
    void openCustomFontSizeEditor();
    void closeNumericInputSilently();
    void toggleColorPalettePopup();
    void openColorPalettePopup();
    void openCustomHexColorEditor(const QRect& hexPillGlobalRect);
    void closeHexInputSilently();
    void updateSwatchStates();
    void updateOptionStates();
    void retranslateUi();

    LocalizationManager& localization_;
    QPointer<ActionTooltip> tooltip_;
    QPointer<QScreen> lastTargetScreen_;
    QRect lastMonitorLogicalBounds_;

    core::AnnotationTool activeTool_ = core::AnnotationTool::None;
    QColor selectedColor_{0xEF, 0x44, 0x44};
    std::vector<core::RgbaColor> recentCustomColors_;
    int selectedStrokeWidth_ = 4;
    core::ArrowLinePreset selectedArrowLinePreset_ = core::ArrowLinePreset::SolidArrow;
    core::TextFormatStyle selectedTextFormat_{};
    int selectedFontSize_ = core::kDefaultAnnotationFontSizePx;
    core::MosaicShape selectedMosaicShape_ = core::MosaicShape::Brush;
    int selectedMosaicBlockSize_ = 12;
    int selectedMosaicBrushWidth_ = 28;
    int selectedEraserWidth_ = core::kDefaultEraserDiameterPx;

    QWidget* arrowPresetGroup_ = nullptr;
    QWidget* colorGroup_ = nullptr;
    QWidget* strokeGroup_ = nullptr;
    QWidget* textFormatGroup_ = nullptr;
    QWidget* fontGroup_ = nullptr;
    QWidget* mosaicShapeGroup_ = nullptr;
    QWidget* mosaicBlockGroup_ = nullptr;
    QWidget* mosaicBrushGroup_ = nullptr;
    QWidget* eraserSizeGroup_ = nullptr;

    QWidget* sizeSectionLabel_ = nullptr;
    QWidget* fontSectionLabel_ = nullptr;
    QWidget* blockSectionLabel_ = nullptr;
    QWidget* brushWidthSectionLabel_ = nullptr;
    QWidget* eraserSizeSectionLabel_ = nullptr;
    QWidget* strokeValueReadout_ = nullptr;
    QWidget* mosaicBlockValueReadout_ = nullptr;
    QWidget* mosaicBrushValueReadout_ = nullptr;
    QWidget* eraserSizeValueReadout_ = nullptr;

    QAbstractButton* arrowPresetTrigger_ = nullptr;
    QPointer<QWidget> presetPopup_;
    QAbstractButton* textFormatTrigger_ = nullptr;
    QPointer<QWidget> textFormatPopup_;
    QAbstractButton* fontSizeDisplayBtn_ = nullptr;
    QAbstractButton* fontSizeDropdownTrigger_ = nullptr;
    QPointer<QWidget> fontSizePopup_;
    QPointer<QWidget> customFontSizeEditor_;
    QAbstractButton* customColorTrigger_ = nullptr;
    QPointer<QWidget> colorPalettePopup_;
    QPointer<QWidget> customHexColorEditor_;
    std::vector<ManagedPopup> managedPopups_;
    std::vector<SwatchEntry> colorSwatches_;
    std::vector<IntButtonEntry> strokeButtons_;
    std::vector<IntButtonEntry> blockButtons_;
    std::vector<IntButtonEntry> brushButtons_;
    std::vector<IntButtonEntry> eraserSizeButtons_;
    QAbstractButton* brushModeBtn_ = nullptr;
    QAbstractButton* rectModeBtn_ = nullptr;
    std::vector<TooltipBinding> tooltipBindings_;
};

} // namespace aidiediepaste::ui
