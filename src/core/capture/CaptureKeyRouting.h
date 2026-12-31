#pragma once

namespace aidiediepaste::core {

enum class CaptureKeyEventTarget {
    InlineTextWidget,      // InlineTextEditor or any descendant widget (e.g. viewport)
    InlineTextHostWindow,  // Backing QWindow (QWidgetWindow) of the overlay hosting InlineTextEditor
    InlineTextHostOverlay, // Hosting CaptureOverlayWidget (e.g. propagated ignored key)
    StyleBarNumericInput,  // Custom font-size QLineEdit or its backing QWidgetWindow*
    StyleBarHexInput,      // Custom hex-color QLineEdit or its backing QWidgetWindow*
    OcrPanelWidget,        // CaptureOcrPanel QWidgetWindow* (Pass 1) or panel/editor QWidget* (Pass 2)
    OtherCaptureObject,    // Secondary monitor overlay/window, toolbar, or other object
};

enum class CaptureKeyRouteDecision {
    PassToWidget,                   // Return false from eventFilter; let Qt/editor/IME handle it
    RestoreFocusAndPassToWindow,    // Restore focus to InlineTextEditor, then return false
    ConsumeWithoutAction,           // Return true from eventFilter; block capture shortcuts
    CancelInlineText,               // Cancel active InlineTextEditor only (stay in capture)
    CommitInlineText,               // Commit active InlineTextEditor only (stay in capture)
    RestoreFocusAndForwardToEditor, // Restore focus to editor and forward once (Pass 1 only)
    CommitStyleBarNumericInput,     // Commit active custom font-size input only (stay in capture)
    CancelStyleBarNumericInput,     // Cancel active custom font-size input only (stay in capture)
    CommitStyleBarHexInput,         // Commit active custom hex-color input only (stay in capture)
    CancelStyleBarHexInput,         // Cancel active custom hex-color input only (stay in capture)
    CancelEyedropper,               // Cancel active screen eyedropper only (return to Adjusting)
    CloseOcrPanel,                  // Close CaptureOcrPanel only (keep capture session open)
    HandleCaptureShortcuts,         // No modal input active -> capture shortcuts
};

struct InlineTextKeyRoutingInput {
    bool hasActiveInlineText = false;
    bool inlineTextHasFocus = false;
    CaptureKeyEventTarget target = CaptureKeyEventTarget::OtherCaptureObject;
    bool isEscape = false;
    bool isReturnOrEnter = false;
    bool isCtrlOnly = false;
    bool hasActiveStyleBarNumericInput = false;
    bool hasActiveStyleBarHexInput = false;
    bool hasActiveOcrPanel = false;
    bool hasActiveOcrPanelPopup = false;
    bool hasActiveEyedropper = false;
};

// Pure key-routing policy for CaptureController::eventFilter(QEvent::KeyPress).
// Hard invariant: NEVER returns HandleCaptureShortcuts while hasActiveStyleBarNumericInput,
// hasActiveStyleBarHexInput, or hasActiveInlineText is true, or when keys target CaptureOcrPanel.
[[nodiscard]] constexpr CaptureKeyRouteDecision routeCaptureKeyPress(
    const InlineTextKeyRoutingInput& in) noexcept {
    if (in.hasActiveStyleBarHexInput) {
        if (in.target == CaptureKeyEventTarget::StyleBarHexInput) {
            return CaptureKeyRouteDecision::PassToWidget;
        }
        if (in.isEscape) {
            return CaptureKeyRouteDecision::CancelStyleBarHexInput;
        }
        if (in.isReturnOrEnter) {
            return CaptureKeyRouteDecision::CommitStyleBarHexInput;
        }
        return CaptureKeyRouteDecision::ConsumeWithoutAction;
    }

    if (in.hasActiveStyleBarNumericInput) {
        if (in.target == CaptureKeyEventTarget::StyleBarNumericInput) {
            return CaptureKeyRouteDecision::PassToWidget;
        }
        if (in.isEscape) {
            return CaptureKeyRouteDecision::CancelStyleBarNumericInput;
        }
        if (in.isReturnOrEnter) {
            return CaptureKeyRouteDecision::CommitStyleBarNumericInput;
        }
        return CaptureKeyRouteDecision::ConsumeWithoutAction;
    }

    if (in.hasActiveEyedropper) {
        if (in.isEscape) {
            return CaptureKeyRouteDecision::CancelEyedropper;
        }
        return CaptureKeyRouteDecision::HandleCaptureShortcuts;
    }

    if (!in.hasActiveInlineText) {
        if (in.hasActiveOcrPanel) {
            if (in.hasActiveOcrPanelPopup) {
                return CaptureKeyRouteDecision::PassToWidget;
            }
            if (in.isEscape) {
                return CaptureKeyRouteDecision::CloseOcrPanel;
            }
            if (in.target == CaptureKeyEventTarget::OcrPanelWidget) {
                return CaptureKeyRouteDecision::PassToWidget;
            }
        }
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
    case CaptureKeyEventTarget::StyleBarNumericInput:
    case CaptureKeyEventTarget::StyleBarHexInput:
    case CaptureKeyEventTarget::OcrPanelWidget:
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

// Pure mouse-press routing policy for CaptureController::eventFilter(QEvent::MouseButtonPress)
// when an AnnotationStyleBar dropdown popup is open. Accounts for Qt 6 Pass-1 QWidgetWindow*
// delivery preceding Pass-2 QWidget* delivery on top-level windows.
enum class CapturePopupMouseTarget {
    PopupSurface,      // Active popup QWidgetWindow* (Pass 1) or popup QWidget* / descendant (Pass 2)
    ActiveTrigger,     // Active popup trigger button (Pass 2) or styleBar QWidgetWindow* hit on trigger (Pass 1)
    OverlayCanvas,     // CaptureOverlayWidget QWidgetWindow* (Pass 1) or overlay QWidget* / descendant (Pass 2)
    OtherToolbarOrApp, // Other styleBar button, CaptureActionBar, or any other object
};

enum class CapturePopupMouseDecision {
    NoPopupOpen,           // No popup open -> pass through without action
    KeepPopupAndPass,      // Inside popup or its toggle trigger -> keep open & deliver event normally
    DismissAndAbsorb,      // Canvas click -> dismiss popup and absorb press (no stray stroke / deselect)
    DismissAndPassThrough, // Other toolbar/style control -> dismiss popup and let click execute
};

[[nodiscard]] constexpr CapturePopupMouseDecision routeCapturePopupMousePress(
    bool hasOpenPopup,
    CapturePopupMouseTarget target) noexcept {
    if (!hasOpenPopup) {
        return CapturePopupMouseDecision::NoPopupOpen;
    }

    switch (target) {
    case CapturePopupMouseTarget::PopupSurface:
    case CapturePopupMouseTarget::ActiveTrigger:
        return CapturePopupMouseDecision::KeepPopupAndPass;
    case CapturePopupMouseTarget::OverlayCanvas:
        return CapturePopupMouseDecision::DismissAndAbsorb;
    case CapturePopupMouseTarget::OtherToolbarOrApp:
        return CapturePopupMouseDecision::DismissAndPassThrough;
    }

    return CapturePopupMouseDecision::DismissAndPassThrough;
}

} // namespace aidiediepaste::core
