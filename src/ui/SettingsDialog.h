#pragma once

#include "core/hotkeys/HotkeyBinding.h"

#include <QDialog>

class QCheckBox;
class QCloseEvent;
class QEvent;
class QHideEvent;
class QLabel;
class QMouseEvent;
class QPushButton;
class QShowEvent;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::platform {
class IStartupManager;
}

namespace aidiediepaste::ui {

class HotkeyCoordinator;
class HotkeyInputWidget;

// Customizable global hotkey settings, optional per-user Launch at Startup,
// and portable config inspection dialog.
// Global hotkeys stay active while Settings is open and are suspended ONLY
// while a HotkeyInputWidget is actively recording a key combination.
class SettingsDialog final : public QDialog {
    Q_OBJECT

public:
    SettingsDialog(core::AppSettings& settings,
                   HotkeyCoordinator& hotkeyCoordinator,
                   platform::IStartupManager& startupManager,
                   QWidget* parent = nullptr);
    ~SettingsDialog() override;

protected:
    bool event(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    [[nodiscard]] core::HotkeyBindingSet currentUiBindings() const;
    [[nodiscard]] bool isAnyHotkeyRecording() const noexcept;
    void onHotkeyRecordingChanged(HotkeyInputWidget* source, bool recording);
    void syncHotkeySuspension();
    void cancelAllRecording();
    void refreshStartupUi();
    void validateDraftLive();
    bool applyChanges();
    void resetDefaults();
    void openConfigFolder();
    void showStatus(const QString& text, bool isError);

    core::AppSettings& settings_;
    HotkeyCoordinator& hotkeyCoordinator_;
    platform::IStartupManager& startupManager_;

    HotkeyInputWidget* captureInput_ = nullptr;
    HotkeyInputWidget* pinClipboardInput_ = nullptr;
    HotkeyInputWidget* togglePinsInput_ = nullptr;
    QLabel* statusLabel_ = nullptr;

    QCheckBox* startupCheckBox_ = nullptr;
    QLabel* startupNoteLabel_ = nullptr;
    bool initialStartupChecked_ = false;
    core::HotkeyBindingSet initialUiBindings_;

    QPushButton* applyButton_ = nullptr;
    QPushButton* okButton_ = nullptr;
};

} // namespace aidiediepaste::ui
