#pragma once

#include <QImage>
#include <QRect>
#include <QWidget>

class QKeyEvent;
class QLabel;
class QPaintEvent;
class QPushButton;
class QScreen;

namespace aidiediepaste::ui {

class LocalizationManager;

enum class ScrollHudState {
    Starting,
    AutoScrolling,
    Paused,
    ManualScrolling,
    SlowDown,
    ReachedBottom,
    HeightCapReached,
};

// Theme-independent fixed-light external HUD shown beside the target scrolling region.
// Displays live stitched dimensions, mode/status feedback, a compact live vertical thumbnail,
// and Pause/Resume, Finish, and Cancel controls.
class ScrollCaptureHud final : public QWidget {
    Q_OBJECT

public:
    explicit ScrollCaptureHud(LocalizationManager& localization, QWidget* parent = nullptr);
    ~ScrollCaptureHud() override = default;

    void positionOutsideRegion(const QRect& targetLogicalDesktop,
                               const QRect& monitorLogicalBounds,
                               QScreen* targetScreen);

    void setState(ScrollHudState state);
    void updateProgress(int widthPx, int heightPx, const QImage& downsampledPreview);

signals:
    void togglePauseResumeRequested();
    void finishRequested();
    void cancelRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void updateStatusAndButtons();
    void updateDimensionsLabel();
    void retranslateUi();

    LocalizationManager& localization_;

    QLabel* titleLabel_ = nullptr;
    QLabel* dimensionsLabel_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QWidget* thumbnailView_ = nullptr;
    QPushButton* pauseResumeButton_ = nullptr;
    QPushButton* finishButton_ = nullptr;
    QPushButton* cancelButton_ = nullptr;

    ScrollHudState state_ = ScrollHudState::Starting;
    int stitchedWidthPx_ = 0;
    int stitchedHeightPx_ = 0;
};

} // namespace aidiediepaste::ui
