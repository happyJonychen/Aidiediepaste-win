#pragma once

#include "core/hotkeys/HotkeyBinding.h"

#include <QDialog>

class QLabel;
class QPushButton;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::ui {

class HotkeyCoordinator;
class HotkeyInputWidget;

// Customizable global hotkey settings & portable config inspection dialog.
// Suspends active Win32 global hotkeys while open so recording bound keys never fires actions.
class SettingsDialog final : public QDialog {
    Q_OBJECT

public:
    SettingsDialog(core::AppSettings& settings,
                   HotkeyCoordinator& hotkeyCoordinator,
                   QWidget* parent = nullptr);
    ~SettingsDialog() override;

private:
    [[nodiscard]] core::HotkeyBindingSet currentUiBindings() const;
    void validateDraftLive();
    bool applyChanges();
    void resetDefaults();
    void openConfigFolder();
    void showStatus(const QString& text, bool isError);

    core::AppSettings& settings_;
    HotkeyCoordinator& hotkeyCoordinator_;

    HotkeyInputWidget* captureInput_ = nullptr;
    HotkeyInputWidget* pinClipboardInput_ = nullptr;
    HotkeyInputWidget* togglePinsInput_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QPushButton* applyButton_ = nullptr;
    QPushButton* okButton_ = nullptr;
};

} // namespace aidiediepaste::ui
