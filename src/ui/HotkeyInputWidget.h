#pragma once

#include <QLineEdit>
#include <QString>

namespace aidiediepaste::ui {

// Single-combo global hotkey capture field with explicit click-to-record state.
// Idle: displays the bound shortcut (or "Not set") and does NOT intercept key combos.
// Recording: entered only via explicit click (or unmodified Space when focused),
// intercepts shortcuts including PrintScreen and ShortcutOverride combos, and exits
// cleanly on recorded key, Esc, Tab, focus loss, hide, or window deactivation.
class HotkeyInputWidget final : public QLineEdit {
    Q_OBJECT

public:
    explicit HotkeyInputWidget(QWidget* parent = nullptr);

    void setHotkeyText(const QString& shortcut);
    [[nodiscard]] QString hotkeyText() const { return hotkeyText_; }
    void clearHotkey();

    [[nodiscard]] bool isRecording() const noexcept { return recording_; }
    void startRecording();
    void cancelRecording();

signals:
    void hotkeyChanged(const QString& shortcut);
    void recordingChanged(bool recording);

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

    QString hotkeyText_;
    bool recording_ = false;
};

} // namespace aidiediepaste::ui
