#pragma once

#include "core/annotation/AnnotationTypes.h"
#include "core/i18n/TranslationCatalog.h"

#include <QHBoxLayout>
#include <QPointer>
#include <QRect>
#include <QWidget>

#include <vector>

class QScreen;

namespace aidiediepaste::ui {

class ActionTooltip;
class LocalizationManager;
class ToolbarIconButton;

// Floating compact pure icon-only action toolbar positioned near the active selection rectangle.
// Uses a theme-independent fixed-light QPainter surface and routes hover hints to ActionTooltip.
class CaptureActionBar final : public QWidget {
    Q_OBJECT

public:
    CaptureActionBar(LocalizationManager& localization,
                     ActionTooltip* tooltip = nullptr,
                     QWidget* parent = nullptr);

    void setActionTooltip(ActionTooltip* tooltip) noexcept { tooltip_ = tooltip; }
    [[nodiscard]] QHBoxLayout* extensionLayout() noexcept { return extensionLayout_; }

    void setActiveTool(core::AnnotationTool tool);
    void setUndoRedoState(bool canUndo, bool canRedo);

    void positionForSelection(const QRect& selectionLogicalInDesktop,
                              const QRect& monitorLogicalBounds,
                              QScreen* targetScreen);

signals:
    void activeToolChanged(core::AnnotationTool tool);
    void undoRequested();
    void redoRequested();
    void pinRequested();
    void ocrRequested();
    void scrollCaptureRequested();
    void copyRequested();
    void copyAsFileRequested();
    void saveRequested();
    void cancelRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void moveEvent(QMoveEvent* event) override;

private:
    struct LocalizedButtonEntry {
        ToolbarIconButton* button = nullptr;
        core::TextKey accessibleNameKey = core::TextKey::ActionUnknown;
        core::TextKey tooltipKey = core::TextKey::ActionUnknown;
    };

    [[nodiscard]] ToolbarIconButton* buttonAtLocalPos(const QPoint& pos) const;
    void onToolButtonClicked(core::AnnotationTool clickedTool);
    void syncToolButtonStates();
    void retranslateUi();

    LocalizationManager& localization_;
    QPointer<ActionTooltip> tooltip_;
    QHBoxLayout* extensionLayout_ = nullptr;
    core::AnnotationTool activeTool_ = core::AnnotationTool::None;

    ToolbarIconButton* boxButton_ = nullptr;
    ToolbarIconButton* arrowButton_ = nullptr;
    ToolbarIconButton* brushButton_ = nullptr;
    ToolbarIconButton* textButton_ = nullptr;
    ToolbarIconButton* mosaicButton_ = nullptr;
    ToolbarIconButton* eraserButton_ = nullptr;
    ToolbarIconButton* undoButton_ = nullptr;
    ToolbarIconButton* redoButton_ = nullptr;
    std::vector<ToolbarIconButton*> trackedButtons_;
    std::vector<LocalizedButtonEntry> localizedButtons_;
};

} // namespace aidiediepaste::ui
