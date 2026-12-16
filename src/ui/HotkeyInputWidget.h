#pragma once

#include <QLineEdit>
#include <QString>

namespace aidiediepaste::ui {

// Single-combo global hotkey capture field.
// Supports F1-F24, A-Z, 0-9, PrintScreen (including key-release), Delete (bindable), Space,
// nav keys, and Ctrl/Alt/Shift/Win modifiers. Unmodified Backspace or Clear button clears it.
class HotkeyInputWidget final : public QLineEdit {
    Q_OBJECT

public:
    explicit HotkeyInputWidget(QWidget* parent = nullptr);

    void setHotkeyText(const QString& shortcut);
    [[nodiscard]] QString hotkeyText() const { return hotkeyText_; }
    void clearHotkey();

signals:
    void hotkeyChanged(const QString& shortcut);

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;

private:
    [[nodiscard]] static QString qtKeyToPrimaryName(int qtKey);
    void applyRecordedCombo(Qt::KeyboardModifiers modifiers, const QString& primaryKey);

    QString hotkeyText_;
};

} // namespace aidiediepaste::ui
