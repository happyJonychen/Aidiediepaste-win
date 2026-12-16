#pragma once

#include "core/annotation/AnnotationTypes.h"

#include <QHBoxLayout>
#include <QIcon>
#include <QRect>
#include <QWidget>

class QPushButton;
class QScreen;

namespace aidiediepaste::ui {

// Floating compact action toolbar positioned near the active selection rectangle.
// Hosts V1 annotation tools (Box/Arrow/Text/Mosaic + Undo/Redo) and output actions (Save/Cancel/Copy),
// with a clean extension slot preserved for M4 Pin.
class CaptureActionBar final : public QWidget {
    Q_OBJECT

public:
    explicit CaptureActionBar(QWidget* parent = nullptr);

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
    void copyRequested();
    void saveRequested();
    void cancelRequested();

private:
    enum class IconKind {
        Box,
        Arrow,
        Text,
        Mosaic,
        Undo,
        Redo,
        Pin,
    };

    [[nodiscard]] static QIcon makeToolIcon(IconKind kind);
    void onToolButtonClicked(core::AnnotationTool clickedTool);
    void syncToolButtonStates();

    QHBoxLayout* extensionLayout_ = nullptr;
    core::AnnotationTool activeTool_ = core::AnnotationTool::None;

    QPushButton* boxButton_ = nullptr;
    QPushButton* arrowButton_ = nullptr;
    QPushButton* textButton_ = nullptr;
    QPushButton* mosaicButton_ = nullptr;
    QPushButton* undoButton_ = nullptr;
    QPushButton* redoButton_ = nullptr;
};

} // namespace aidiediepaste::ui
