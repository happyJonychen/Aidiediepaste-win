#pragma once

#include <QLineEdit>
#include <QString>

namespace aidiediepaste::ui {

class LocalizationManager;

enum class HotkeyInputMode {
    Global,
    InCapture,
};

// Single-combo shortcut capture field with explicit click-to-record state.
// Supports both system-wide Global hotkeys and local InCapture shortcuts.
// Idle: displays the bound shortcut (or "Not set") and does NOT intercept key combos.
// Recording: entered only via explicit click (or unmodified Space when focused),
// intercepts shortcuts including PrintScreen (Global) and ShortcutOverride combos,
// and exits cleanly on recorded key, Esc, focus loss, hide, or window deactivation.
class HotkeyInputWidget final : public QLineEdit {
    Q_OBJECT

public:
    explicit HotkeyInputWidget(LocalizationManager& localization,
                               HotkeyInputMode mode = HotkeyInputMode::Global,
                               QWidget* parent = nullptr);

    [[nodiscard]] HotkeyInputMode mode() const noexcept { return mode_; }
    void retranslateUi();

    void setHotkeyText(const QString& shortcut);
    [[nodiscard]] QString hotkeyText() const { return hotkeyText_; }
    void clearHotkey();

    [[nodiscard]] bool isRecording() const noexcept { return recording_; }
    void startRecording();
    void cancelRecording();

signals:
    void hotkeyChanged(const QString& shortcut);
    void recordingChanged(bool recording);
    void invalidShortcutAttempted(const QString& message);

protected:
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;

private:
    [[nodiscard]] static QString qtKeyToPrimaryName(int qtKey);
    void applyRecordedCombo(Qt::KeyboardModifiers modifiers, const QString& primaryKey);

    LocalizationManager& localization_;
    HotkeyInputMode mode_ = HotkeyInputMode::Global;
    QString hotkeyText_;
    bool recording_ = false;
};

} // namespace aidiediepaste::ui
