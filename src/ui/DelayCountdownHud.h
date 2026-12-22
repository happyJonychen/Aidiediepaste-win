#pragma once

#include <QPointer>
#include <QWidget>

class QLabel;
class QPaintEvent;
class QScreen;

namespace aidiediepaste::ui {

class LocalizationManager;

// Compact, theme-independent fixed-light floating countdown pill shown at the top-center of
// the cursor's current monitor during Delayed Capture.
// Strictly non-focus-stealing (Qt::WindowDoesNotAcceptFocus + WA_ShowWithoutActivating +
// Win32 WS_EX_NOACTIVATE) so open context menus, dropdowns, and tooltips stay open.
class DelayCountdownHud final : public QWidget {
    Q_OBJECT

public:
    explicit DelayCountdownHud(LocalizationManager& localization, QWidget* parent = nullptr);
    ~DelayCountdownHud() override = default;

    void setRemainingSeconds(int seconds);
    void positionTopCenterOnScreen(QScreen* targetScreen);

signals:
    void cancelRequested();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void updateStableGeometry();
    void retranslateUi();

    LocalizationManager& localization_;
    QPointer<QScreen> targetScreen_;

    QWidget* indicatorDot_ = nullptr;
    QLabel* countdownLabel_ = nullptr;
    QWidget* divider_ = nullptr;
    QWidget* cancelButton_ = nullptr;

    int remainingSeconds_ = 3;
};

} // namespace aidiediepaste::ui
