#pragma once

#include "core/hotkeys/HotkeyBinding.h"
#include "core/i18n/AppLanguage.h"
#include "platform/IStartupManager.h"

#include <QDialog>

#include <array>
#include <vector>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QEvent;
class QGroupBox;
class QHideEvent;
class QLabel;
class QMouseEvent;
class QPushButton;
class QShowEvent;
class QSpinBox;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::ui {

class HotkeyCoordinator;
class HotkeyInputWidget;
class LocalizationManager;

// Customizable global hotkey settings, in-capture shortcuts, UI language,
// optional per-user Launch at Startup, and portable config inspection dialog.
// Global hotkeys stay active while Settings is open and are suspended ONLY
// while a HotkeyInputWidget is actively recording a key combination.
class SettingsDialog final : public QDialog {
    Q_OBJECT

public:
    SettingsDialog(core::AppSettings& settings,
                   LocalizationManager& localization,
                   HotkeyCoordinator& hotkeyCoordinator,
                   platform::IStartupManager& startupManager,
                   QWidget* parent = nullptr);
    ~SettingsDialog() override;

signals:
    void captureShortcutsChanged(const core::CaptureShortcutSet& shortcuts);
    void captureDelayChanged(int delaySeconds);
    void checkForUpdatesRequested();

protected:
    bool event(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    [[nodiscard]] std::array<HotkeyInputWidget*, 6> allHotkeyInputs() const noexcept;
    [[nodiscard]] core::HotkeyBindingSet currentUiBindings() const;
    [[nodiscard]] core::CaptureShortcutSet currentUiCaptureShortcuts() const;
    [[nodiscard]] core::LanguagePreference selectedLanguagePreference() const;
    [[nodiscard]] bool isAnyHotkeyRecording() const noexcept;
    void onHotkeyRecordingChanged(HotkeyInputWidget* source, bool recording);
    void syncHotkeySuspension();
    void cancelAllRecording();
    void refreshStartupUi();
    void updateStartupNoteUi();
    void retranslateUi();
    void validateDraftLive();
    bool applyChanges();
    void resetDefaults();
    void openConfigFolder();
    void showStatus(const QString& text, bool isError);

    core::AppSettings& settings_;
    LocalizationManager& localization_;
    HotkeyCoordinator& hotkeyCoordinator_;
    platform::IStartupManager& startupManager_;

    QGroupBox* hotkeysGroup_ = nullptr;
    QGroupBox* captureShortcutsGroup_ = nullptr;
    QGroupBox* generalGroup_ = nullptr;
    QGroupBox* configGroup_ = nullptr;

    QLabel* captureRowLabel_ = nullptr;
    QLabel* delayedCaptureRowLabel_ = nullptr;
    QLabel* pinClipboardRowLabel_ = nullptr;
    QLabel* togglePinsRowLabel_ = nullptr;
    QLabel* historyPrevRowLabel_ = nullptr;
    QLabel* historyNextRowLabel_ = nullptr;
    QLabel* globalHintLabel_ = nullptr;
    QLabel* captureHintLabel_ = nullptr;
    QLabel* languageLabel_ = nullptr;
    QComboBox* languageCombo_ = nullptr;
    QLabel* captureDelayLabel_ = nullptr;
    QSpinBox* captureDelaySpinBox_ = nullptr;
    QLabel* cfgInfoLabel_ = nullptr;

    HotkeyInputWidget* captureInput_ = nullptr;
    HotkeyInputWidget* delayedCaptureInput_ = nullptr;
    HotkeyInputWidget* pinClipboardInput_ = nullptr;
    HotkeyInputWidget* togglePinsInput_ = nullptr;
    HotkeyInputWidget* historyPrevInput_ = nullptr;
    HotkeyInputWidget* historyNextInput_ = nullptr;
    std::vector<QPushButton*> clearButtons_;
    QLabel* statusLabel_ = nullptr;

    QCheckBox* startupCheckBox_ = nullptr;
    QLabel* startupNoteLabel_ = nullptr;
    QCheckBox* autoUpdateCheckBox_ = nullptr;
    QPushButton* checkNowButton_ = nullptr;
    platform::StartupQueryResult lastStartupQuery_;
    bool initialStartupChecked_ = false;
    bool initialAutoUpdateChecked_ = true;
    core::LanguagePreference initialLanguagePref_ = core::LanguagePreference::Auto;
    int initialDelaySeconds_ = 3;
    core::HotkeyBindingSet initialUiBindings_;
    core::CaptureShortcutSet initialUiCaptureShortcuts_;

    QPushButton* openCfgButton_ = nullptr;
    QPushButton* resetButton_ = nullptr;
    QPushButton* applyButton_ = nullptr;
    QPushButton* okButton_ = nullptr;
    QPushButton* cancelButton_ = nullptr;
};

} // namespace aidiediepaste::ui
