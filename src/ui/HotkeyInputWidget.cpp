#include "ui/HotkeyInputWidget.h"

#include "core/hotkeys/HotkeyBinding.h"

#include <QColor>
#include <QEvent>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QRectF>
#include <QStringList>

namespace aidiediepaste::ui {

HotkeyInputWidget::HotkeyInputWidget(QWidget* parent)
    : QLineEdit(parent) {
    setReadOnly(true);
    setPlaceholderText(QStringLiteral("Not set"));
    setAlignment(Qt::AlignCenter);
    setMinimumWidth(220);
    setCursor(Qt::PointingHandCursor);
    setContextMenuPolicy(Qt::NoContextMenu);
    setToolTip(QStringLiteral("Click to record a new shortcut"));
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

    if (recording_) {
        cancelRecording();
    } else {
        setText(hotkeyText_);
    }
}

void HotkeyInputWidget::clearHotkey() {
    const bool wasEmpty = hotkeyText_.isEmpty();
    hotkeyText_.clear();
    if (recording_) {
        cancelRecording();
    } else {
        setText(QString());
    }
    if (!wasEmpty) {
        emit hotkeyChanged(hotkeyText_);
    }
}

void HotkeyInputWidget::startRecording() {
    if (recording_) {
        return;
    }
    recording_ = true;
    setText(QStringLiteral("Press shortcut... (Esc to cancel)"));
    deselect();
    setToolTip(QStringLiteral("Press a key combination, or press Esc to cancel"));
    update();
    emit recordingChanged(true);
}

void HotkeyInputWidget::cancelRecording() {
    if (!recording_) {
        return;
    }
    recording_ = false;
    setText(hotkeyText_);
    deselect();
    setToolTip(QStringLiteral("Click to record a new shortcut"));
    update();
    emit recordingChanged(false);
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
        const bool changed = (hotkeyText_ != normalized);
        hotkeyText_ = normalized;
        // Exit recording immediately, even if the user re-recorded the same binding.
        cancelRecording();
        if (changed) {
            emit hotkeyChanged(hotkeyText_);
        }
    }
}

bool HotkeyInputWidget::event(QEvent* event) {
    if (event != nullptr) {
        if (event->type() == QEvent::ShortcutOverride && recording_) {
            const auto* keyEvent = static_cast<const QKeyEvent*>(event);
            const int key = keyEvent->key();
            if (key != Qt::Key_Tab && key != Qt::Key_Backtab) {
                // Prevent QDialog mnemonics (Alt+A/Alt+C) and QLineEdit shortcuts (Ctrl+C/Ctrl+A)
                // from swallowing key combos while actively recording.
                event->accept();
                return true;
            }
        } else if (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide) {
            cancelRecording();
        }
    }
    return QLineEdit::event(event);
}

void HotkeyInputWidget::paintEvent(QPaintEvent* event) {
    QLineEdit::paintEvent(event);
    if (!recording_) {
        return;
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(0x25, 0x63, 0xEB), 2.0));
    painter.drawRoundedRect(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0), 3.0, 3.0);
}

void HotkeyInputWidget::mousePressEvent(QMouseEvent* event) {
    if (event != nullptr && event->button() == Qt::LeftButton) {
        setFocus(Qt::MouseFocusReason);
        startRecording();
        event->accept();
        return;
    }
    QLineEdit::mousePressEvent(event);
}

void HotkeyInputWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event != nullptr && event->button() == Qt::LeftButton) {
        setFocus(Qt::MouseFocusReason);
        startRecording();
        event->accept();
        return;
    }
    QLineEdit::mouseDoubleClickEvent(event);
}

void HotkeyInputWidget::mouseMoveEvent(QMouseEvent* event) {
    // Suppress drag text-selection highlights inside this read-only shortcut recorder.
    if (event != nullptr && (event->buttons() & Qt::LeftButton)) {
        event->accept();
        return;
    }
    QLineEdit::mouseMoveEvent(event);
}

void HotkeyInputWidget::focusOutEvent(QFocusEvent* event) {
    cancelRecording();
    QLineEdit::focusOutEvent(event);
}

void HotkeyInputWidget::keyPressEvent(QKeyEvent* event) {
    const int key = event->key();
    const Qt::KeyboardModifiers mods =
        event->modifiers() &
        (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier);

    if (!recording_) {
        // Explicit keyboard trigger while focused and idle; Tab/Esc/Enter keep dialog defaults.
        if (key == Qt::Key_Space && mods == Qt::NoModifier) {
            startRecording();
            event->accept();
            return;
        }
        QLineEdit::keyPressEvent(event);
        return;
    }

    // Ignore pure modifier presses until a primary key is pressed.
    if (key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt ||
        key == Qt::Key_Meta || key == Qt::Key_AltGr) {
        event->accept();
        return;
    }

    // Esc cancels recording ONLY and keeps SettingsDialog open.
    if (key == Qt::Key_Escape) {
        cancelRecording();
        event->accept();
        return;
    }

    // Tab / Backtab cancel recording and allow standard focus navigation.
    if (key == Qt::Key_Tab || key == Qt::Key_Backtab) {
        cancelRecording();
        QLineEdit::keyPressEvent(event);
        return;
    }

    // Ignore Enter/Return while recording so it never prematurely submits SettingsDialog.
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        event->accept();
        return;
    }

    // Unmodified Backspace clears the shortcut and exits recording (Delete remains bindable).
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
    if (recording_ && event->key() == Qt::Key_Print) {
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
