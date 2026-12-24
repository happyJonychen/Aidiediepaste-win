#pragma once

#include "core/hotkeys/HotkeyBinding.h"
#include "core/i18n/AppLanguage.h"
#include "core/translation/TranslationTypes.h"
#include "platform/IStartupManager.h"
#include "platform/ITranslationService.h"

#include <QDialog>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QEvent;
class QGroupBox;
class QHideEvent;
class QLabel;
class QLineEdit;
class QMouseEvent;
class QPushButton;
class QShowEvent;
class QSpinBox;
class QStackedWidget;
class QTabWidget;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::platform {
class ISecretProtector;
}

namespace aidiediepaste::ui {

class HotkeyCoordinator;
class HotkeyInputWidget;
class LocalizationManager;

// Two-tab settings dialog:
// - Tab 0 (General & Hotkeys): Global hotkeys, in-capture shortcuts, UI language,
//   default capture delay, optional per-user Launch at Startup, update checks, portable config.
// - Tab 1 (Translation): Multi-provider BYOK / local translation configuration with
//   Windows DPAPI secret encryption, model discovery, and async connection testing.
// Global hotkeys stay active while Settings is open and are suspended ONLY
// while a HotkeyInputWidget is actively recording a key combination.
class SettingsDialog final : public QDialog {
    Q_OBJECT

public:
    enum class SettingsTab {
        GeneralAndHotkeys = 0,
        Translation = 1,
    };

    SettingsDialog(core::AppSettings& settings,
                   LocalizationManager& localization,
                   HotkeyCoordinator& hotkeyCoordinator,
                   platform::IStartupManager& startupManager,
                   platform::ISecretProtector& secretProtector,
                   platform::ITranslationService& translationService,
                   QWidget* parent = nullptr);
    ~SettingsDialog() override;

    void selectTab(SettingsTab tab);

signals:
    void captureShortcutsChanged(const core::CaptureShortcutSet& shortcuts);
    void captureDelayChanged(int delaySeconds);
    void checkForUpdatesRequested();
    void translationSettingsChanged();

protected:
    bool event(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    struct SecretRowWidgets {
        QLineEdit* edit = nullptr;
        QPushButton* toggleBtn = nullptr;
    };

    [[nodiscard]] std::array<HotkeyInputWidget*, 6> allHotkeyInputs() const noexcept;
    [[nodiscard]] core::HotkeyBindingSet currentUiBindings() const;
    [[nodiscard]] core::CaptureShortcutSet currentUiCaptureShortcuts() const;
    [[nodiscard]] core::LanguagePreference selectedLanguagePreference() const;
    [[nodiscard]] core::TranslationProvider selectedTranslationProvider() const;
    [[nodiscard]] core::OpenAiPreset selectedOpenAiPreset() const;
    [[nodiscard]] core::TranslationTargetLanguage selectedTranslationTargetLanguage() const;
    [[nodiscard]] bool isAnyHotkeyRecording() const noexcept;

    QWidget* buildGeneralHotkeysTab();
    QWidget* buildTranslationTab();
    SecretRowWidgets makeSecretRow(QWidget* parentGroup);

    void onHotkeyRecordingChanged(HotkeyInputWidget* source, bool recording);
    void syncHotkeySuspension();
    void cancelAllRecording();
    void refreshStartupUi();
    void updateStartupNoteUi();

    void loadTranslationSettingsFromStore();
    void populateProviderAndPresetCombos();
    void onProviderActivated(int index);
    void onOpenAiPresetActivated(int index);
    void updateOpenAiApiKeyPlaceholder();
    void updateSecretToggleLabels();
    [[nodiscard]] core::TranslationStoredSettings buildStoredTranslationDraft(
        bool& outChanged) const;
    [[nodiscard]] platform::TranslationRequest buildLiveTestRequest(
        std::uint64_t generation,
        bool& outConfigured) const;
    void onRefreshModelsClicked();
    void handleModelsFetched(std::uint64_t generation, platform::ModelsFetchResult result);
    void onTestConnectionClicked();
    void handleTestConnectionFinished(std::uint64_t generation, platform::TranslationResult result);
    void cancelTranslationAsyncTasks();
    void showTranslationFeedback(const QString& text, bool isError);
    void clearTranslationFeedback();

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
    platform::ISecretProtector& secretProtector_;
    platform::ITranslationService& translationService_;

    QTabWidget* tabWidget_ = nullptr;

    // Tab 0: General & Hotkeys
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

    QCheckBox* startupCheckBox_ = nullptr;
    QLabel* startupNoteLabel_ = nullptr;
    QCheckBox* autoUpdateCheckBox_ = nullptr;
    QPushButton* checkNowButton_ = nullptr;
    QPushButton* openCfgButton_ = nullptr;

    platform::StartupQueryResult lastStartupQuery_;
    bool initialStartupChecked_ = false;
    bool initialAutoUpdateChecked_ = true;
    core::LanguagePreference initialLanguagePref_ = core::LanguagePreference::Auto;
    int initialDelaySeconds_ = 3;
    core::HotkeyBindingSet initialUiBindings_;
    core::CaptureShortcutSet initialUiCaptureShortcuts_;

    // Tab 1: Translation
    QGroupBox* translationEngineGroup_ = nullptr;
    QGroupBox* translationCredentialsGroup_ = nullptr;
    QLabel* providerRowLabel_ = nullptr;
    QComboBox* providerCombo_ = nullptr;
    QLabel* targetLangRowLabel_ = nullptr;
    QComboBox* targetLangCombo_ = nullptr;
    QStackedWidget* providerStack_ = nullptr;

    QLabel* openAiPresetRowLabel_ = nullptr;
    QComboBox* openAiPresetCombo_ = nullptr;
    QLabel* openAiBaseUrlRowLabel_ = nullptr;
    QLineEdit* openAiBaseUrlEdit_ = nullptr;
    QLabel* openAiApiKeyRowLabel_ = nullptr;
    QLineEdit* openAiApiKeyEdit_ = nullptr;
    QPushButton* openAiApiKeyToggle_ = nullptr;
    QLabel* openAiModelRowLabel_ = nullptr;
    QComboBox* openAiModelCombo_ = nullptr;
    QPushButton* refreshModelsButton_ = nullptr;

    QLabel* youdaoAppKeyRowLabel_ = nullptr;
    QLineEdit* youdaoAppKeyEdit_ = nullptr;
    QLabel* youdaoAppSecretRowLabel_ = nullptr;
    QLineEdit* youdaoAppSecretEdit_ = nullptr;
    QPushButton* youdaoAppSecretToggle_ = nullptr;

    QLabel* baiduAppIdRowLabel_ = nullptr;
    QLineEdit* baiduAppIdEdit_ = nullptr;
    QLabel* baiduSecretKeyRowLabel_ = nullptr;
    QLineEdit* baiduSecretKeyEdit_ = nullptr;
    QPushButton* baiduSecretKeyToggle_ = nullptr;

    QLabel* deepLAuthKeyRowLabel_ = nullptr;
    QLineEdit* deepLAuthKeyEdit_ = nullptr;
    QPushButton* deepLAuthKeyToggle_ = nullptr;
    QLabel* deepLHintLabel_ = nullptr;

    QPushButton* testConnectionButton_ = nullptr;
    QLabel* translationFeedbackLabel_ = nullptr;
    QLabel* dpapiNoteLabel_ = nullptr;

    // Safeguard 1: snapshot loaded stored settings + decrypted plaintext secrets so
    // unchanged secrets retain their existing DPAPI blob without unnecessary re-encryption.
    core::TranslationStoredSettings initialTranslationStored_;
    std::string initialOpenAiApiKeyPlain_;
    std::string initialYoudaoSecretPlain_;
    std::string initialBaiduSecretPlain_;
    std::string initialDeepLAuthKeyPlain_;

    std::uint64_t activeModelsGen_ = 0;
    std::uint64_t activeTestGen_ = 0;
    bool modelsFetching_ = false;
    bool testingConnection_ = false;

    // Shared bottom bar
    QLabel* statusLabel_ = nullptr;
    QPushButton* resetButton_ = nullptr;
    QPushButton* applyButton_ = nullptr;
    QPushButton* okButton_ = nullptr;
    QPushButton* cancelButton_ = nullptr;
};

} // namespace aidiediepaste::ui
