#include "ui/HotkeyInputWidget.h"

#include "core/hotkeys/HotkeyBinding.h"

#include <QKeyEvent>
#include <QStringList>

namespace aidiediepaste::ui {

HotkeyInputWidget::HotkeyInputWidget(QWidget* parent)
    : QLineEdit(parent) {
    setReadOnly(true);
    setPlaceholderText(QStringLiteral("Press shortcut... (Not set)"));
    setAlignment(Qt::AlignCenter);
    setMinimumWidth(170);
}

void HotkeyInputWidget::setHotkeyText(const QString& shortcut) {
    const auto parsed = core::parseAndNormalizeHotkey(shortcut.toStdString());
    if (parsed.valid && !parsed.empty) {
        hotkeyText_ = QString::fromStdString(parsed.canonicalText);
    } else if (shortcut.trimmed().isEmpty()) {
        hotkeyText_.clear();
    } else {
        hotkeyText_ = shortcut.trimmed();
    }
    setText(hotkeyText_);
}

void HotkeyInputWidget::clearHotkey() {
    if (hotkeyText_.isEmpty()) {
        return;
    }
    hotkeyText_.clear();
    setText(QString());
    emit hotkeyChanged(hotkeyText_);
}

QString HotkeyInputWidget::qtKeyToPrimaryName(int qtKey) {
    if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z) {
        return QString(QChar('A' + (qtKey - Qt::Key_A)));
    }
    if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9) {
        return QString(QChar('0' + (qtKey - Qt::Key_0)));
    }
    if (qtKey >= Qt::Key_F1 && qtKey <= Qt::Key_F24) {
        return QStringLiteral("F%1").arg(1 + (qtKey - Qt::Key_F1));
    }
    switch (qtKey) {
    case Qt::Key_Print:
        return QStringLiteral("PrintScreen");
    case Qt::Key_Space:
        return QStringLiteral("Space");
    case Qt::Key_Insert:
        return QStringLiteral("Insert");
    case Qt::Key_Delete:
        return QStringLiteral("Delete");
    case Qt::Key_Home:
        return QStringLiteral("Home");
    case Qt::Key_End:
        return QStringLiteral("End");
    case Qt::Key_PageUp:
        return QStringLiteral("PageUp");
    case Qt::Key_PageDown:
        return QStringLiteral("PageDown");
    case Qt::Key_Pause:
        return QStringLiteral("Pause");
    default:
        return {};
    }
}

void HotkeyInputWidget::applyRecordedCombo(Qt::KeyboardModifiers modifiers,
                                           const QString& primaryKey) {
    if (primaryKey.isEmpty()) {
        return;
    }

    QStringList parts;
    if (modifiers & Qt::ControlModifier) {
        parts << QStringLiteral("Ctrl");
    }
    if (modifiers & Qt::AltModifier) {
        parts << QStringLiteral("Alt");
    }
    if (modifiers & Qt::ShiftModifier) {
        parts << QStringLiteral("Shift");
    }
    if (modifiers & Qt::MetaModifier) {
        parts << QStringLiteral("Win");
    }
    parts << primaryKey;

    const auto parsed = core::parseAndNormalizeHotkey(parts.join(QLatin1Char('+')).toStdString());
    if (parsed.valid && !parsed.empty) {
        const QString normalized = QString::fromStdString(parsed.canonicalText);
        if (hotkeyText_ != normalized) {
            hotkeyText_ = normalized;
            setText(hotkeyText_);
            emit hotkeyChanged(hotkeyText_);
        }
    }
}

void HotkeyInputWidget::keyPressEvent(QKeyEvent* event) {
    const int key = event->key();
    const Qt::KeyboardModifiers mods =
        event->modifiers() &
        (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier);

    // Ignore pure modifier presses until a primary key is pressed.
    if (key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt ||
        key == Qt::Key_Meta || key == Qt::Key_AltGr) {
        event->accept();
        return;
    }

    // Tab / Escape keep standard dialog navigation / cancel behavior.
    if (key == Qt::Key_Tab || key == Qt::Key_Backtab || key == Qt::Key_Escape) {
        QLineEdit::keyPressEvent(event);
        return;
    }

    // Unmodified Backspace clears the shortcut (Delete remains freely bindable!).
    if (key == Qt::Key_Backspace && mods == Qt::NoModifier) {
        clearHotkey();
        event->accept();
        return;
    }

    const QString primary = qtKeyToPrimaryName(key);
    if (!primary.isEmpty()) {
        applyRecordedCombo(mods, primary);
        event->accept();
        return;
    }

    event->accept();
}

void HotkeyInputWidget::keyReleaseEvent(QKeyEvent* event) {
    // Windows often delivers PrintScreen only on WM_KEYUP / keyReleaseEvent.
    if (event->key() == Qt::Key_Print) {
        const Qt::KeyboardModifiers mods =
            event->modifiers() &
            (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier);
        applyRecordedCombo(mods, QStringLiteral("PrintScreen"));
        event->accept();
        return;
    }
    QLineEdit::keyReleaseEvent(event);
}

} // namespace aidiediepaste::ui
