#pragma once

namespace aidiediepaste::core {

enum class CaptureKeyEventTarget {
    InlineTextWidget,      // InlineTextEditor or any descendant widget (e.g. viewport)
    InlineTextHostWindow,  // Backing QWindow (QWidgetWindow) of the overlay hosting InlineTextEditor
    InlineTextHostOverlay, // Hosting CaptureOverlayWidget (e.g. propagated ignored key)
    OtherCaptureObject,    // Secondary monitor overlay/window, toolbar, or other object
};

enum class CaptureKeyRouteDecision {
    PassToWidget,                   // Return false from eventFilter; let Qt/editor/IME handle it
    RestoreFocusAndPassToWindow,    // Restore focus to InlineTextEditor, then return false
    ConsumeWithoutAction,           // Return true from eventFilter; block capture shortcuts
    CancelInlineText,               // Cancel active InlineTextEditor only (stay in capture)
    CommitInlineText,               // Commit active InlineTextEditor only (stay in capture)
    RestoreFocusAndForwardToEditor, // Restore focus to editor and forward once (Pass 1 only)
    HandleCaptureShortcuts,         // No InlineTextEditor active -> process capture-level shortcuts
};

struct InlineTextKeyRoutingInput {
    bool hasActiveInlineText = false;
    bool inlineTextHasFocus = false;
    CaptureKeyEventTarget target = CaptureKeyEventTarget::OtherCaptureObject;
    bool isEscape = false;
    bool isReturnOrEnter = false;
    bool isCtrlOnly = false;
};

// Pure key-routing policy for CaptureController::eventFilter(QEvent::KeyPress).
// Hard invariant: NEVER returns HandleCaptureShortcuts while hasActiveInlineText is true.
[[nodiscard]] constexpr CaptureKeyRouteDecision routeCaptureKeyPress(
    const InlineTextKeyRoutingInput& in) noexcept {
    if (!in.hasActiveInlineText) {
        return CaptureKeyRouteDecision::HandleCaptureShortcuts;
    }

    switch (in.target) {
    case CaptureKeyEventTarget::InlineTextWidget:
        return CaptureKeyRouteDecision::PassToWidget;
    case CaptureKeyEventTarget::InlineTextHostWindow:
        return in.inlineTextHasFocus ? CaptureKeyRouteDecision::PassToWidget
                                     : CaptureKeyRouteDecision::RestoreFocusAndPassToWindow;
    case CaptureKeyEventTarget::InlineTextHostOverlay:
        return CaptureKeyRouteDecision::ConsumeWithoutAction;
    case CaptureKeyEventTarget::OtherCaptureObject:
        if (in.isEscape) {
            return CaptureKeyRouteDecision::CancelInlineText;
        }
        if (in.isReturnOrEnter && in.isCtrlOnly) {
            return CaptureKeyRouteDecision::CommitInlineText;
        }
        return CaptureKeyRouteDecision::RestoreFocusAndForwardToEditor;
    }

    return CaptureKeyRouteDecision::ConsumeWithoutAction;
}

// Enter / Return commits Copy to Clipboard ONLY when InlineTextEditor is closed,
// the capture session is in Adjusting with a valid selection, and no Ctrl/Alt/Shift modifier is held.
[[nodiscard]] constexpr bool shouldCommitCopyOnEnter(bool hasActiveInlineText,
                                                     bool isAdjustingWithSelection,
                                                     bool isReturnOrEnter,
                                                     bool hasModifiers) noexcept {
    return !hasActiveInlineText && isAdjustingWithSelection && isReturnOrEnter && !hasModifiers;
}

} // namespace aidiediepaste::core
