#pragma once

#include "core/hotkeys/HotkeyBinding.h"

#include <QString>
#include <Qt>

namespace aidiediepaste::ui {

[[nodiscard]] inline QString qtKeyReservedCaptureName(int qtKey) {
    switch (qtKey) {
    case Qt::Key_Escape:
        return QStringLiteral("Esc");
    case Qt::Key_Return:
    case Qt::Key_Enter:
        return QStringLiteral("Enter");
    case Qt::Key_Tab:
    case Qt::Key_Backtab:
        return QStringLiteral("Tab");
    case Qt::Key_Backspace:
        return QStringLiteral("Backspace");
    case Qt::Key_Delete:
        return QStringLiteral("Delete");
    default:
        return {};
    }
}

// Single source of truth mapping Qt key + modifiers to canonical in-capture shortcut primary key names,
// shared between HotkeyInputWidget (recording) and CaptureController (runtime matching).
[[nodiscard]] inline QString qtKeyToCapturePrimaryName(int qtKey, Qt::KeyboardModifiers mods) {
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
    case Qt::Key_Comma:
        return QStringLiteral(",");
    case Qt::Key_Period:
        return QStringLiteral(".");
    case Qt::Key_BracketLeft:
        return QStringLiteral("[");
    case Qt::Key_BracketRight:
        return QStringLiteral("]");
    case Qt::Key_Minus:
        return QStringLiteral("-");
    case Qt::Key_Equal:
        return QStringLiteral("=");
    case Qt::Key_Semicolon:
        return QStringLiteral(";");
    case Qt::Key_Apostrophe:
        return QStringLiteral("'");
    case Qt::Key_Slash:
        return QStringLiteral("/");
    case Qt::Key_QuoteLeft:
        return QStringLiteral("`");
    case Qt::Key_Left:
        return QStringLiteral("Left");
    case Qt::Key_Right:
        return QStringLiteral("Right");
    case Qt::Key_Up:
        return QStringLiteral("Up");
    case Qt::Key_Down:
        return QStringLiteral("Down");
    case Qt::Key_PageUp:
        return QStringLiteral("PageUp");
    case Qt::Key_PageDown:
        return QStringLiteral("PageDown");
    case Qt::Key_Home:
        return QStringLiteral("Home");
    case Qt::Key_End:
        return QStringLiteral("End");
    case Qt::Key_Space:
        return QStringLiteral("Space");
    case Qt::Key_Insert:
        return QStringLiteral("Insert");
    case Qt::Key_Pause:
        return QStringLiteral("Pause");
    default:
        break;
    }

    // Normalize US-layout shifted punctuation & digits when Shift is held so
    // Shift+, (Qt::Key_Less) and Shift+. (Qt::Key_Greater) record and match identically.
    if ((mods & Qt::ShiftModifier) != 0) {
        switch (qtKey) {
        case Qt::Key_Less:
            return QStringLiteral(",");
        case Qt::Key_Greater:
            return QStringLiteral(".");
        case Qt::Key_BraceLeft:
            return QStringLiteral("[");
        case Qt::Key_BraceRight:
            return QStringLiteral("]");
        case Qt::Key_Underscore:
            return QStringLiteral("-");
        case Qt::Key_Plus:
            return QStringLiteral("=");
        case Qt::Key_Colon:
            return QStringLiteral(";");
        case Qt::Key_QuoteDbl:
            return QStringLiteral("'");
        case Qt::Key_Question:
            return QStringLiteral("/");
        case Qt::Key_AsciiTilde:
            return QStringLiteral("`");
        case Qt::Key_Exclam:
            return QStringLiteral("1");
        case Qt::Key_At:
            return QStringLiteral("2");
        case Qt::Key_NumberSign:
            return QStringLiteral("3");
        case Qt::Key_Dollar:
            return QStringLiteral("4");
        case Qt::Key_Percent:
            return QStringLiteral("5");
        case Qt::Key_AsciiCircum:
            return QStringLiteral("6");
        case Qt::Key_Ampersand:
            return QStringLiteral("7");
        case Qt::Key_Asterisk:
            return QStringLiteral("8");
        case Qt::Key_ParenLeft:
            return QStringLiteral("9");
        case Qt::Key_ParenRight:
            return QStringLiteral("0");
        default:
            break;
        }
    }

    return {};
}

[[nodiscard]] inline bool matchesCaptureShortcut(const core::ParsedHotkey& binding,
                                                 int qtKey,
                                                 Qt::KeyboardModifiers rawMods) {
    if (!binding.valid || binding.empty) {
        return false;
    }

    const Qt::KeyboardModifiers cleanMods =
        rawMods & (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier);
    if ((cleanMods & Qt::MetaModifier) != 0) {
        return false;
    }

    const bool ctrl = (cleanMods & Qt::ControlModifier) != 0;
    const bool alt = (cleanMods & Qt::AltModifier) != 0;
    const bool shift = (cleanMods & Qt::ShiftModifier) != 0;
    if (ctrl != binding.ctrl || alt != binding.alt || shift != binding.shift) {
        return false;
    }

    const QString primary = qtKeyToCapturePrimaryName(qtKey, cleanMods);
    return !primary.isEmpty() && primary.toStdString() == binding.primaryKey;
}

} // namespace aidiediepaste::ui
