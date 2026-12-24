#include "ui/SettingsDialog.h"

#include "core/config/AppSettings.h"
#include "core/translation/TranslationProtocol.h"
#include "platform/ISecretProtector.h"
#include "platform/IStartupManager.h"
#include "ui/HotkeyCoordinator.h"
#include "ui/HotkeyInputWidget.h"
#include "ui/LocalizationManager.h"
#include "ui/TranslationUiHelper.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPalette>
#include <QPointer>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <array>
#include <utility>

namespace aidiediepaste::ui {
namespace {

void scrubString(std::string& s) noexcept {
    volatile char* p = s.data();
    for (std::size_t i = 0; i < s.size(); ++i) {
        p[i] = '\0';
    }
    s.clear();
}

} // namespace

SettingsDialog::SettingsDialog(core::AppSettings& settings,
                               LocalizationManager& localization,
                               HotkeyCoordinator& hotkeyCoordinator,
                               platform::IStartupManager& startupManager,
                               platform::ISecretProtector& secretProtector,
                               platform::ITranslationService& translationService,
                               QWidget* parent)
    : QDialog(parent),
      settings_(settings),
      localization_(localization),
      hotkeyCoordinator_(hotkeyCoordinator),
      startupManager_(startupManager),
      secretProtector_(secretProtector),
      translationService_(translationService) {
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setMinimumWidth(560);

    connect(this, &QDialog::finished, this, [this](int /*result*/) {
        cancelAllRecording();
        cancelTranslationAsyncTasks();
        hotkeyCoordinator_.resumeHotkeys();
    });

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 12, 16, 12);
    root->setSpacing(10);

    tabWidget_ = new QTabWidget(this);
    tabWidget_->addTab(buildGeneralHotkeysTab(), QString());
    tabWidget_->addTab(buildTranslationTab(), QString());
    connect(tabWidget_, &QTabWidget::currentChanged, this, [this](int /*index*/) {
        cancelAllRecording();
        if (okButton_ != nullptr) {
            okButton_->setFocus(Qt::OtherFocusReason);
        }
    });
    root->addWidget(tabWidget_, 1);

    statusLabel_ = new QLabel(this);
    statusLabel_->setWordWrap(true);
    statusLabel_->hide();
    root->addWidget(statusLabel_);

    // Bottom action buttons
    auto* btnRow = new QHBoxLayout();
    resetButton_ = new QPushButton(this);
    connect(resetButton_, &QPushButton::clicked, this, &SettingsDialog::resetDefaults);
    btnRow->addWidget(resetButton_);
    btnRow->addStretch(1);

    applyButton_ = new QPushButton(this);
    connect(applyButton_, &QPushButton::clicked, this, [this]() { (void)applyChanges(); });
    btnRow->addWidget(applyButton_);

    okButton_ = new QPushButton(this);
    okButton_->setDefault(true);
    connect(okButton_, &QPushButton::clicked, this, [this]() {
        if (applyChanges()) {
            accept();
        }
    });
    btnRow->addWidget(okButton_);

    cancelButton_ = new QPushButton(this);
    connect(cancelButton_, &QPushButton::clicked, this, &QDialog::reject);
    btnRow->addWidget(cancelButton_);

    root->addLayout(btnRow);

    connect(&localization_,
            &LocalizationManager::languageChanged,
            this,
            &SettingsDialog::retranslateUi);

    loadTranslationSettingsFromStore();
    refreshStartupUi();
    retranslateUi();

    // Ensure initial focus lands on a non-recording control rather than a HotkeyInputWidget.
    okButton_->setFocus();
}

SettingsDialog::~SettingsDialog() {
    cancelAllRecording();
    cancelTranslationAsyncTasks();
    hotkeyCoordinator_.resumeHotkeys();
    scrubString(initialOpenAiApiKeyPlain_);
    scrubString(initialYoudaoSecretPlain_);
    scrubString(initialBaiduSecretPlain_);
    scrubString(initialDeepLAuthKeyPlain_);
}

void SettingsDialog::selectTab(SettingsTab tab) {
    if (tabWidget_ == nullptr) {
        return;
    }
    const int idx = static_cast<int>(tab);
    if (idx >= 0 && idx < tabWidget_->count()) {
        tabWidget_->setCurrentIndex(idx);
    }
}

QWidget* SettingsDialog::buildGeneralHotkeysTab() {
    auto* page = new QWidget(tabWidget_);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(8);

    const auto makeRow = [this](QWidget* parentGroup,
                                HotkeyInputMode mode,
                                HotkeyInputWidget*& inputOut,
                                const QString& initialValue,
                                core::TextKey actionNameKey) -> QWidget* {
        auto* rowWidget = new QWidget(parentGroup);
        auto* rowLayout = new QHBoxLayout(rowWidget);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(6);

        inputOut = new HotkeyInputWidget(localization_, mode, rowWidget);
        inputOut->setHotkeyText(initialValue);
        connect(inputOut, &HotkeyInputWidget::hotkeyChanged, this, [this](const QString&) {
            validateDraftLive();
        });
        connect(inputOut,
                &HotkeyInputWidget::recordingChanged,
                this,
                [this, input = inputOut](bool recording) {
                    onHotkeyRecordingChanged(input, recording);
                });
        connect(inputOut,
                &HotkeyInputWidget::invalidShortcutAttempted,
                this,
                [this, actionNameKey](const QString& message) {
                    validateDraftLive();
                    showStatus(QStringLiteral("%1: %2")
                                   .arg(localization_.tr(actionNameKey), message),
                               true);
                });
        rowLayout->addWidget(inputOut, 1);

        auto* clearBtn = new QPushButton(rowWidget);
        clearBtn->setMinimumWidth(54);
        clearBtn->setFocusPolicy(Qt::ClickFocus);
        connect(clearBtn, &QPushButton::clicked, inputOut, &HotkeyInputWidget::clearHotkey);
        clearButtons_.push_back(clearBtn);
        rowLayout->addWidget(clearBtn);
        return rowWidget;
    };

    // 1. Global Hotkeys Group
    hotkeysGroup_ = new QGroupBox(page);
    auto* form = new QFormLayout(hotkeysGroup_);
    form->setContentsMargins(10, 8, 10, 8);
    form->setSpacing(6);

    captureRowLabel_ = new QLabel(hotkeysGroup_);
    form->addRow(captureRowLabel_,
                 makeRow(hotkeysGroup_,
                         HotkeyInputMode::Global,
                         captureInput_,
                         settings_.captureHotkey(),
                         core::TextKey::ActionCaptureScreen));

    delayedCaptureRowLabel_ = new QLabel(hotkeysGroup_);
    form->addRow(delayedCaptureRowLabel_,
                 makeRow(hotkeysGroup_,
                         HotkeyInputMode::Global,
                         delayedCaptureInput_,
                         settings_.delayedCaptureHotkey(),
                         core::TextKey::ActionDelayedCapture));

    pinClipboardRowLabel_ = new QLabel(hotkeysGroup_);
    form->addRow(pinClipboardRowLabel_,
                 makeRow(hotkeysGroup_,
                         HotkeyInputMode::Global,
                         pinClipboardInput_,
                         settings_.pinClipboardHotkey(),
                         core::TextKey::ActionPinClipboard));

    togglePinsRowLabel_ = new QLabel(hotkeysGroup_);
    form->addRow(togglePinsRowLabel_,
                 makeRow(hotkeysGroup_,
                         HotkeyInputMode::Global,
                         togglePinsInput_,
                         settings_.togglePinsHotkey(),
                         core::TextKey::ActionToggleAllPins));

    initialUiBindings_ = currentUiBindings();

    globalHintLabel_ = new QLabel(hotkeysGroup_);
    globalHintLabel_->setWordWrap(true);
    globalHintLabel_->setStyleSheet(QStringLiteral("color: #64748B; font-size: 11px;"));
    form->addRow(globalHintLabel_);

    layout->addWidget(hotkeysGroup_);

    // 2. Capture Shortcuts (In-Capture Only) Group
    captureShortcutsGroup_ = new QGroupBox(page);
    auto* captureForm = new QFormLayout(captureShortcutsGroup_);
    captureForm->setContentsMargins(10, 8, 10, 8);
    captureForm->setSpacing(6);

    historyPrevRowLabel_ = new QLabel(captureShortcutsGroup_);
    captureForm->addRow(historyPrevRowLabel_,
                        makeRow(captureShortcutsGroup_,
                                HotkeyInputMode::InCapture,
                                historyPrevInput_,
                                settings_.historyPrevShortcut(),
                                core::TextKey::ActionHistoryPrev));

    historyNextRowLabel_ = new QLabel(captureShortcutsGroup_);
    captureForm->addRow(historyNextRowLabel_,
                        makeRow(captureShortcutsGroup_,
                                HotkeyInputMode::InCapture,
                                historyNextInput_,
                                settings_.historyNextShortcut(),
                                core::TextKey::ActionHistoryNext));

    initialUiCaptureShortcuts_ = currentUiCaptureShortcuts();

    captureHintLabel_ = new QLabel(captureShortcutsGroup_);
    captureHintLabel_->setWordWrap(true);
    captureHintLabel_->setStyleSheet(QStringLiteral("color: #64748B; font-size: 11px;"));
    captureForm->addRow(captureHintLabel_);

    layout->addWidget(captureShortcutsGroup_);

    // 3. General Group (UI Language, Delay, Startup, Updates)
    generalGroup_ = new QGroupBox(page);
    auto* generalLayout = new QVBoxLayout(generalGroup_);
    generalLayout->setContentsMargins(10, 8, 10, 8);
    generalLayout->setSpacing(6);

    auto* langDelayRow = new QHBoxLayout();
    langDelayRow->setContentsMargins(0, 0, 0, 0);
    langDelayRow->setSpacing(8);
    languageLabel_ = new QLabel(generalGroup_);
    languageCombo_ = new QComboBox(generalGroup_);
    languageCombo_->addItem(QString(), static_cast<int>(core::LanguagePreference::Auto));
    languageCombo_->addItem(localization_.tr(core::TextKey::LanguageOptionEnglish),
                            static_cast<int>(core::LanguagePreference::English));
    languageCombo_->addItem(localization_.tr(core::TextKey::LanguageOptionChinese),
                            static_cast<int>(core::LanguagePreference::SimplifiedChinese));
    initialLanguagePref_ = settings_.uiLanguage();
    const int langIdx = languageCombo_->findData(static_cast<int>(initialLanguagePref_));
    languageCombo_->setCurrentIndex(langIdx >= 0 ? langIdx : 0);
    langDelayRow->addWidget(languageLabel_);
    langDelayRow->addWidget(languageCombo_, 1);

    captureDelayLabel_ = new QLabel(generalGroup_);
    captureDelaySpinBox_ = new QSpinBox(generalGroup_);
    captureDelaySpinBox_->setRange(core::kMinCaptureDelaySeconds, core::kMaxCaptureDelaySeconds);
    initialDelaySeconds_ = settings_.captureDelaySeconds();
    captureDelaySpinBox_->setValue(initialDelaySeconds_);
    captureDelaySpinBox_->setMinimumWidth(78);
    langDelayRow->addWidget(captureDelayLabel_);
    langDelayRow->addWidget(captureDelaySpinBox_);
    generalLayout->addLayout(langDelayRow);

    startupCheckBox_ = new QCheckBox(generalGroup_);
    generalLayout->addWidget(startupCheckBox_);

    startupNoteLabel_ = new QLabel(generalGroup_);
    startupNoteLabel_->setWordWrap(true);
    startupNoteLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    startupNoteLabel_->hide();
    generalLayout->addWidget(startupNoteLabel_);

    auto* updateRow = new QHBoxLayout();
    updateRow->setContentsMargins(0, 0, 0, 0);
    updateRow->setSpacing(8);
    autoUpdateCheckBox_ = new QCheckBox(generalGroup_);
    initialAutoUpdateChecked_ = settings_.autoCheckUpdatesOnStartup();
    autoUpdateCheckBox_->setChecked(initialAutoUpdateChecked_);
    updateRow->addWidget(autoUpdateCheckBox_, 1);

    checkNowButton_ = new QPushButton(generalGroup_);
    connect(checkNowButton_, &QPushButton::clicked, this, &SettingsDialog::checkForUpdatesRequested);
    updateRow->addWidget(checkNowButton_);
    generalLayout->addLayout(updateRow);

    layout->addWidget(generalGroup_);

    // 4. Portable Configuration Group
    configGroup_ = new QGroupBox(page);
    auto* cfgLayout = new QHBoxLayout(configGroup_);
    cfgLayout->setContentsMargins(10, 8, 10, 8);
    cfgLayout->setSpacing(10);

    cfgInfoLabel_ = new QLabel(configGroup_);
    cfgInfoLabel_->setWordWrap(true);
    cfgInfoLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    cfgLayout->addWidget(cfgInfoLabel_, 1);

    openCfgButton_ = new QPushButton(configGroup_);
    connect(openCfgButton_, &QPushButton::clicked, this, &SettingsDialog::openConfigFolder);
    cfgLayout->addWidget(openCfgButton_, 0, Qt::AlignVCenter);

    layout->addWidget(configGroup_);
    layout->addStretch(1);
    return page;
}

SettingsDialog::SecretRowWidgets SettingsDialog::makeSecretRow(QWidget* parentGroup) {
    SecretRowWidgets row;
    row.edit = new QLineEdit(parentGroup);
    row.edit->setEchoMode(QLineEdit::Password);

    row.toggleBtn = new QPushButton(parentGroup);
    row.toggleBtn->setCheckable(true);
    row.toggleBtn->setMinimumWidth(60);
    row.toggleBtn->setFocusPolicy(Qt::ClickFocus);
    connect(row.toggleBtn, &QPushButton::toggled, this, [this, edit = row.edit](bool checked) {
        if (edit != nullptr) {
            edit->setEchoMode(checked ? QLineEdit::Normal : QLineEdit::Password);
        }
        updateSecretToggleLabels();
    });
    return row;
}

QWidget* SettingsDialog::buildTranslationTab() {
    auto* page = new QWidget(tabWidget_);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(10);

    // 1. Translation Engine Group (Provider + Default Target Language)
    translationEngineGroup_ = new QGroupBox(page);
    auto* engineForm = new QFormLayout(translationEngineGroup_);
    engineForm->setContentsMargins(10, 10, 10, 10);
    engineForm->setSpacing(8);

    providerRowLabel_ = new QLabel(translationEngineGroup_);
    providerCombo_ = new QComboBox(translationEngineGroup_);
    connect(providerCombo_,
            QOverload<int>::of(&QComboBox::activated),
            this,
            &SettingsDialog::onProviderActivated);
    engineForm->addRow(providerRowLabel_, providerCombo_);

    targetLangRowLabel_ = new QLabel(translationEngineGroup_);
    targetLangCombo_ = new QComboBox(translationEngineGroup_);
    engineForm->addRow(targetLangRowLabel_, targetLangCombo_);

    layout->addWidget(translationEngineGroup_);

    // 2. Provider-specific credentials/config pages
    translationCredentialsGroup_ = new QGroupBox(page);
    auto* credLayout = new QVBoxLayout(translationCredentialsGroup_);
    credLayout->setContentsMargins(10, 10, 10, 10);
    credLayout->setSpacing(6);

    providerStack_ = new QStackedWidget(translationCredentialsGroup_);

    // Page 0: OpenAI-Compatible
    auto* openAiPage = new QWidget(providerStack_);
    auto* openAiForm = new QFormLayout(openAiPage);
    openAiForm->setContentsMargins(0, 0, 0, 0);
    openAiForm->setSpacing(8);

    openAiPresetRowLabel_ = new QLabel(openAiPage);
    openAiPresetCombo_ = new QComboBox(openAiPage);
    // Safeguard 1: activated() fires ONLY on user selection so loading settings or switching
    // UI language never overwrites custom Base URL / Model values.
    connect(openAiPresetCombo_,
            QOverload<int>::of(&QComboBox::activated),
            this,
            &SettingsDialog::onOpenAiPresetActivated);
    openAiForm->addRow(openAiPresetRowLabel_, openAiPresetCombo_);

    openAiBaseUrlRowLabel_ = new QLabel(openAiPage);
    openAiBaseUrlEdit_ = new QLineEdit(openAiPage);
    openAiBaseUrlEdit_->setPlaceholderText(QStringLiteral("https://api.deepseek.com/v1"));
    connect(openAiBaseUrlEdit_, &QLineEdit::textChanged, this, [this](const QString&) {
        updateOpenAiApiKeyPlaceholder();
        validateDraftLive();
    });
    openAiForm->addRow(openAiBaseUrlRowLabel_, openAiBaseUrlEdit_);

    openAiApiKeyRowLabel_ = new QLabel(openAiPage);
    auto* openAiKeyContainer = new QWidget(openAiPage);
    auto* openAiKeyRow = new QHBoxLayout(openAiKeyContainer);
    openAiKeyRow->setContentsMargins(0, 0, 0, 0);
    openAiKeyRow->setSpacing(6);
    const SecretRowWidgets openAiSecret = makeSecretRow(openAiKeyContainer);
    openAiApiKeyEdit_ = openAiSecret.edit;
    openAiApiKeyToggle_ = openAiSecret.toggleBtn;
    openAiKeyRow->addWidget(openAiApiKeyEdit_, 1);
    openAiKeyRow->addWidget(openAiApiKeyToggle_);
    openAiForm->addRow(openAiApiKeyRowLabel_, openAiKeyContainer);

    openAiModelRowLabel_ = new QLabel(openAiPage);
    auto* modelContainer = new QWidget(openAiPage);
    auto* modelRow = new QHBoxLayout(modelContainer);
    modelRow->setContentsMargins(0, 0, 0, 0);
    modelRow->setSpacing(6);
    openAiModelCombo_ = new QComboBox(modelContainer);
    openAiModelCombo_->setEditable(true);
    openAiModelCombo_->setInsertPolicy(QComboBox::NoInsert);
    modelRow->addWidget(openAiModelCombo_, 1);

    refreshModelsButton_ = new QPushButton(modelContainer);
    refreshModelsButton_->setAutoDefault(false);
    connect(refreshModelsButton_,
            &QPushButton::clicked,
            this,
            &SettingsDialog::onRefreshModelsClicked);
    modelRow->addWidget(refreshModelsButton_);
    openAiForm->addRow(openAiModelRowLabel_, modelContainer);

    providerStack_->addWidget(openAiPage);

    // Page 1: Youdao AI Cloud
    auto* youdaoPage = new QWidget(providerStack_);
    auto* youdaoForm = new QFormLayout(youdaoPage);
    youdaoForm->setContentsMargins(0, 0, 0, 0);
    youdaoForm->setSpacing(8);

    youdaoAppKeyRowLabel_ = new QLabel(youdaoPage);
    youdaoAppKeyEdit_ = new QLineEdit(youdaoPage);
    youdaoForm->addRow(youdaoAppKeyRowLabel_, youdaoAppKeyEdit_);

    youdaoAppSecretRowLabel_ = new QLabel(youdaoPage);
    auto* youdaoSecretContainer = new QWidget(youdaoPage);
    auto* youdaoSecretRow = new QHBoxLayout(youdaoSecretContainer);
    youdaoSecretRow->setContentsMargins(0, 0, 0, 0);
    youdaoSecretRow->setSpacing(6);
    const SecretRowWidgets youdaoSecret = makeSecretRow(youdaoSecretContainer);
    youdaoAppSecretEdit_ = youdaoSecret.edit;
    youdaoAppSecretToggle_ = youdaoSecret.toggleBtn;
    youdaoSecretRow->addWidget(youdaoAppSecretEdit_, 1);
    youdaoSecretRow->addWidget(youdaoAppSecretToggle_);
    youdaoForm->addRow(youdaoAppSecretRowLabel_, youdaoSecretContainer);

    providerStack_->addWidget(youdaoPage);

    // Page 2: Baidu Translate
    auto* baiduPage = new QWidget(providerStack_);
    auto* baiduForm = new QFormLayout(baiduPage);
    baiduForm->setContentsMargins(0, 0, 0, 0);
    baiduForm->setSpacing(8);

    baiduAppIdRowLabel_ = new QLabel(baiduPage);
    baiduAppIdEdit_ = new QLineEdit(baiduPage);
    baiduForm->addRow(baiduAppIdRowLabel_, baiduAppIdEdit_);

    baiduSecretKeyRowLabel_ = new QLabel(baiduPage);
    auto* baiduSecretContainer = new QWidget(baiduPage);
    auto* baiduSecretRow = new QHBoxLayout(baiduSecretContainer);
    baiduSecretRow->setContentsMargins(0, 0, 0, 0);
    baiduSecretRow->setSpacing(6);
    const SecretRowWidgets baiduSecret = makeSecretRow(baiduSecretContainer);
    baiduSecretKeyEdit_ = baiduSecret.edit;
    baiduSecretKeyToggle_ = baiduSecret.toggleBtn;
    baiduSecretRow->addWidget(baiduSecretKeyEdit_, 1);
    baiduSecretRow->addWidget(baiduSecretKeyToggle_);
    baiduForm->addRow(baiduSecretKeyRowLabel_, baiduSecretContainer);

    providerStack_->addWidget(baiduPage);

    // Page 3: DeepL API
    auto* deepLPage = new QWidget(providerStack_);
    auto* deepLForm = new QFormLayout(deepLPage);
    deepLForm->setContentsMargins(0, 0, 0, 0);
    deepLForm->setSpacing(8);

    deepLAuthKeyRowLabel_ = new QLabel(deepLPage);
    auto* deepLKeyContainer = new QWidget(deepLPage);
    auto* deepLKeyRow = new QHBoxLayout(deepLKeyContainer);
    deepLKeyRow->setContentsMargins(0, 0, 0, 0);
    deepLKeyRow->setSpacing(6);
    const SecretRowWidgets deepLSecret = makeSecretRow(deepLKeyContainer);
    deepLAuthKeyEdit_ = deepLSecret.edit;
    deepLAuthKeyToggle_ = deepLSecret.toggleBtn;
    deepLKeyRow->addWidget(deepLAuthKeyEdit_, 1);
    deepLKeyRow->addWidget(deepLAuthKeyToggle_);
    deepLForm->addRow(deepLAuthKeyRowLabel_, deepLKeyContainer);

    deepLHintLabel_ = new QLabel(deepLPage);
    deepLHintLabel_->setWordWrap(true);
    deepLHintLabel_->setStyleSheet(QStringLiteral("color: #64748B; font-size: 11px;"));
    deepLForm->addRow(deepLHintLabel_);

    providerStack_->addWidget(deepLPage);

    credLayout->addWidget(providerStack_);
    layout->addWidget(translationCredentialsGroup_);

    // 3. Test Connection row + inline feedback
    auto* testRow = new QHBoxLayout();
    testRow->setContentsMargins(0, 0, 0, 0);
    testRow->setSpacing(10);

    testConnectionButton_ = new QPushButton(page);
    testConnectionButton_->setAutoDefault(false);
    connect(testConnectionButton_,
            &QPushButton::clicked,
            this,
            &SettingsDialog::onTestConnectionClicked);
    testRow->addWidget(testConnectionButton_, 0, Qt::AlignTop);

    translationFeedbackLabel_ = new QLabel(page);
    translationFeedbackLabel_->setWordWrap(true);
    translationFeedbackLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    translationFeedbackLabel_->hide();
    testRow->addWidget(translationFeedbackLabel_, 1, Qt::AlignVCenter);

    layout->addLayout(testRow);

    // 4. DPAPI security note
    dpapiNoteLabel_ = new QLabel(page);
    dpapiNoteLabel_->setWordWrap(true);
    dpapiNoteLabel_->setStyleSheet(QStringLiteral("color: #64748B; font-size: 11px;"));
    layout->addWidget(dpapiNoteLabel_);

    layout->addStretch(1);
    return page;
}

bool SettingsDialog::event(QEvent* event) {
    if (event != nullptr && event->type() == QEvent::WindowDeactivate) {
        cancelAllRecording();
    }
    return QDialog::event(event);
}

void SettingsDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    if (!isAnyHotkeyRecording() && okButton_ != nullptr) {
        okButton_->setFocus(Qt::OtherFocusReason);
    }
}

void SettingsDialog::mousePressEvent(QMouseEvent* event) {
    if (isAnyHotkeyRecording()) {
        cancelAllRecording();
        if (okButton_ != nullptr) {
            okButton_->setFocus(Qt::MouseFocusReason);
        }
    }
    QDialog::mousePressEvent(event);
}

void SettingsDialog::hideEvent(QHideEvent* event) {
    cancelAllRecording();
    cancelTranslationAsyncTasks();
    QDialog::hideEvent(event);
}

void SettingsDialog::closeEvent(QCloseEvent* event) {
    cancelAllRecording();
    cancelTranslationAsyncTasks();
    QDialog::closeEvent(event);
}

std::array<HotkeyInputWidget*, 6> SettingsDialog::allHotkeyInputs() const noexcept {
    return {
        captureInput_,
        delayedCaptureInput_,
        pinClipboardInput_,
        togglePinsInput_,
        historyPrevInput_,
        historyNextInput_,
    };
}

core::HotkeyBindingSet SettingsDialog::currentUiBindings() const {
    return {
        .capture = captureInput_->hotkeyText().toStdString(),
        .pinClipboard = pinClipboardInput_->hotkeyText().toStdString(),
        .togglePins = togglePinsInput_->hotkeyText().toStdString(),
        .delayedCapture = delayedCaptureInput_->hotkeyText().toStdString(),
    };
}

core::CaptureShortcutSet SettingsDialog::currentUiCaptureShortcuts() const {
    return {
        .historyPrev = historyPrevInput_->hotkeyText().toStdString(),
        .historyNext = historyNextInput_->hotkeyText().toStdString(),
    };
}

core::LanguagePreference SettingsDialog::selectedLanguagePreference() const {
    if (languageCombo_ == nullptr) {
        return core::LanguagePreference::Auto;
    }
    return static_cast<core::LanguagePreference>(languageCombo_->currentData().toInt());
}

core::TranslationProvider SettingsDialog::selectedTranslationProvider() const {
    if (providerCombo_ == nullptr || providerCombo_->currentIndex() < 0) {
        return core::TranslationProvider::OpenAiCompatible;
    }
    return static_cast<core::TranslationProvider>(providerCombo_->currentData().toInt());
}

core::OpenAiPreset SettingsDialog::selectedOpenAiPreset() const {
    if (openAiPresetCombo_ == nullptr || openAiPresetCombo_->currentIndex() < 0) {
        return core::OpenAiPreset::DeepSeek;
    }
    return static_cast<core::OpenAiPreset>(openAiPresetCombo_->currentData().toInt());
}

core::TranslationTargetLanguage SettingsDialog::selectedTranslationTargetLanguage() const {
    if (targetLangCombo_ == nullptr || targetLangCombo_->currentIndex() < 0) {
        return core::TranslationTargetLanguage::AutoZhEn;
    }
    return static_cast<core::TranslationTargetLanguage>(targetLangCombo_->currentData().toInt());
}

bool SettingsDialog::isAnyHotkeyRecording() const noexcept {
    for (HotkeyInputWidget* input : allHotkeyInputs()) {
        if (input != nullptr && input->isRecording()) {
            return true;
        }
    }
    return false;
}

void SettingsDialog::onHotkeyRecordingChanged(HotkeyInputWidget* source, bool recording) {
    if (recording) {
        for (HotkeyInputWidget* input : allHotkeyInputs()) {
            if (input != nullptr && input != source) {
                input->cancelRecording();
            }
        }
        validateDraftLive();
    }
    syncHotkeySuspension();
}

void SettingsDialog::syncHotkeySuspension() {
    if (isAnyHotkeyRecording()) {
        hotkeyCoordinator_.suspendHotkeys();
    } else {
        hotkeyCoordinator_.resumeHotkeys();
    }
}

void SettingsDialog::cancelAllRecording() {
    for (HotkeyInputWidget* input : allHotkeyInputs()) {
        if (input != nullptr) {
            input->cancelRecording();
        }
    }
    syncHotkeySuspension();
}

void SettingsDialog::refreshStartupUi() {
    lastStartupQuery_ = startupManager_.queryStatus();
    initialStartupChecked_ =
        (lastStartupQuery_.status == platform::StartupStatus::EnabledCurrentPath);
    startupCheckBox_->setChecked(initialStartupChecked_);
    updateStartupNoteUi();
}

void SettingsDialog::updateStartupNoteUi() {
    const bool darkBg = palette().color(QPalette::Window).lightness() < 128;
    const QString warnStyle = darkBg
        ? QStringLiteral("color: #FBBF24; font-size: 11px;")
        : QStringLiteral("color: #B45309; font-size: 11px;");
    const QString errStyle = darkBg
        ? QStringLiteral("color: #F87171; font-size: 11px;")
        : QStringLiteral("color: #DC2626; font-size: 11px;");

    if (lastStartupQuery_.errorKind != platform::StartupErrorKind::None ||
        !lastStartupQuery_.errorMessage.empty()) {
        startupNoteLabel_->setStyleSheet(errStyle);
        startupNoteLabel_->setText(localization_.formatStartupError(
            lastStartupQuery_.errorKind,
            lastStartupQuery_.systemErrorDetail,
            lastStartupQuery_.errorMessage));
        startupNoteLabel_->show();
        return;
    }

    if (lastStartupQuery_.status == platform::StartupStatus::EnabledDifferentPath) {
        const QString displayPath = lastStartupQuery_.registeredPathNonString
            ? localization_.tr(core::TextKey::SettingsStartupNonStringValue)
            : QDir::toNativeSeparators(QString::fromUtf8(lastStartupQuery_.registeredPath));
        QString note =
            localization_.tr(core::TextKey::SettingsStartupDifferentPath).arg(displayPath);
        if (lastStartupQuery_.disabledByTaskManager) {
            note += QLatin1Char('\n') +
                    localization_.tr(core::TextKey::SettingsStartupDisabledTaskManager);
        }
        startupNoteLabel_->setStyleSheet(warnStyle);
        startupNoteLabel_->setText(note);
        startupNoteLabel_->show();
        return;
    }

    if (lastStartupQuery_.status == platform::StartupStatus::EnabledCurrentPath &&
        lastStartupQuery_.disabledByTaskManager) {
        startupNoteLabel_->setStyleSheet(warnStyle);
        startupNoteLabel_->setText(
            localization_.tr(core::TextKey::SettingsStartupDisabledTaskManager));
        startupNoteLabel_->show();
        return;
    }

    startupNoteLabel_->hide();
}

void SettingsDialog::loadTranslationSettingsFromStore() {
    initialTranslationStored_ = settings_.translationSettings();

    initialOpenAiApiKeyPlain_ = initialTranslationStored_.openAiApiKeyEnc.empty()
                                    ? std::string{}
                                    : secretProtector_.unprotectSecret(
                                          initialTranslationStored_.openAiApiKeyEnc);
    initialYoudaoSecretPlain_ = initialTranslationStored_.youdaoAppSecretEnc.empty()
                                    ? std::string{}
                                    : secretProtector_.unprotectSecret(
                                          initialTranslationStored_.youdaoAppSecretEnc);
    initialBaiduSecretPlain_ = initialTranslationStored_.baiduSecretKeyEnc.empty()
                                   ? std::string{}
                                   : secretProtector_.unprotectSecret(
                                         initialTranslationStored_.baiduSecretKeyEnc);
    initialDeepLAuthKeyPlain_ = initialTranslationStored_.deepLAuthKeyEnc.empty()
                                    ? std::string{}
                                    : secretProtector_.unprotectSecret(
                                          initialTranslationStored_.deepLAuthKeyEnc);

    populateProviderAndPresetCombos();
    populateTargetLanguageCombo(
        targetLangCombo_, localization_, initialTranslationStored_.targetLanguage);

    {
        const QSignalBlocker b1(providerCombo_);
        const int provIdx =
            providerCombo_->findData(static_cast<int>(initialTranslationStored_.provider));
        providerCombo_->setCurrentIndex(provIdx >= 0 ? provIdx : 0);
        providerStack_->setCurrentIndex(static_cast<int>(selectedTranslationProvider()));
    }
    {
        const QSignalBlocker b2(openAiPresetCombo_);
        const int presetIdx =
            openAiPresetCombo_->findData(static_cast<int>(initialTranslationStored_.openAiPreset));
        openAiPresetCombo_->setCurrentIndex(presetIdx >= 0 ? presetIdx : 0);
    }
    {
        const QSignalBlocker b3(openAiBaseUrlEdit_);
        openAiBaseUrlEdit_->setText(QString::fromUtf8(
            initialTranslationStored_.openAiBaseUrl.data(),
            static_cast<qsizetype>(initialTranslationStored_.openAiBaseUrl.size())));
    }
    openAiApiKeyEdit_->setText(QString::fromUtf8(
        initialOpenAiApiKeyPlain_.data(),
        static_cast<qsizetype>(initialOpenAiApiKeyPlain_.size())));

    {
        const QSignalBlocker b4(openAiModelCombo_);
        openAiModelCombo_->clear();
        const QString savedModel = QString::fromUtf8(
            initialTranslationStored_.openAiModel.data(),
            static_cast<qsizetype>(initialTranslationStored_.openAiModel.size()));
        if (!savedModel.isEmpty()) {
            openAiModelCombo_->addItem(savedModel);
        }
        openAiModelCombo_->setCurrentText(savedModel);
    }

    youdaoAppKeyEdit_->setText(QString::fromUtf8(
        initialTranslationStored_.youdaoAppKey.data(),
        static_cast<qsizetype>(initialTranslationStored_.youdaoAppKey.size())));
    youdaoAppSecretEdit_->setText(QString::fromUtf8(
        initialYoudaoSecretPlain_.data(),
        static_cast<qsizetype>(initialYoudaoSecretPlain_.size())));

    baiduAppIdEdit_->setText(QString::fromUtf8(
        initialTranslationStored_.baiduAppId.data(),
        static_cast<qsizetype>(initialTranslationStored_.baiduAppId.size())));
    baiduSecretKeyEdit_->setText(QString::fromUtf8(
        initialBaiduSecretPlain_.data(),
        static_cast<qsizetype>(initialBaiduSecretPlain_.size())));

    deepLAuthKeyEdit_->setText(QString::fromUtf8(
        initialDeepLAuthKeyPlain_.data(),
        static_cast<qsizetype>(initialDeepLAuthKeyPlain_.size())));
}

void SettingsDialog::populateProviderAndPresetCombos() {
    static constexpr std::array<core::TranslationProvider, 4> kProviders = {{
        core::TranslationProvider::OpenAiCompatible,
        core::TranslationProvider::Youdao,
        core::TranslationProvider::Baidu,
        core::TranslationProvider::DeepL,
    }};

    const core::TranslationProvider curProvider =
        providerCombo_->count() > 0 ? selectedTranslationProvider()
                                    : initialTranslationStored_.provider;
    {
        const QSignalBlocker blocker(providerCombo_);
        providerCombo_->clear();
        int idx = 0;
        for (std::size_t i = 0; i < kProviders.size(); ++i) {
            providerCombo_->addItem(providerDisplayName(localization_, kProviders[i]),
                                    static_cast<int>(kProviders[i]));
            if (kProviders[i] == curProvider) {
                idx = static_cast<int>(i);
            }
        }
        providerCombo_->setCurrentIndex(idx);
    }

    const core::OpenAiPreset curPreset =
        openAiPresetCombo_->count() > 0 ? selectedOpenAiPreset()
                                        : initialTranslationStored_.openAiPreset;
    {
        const QSignalBlocker blocker(openAiPresetCombo_);
        openAiPresetCombo_->clear();
        int idx = 0;
        for (std::size_t i = 0; i < core::kOpenAiPresetTable.size(); ++i) {
            const core::OpenAiPreset preset = core::kOpenAiPresetTable[i].preset;
            openAiPresetCombo_->addItem(openAiPresetDisplayName(localization_, preset),
                                        static_cast<int>(preset));
            if (preset == curPreset) {
                idx = static_cast<int>(i);
            }
        }
        openAiPresetCombo_->setCurrentIndex(idx);
    }
}

void SettingsDialog::onProviderActivated(int /*index*/) {
    providerStack_->setCurrentIndex(static_cast<int>(selectedTranslationProvider()));
    clearTranslationFeedback();
    validateDraftLive();
}

void SettingsDialog::onOpenAiPresetActivated(int /*index*/) {
    const core::OpenAiPreset preset = selectedOpenAiPreset();
    const core::OpenAiPresetInfo info = core::openAiPresetInfo(preset);
    if (preset != core::OpenAiPreset::Custom) {
        {
            const QSignalBlocker b1(openAiBaseUrlEdit_);
            openAiBaseUrlEdit_->setText(QString::fromUtf8(
                info.defaultBaseUrl.data(), static_cast<qsizetype>(info.defaultBaseUrl.size())));
        }
        {
            const QSignalBlocker b2(openAiModelCombo_);
            const QString defaultModel = QString::fromUtf8(
                info.defaultModel.data(), static_cast<qsizetype>(info.defaultModel.size()));
            openAiModelCombo_->setCurrentText(defaultModel);
        }
    }
    updateOpenAiApiKeyPlaceholder();
    clearTranslationFeedback();
    validateDraftLive();
}

void SettingsDialog::updateOpenAiApiKeyPlaceholder() {
    if (openAiApiKeyEdit_ == nullptr) {
        return;
    }
    const bool optionalKey =
        core::openAiPresetInfo(selectedOpenAiPreset()).apiKeyOptional ||
        core::isLoopbackEndpointUrl(openAiBaseUrlEdit_->text().trimmed().toStdString());
    openAiApiKeyEdit_->setPlaceholderText(localization_.tr(
        optionalKey ? core::TextKey::SettingsPlaceholderApiKeyOptional
                    : core::TextKey::SettingsPlaceholderApiKeyRequired));
}

void SettingsDialog::updateSecretToggleLabels() {
    const QString showText = localization_.tr(core::TextKey::SettingsButtonShowSecret);
    const QString hideText = localization_.tr(core::TextKey::SettingsButtonHideSecret);
    const std::array<QPushButton*, 4> toggles = {
        openAiApiKeyToggle_,
        youdaoAppSecretToggle_,
        baiduSecretKeyToggle_,
        deepLAuthKeyToggle_,
    };
    for (QPushButton* btn : toggles) {
        if (btn != nullptr) {
            btn->setText(btn->isChecked() ? hideText : showText);
        }
    }
}

core::TranslationStoredSettings SettingsDialog::buildStoredTranslationDraft(
    bool& outChanged) const {
    core::TranslationStoredSettings draft = initialTranslationStored_;
    draft.provider = selectedTranslationProvider();
    draft.targetLanguage = selectedTranslationTargetLanguage();
    draft.openAiPreset = selectedOpenAiPreset();
    draft.openAiBaseUrl = openAiBaseUrlEdit_->text().trimmed().toStdString();
    draft.openAiModel = openAiModelCombo_->currentText().trimmed().toStdString();
    draft.youdaoAppKey = youdaoAppKeyEdit_->text().trimmed().toStdString();
    draft.baiduAppId = baiduAppIdEdit_->text().trimmed().toStdString();

    // Safeguard 1: compare draft plaintext secrets against the decrypted snapshot loaded at
    // dialog open. Only call protectSecret() when a secret actually changed; empty secrets
    // strictly write literal "" (never a DPAPI blob).
    const auto resolveSecretBlob =
        [this](const QLineEdit* edit,
               const std::string& initialPlain,
               const std::string& initialEnc) -> std::string {
        const std::string draftPlain = edit->text().trimmed().toStdString();
        if (draftPlain.empty()) {
            return {};
        }
        if (draftPlain == initialPlain && !initialEnc.empty()) {
            return initialEnc;
        }
        return secretProtector_.protectSecret(draftPlain);
    };

    draft.openAiApiKeyEnc = resolveSecretBlob(
        openAiApiKeyEdit_, initialOpenAiApiKeyPlain_, initialTranslationStored_.openAiApiKeyEnc);
    draft.youdaoAppSecretEnc = resolveSecretBlob(
        youdaoAppSecretEdit_,
        initialYoudaoSecretPlain_,
        initialTranslationStored_.youdaoAppSecretEnc);
    draft.baiduSecretKeyEnc = resolveSecretBlob(
        baiduSecretKeyEdit_,
        initialBaiduSecretPlain_,
        initialTranslationStored_.baiduSecretKeyEnc);
    draft.deepLAuthKeyEnc = resolveSecretBlob(
        deepLAuthKeyEdit_,
        initialDeepLAuthKeyPlain_,
        initialTranslationStored_.deepLAuthKeyEnc);

    outChanged = (draft != initialTranslationStored_);
    return draft;
}

platform::TranslationRequest SettingsDialog::buildLiveTestRequest(std::uint64_t generation,
                                                                  bool& outConfigured) const {
    platform::TranslationRequest req;
    req.requestGeneration = generation;
    req.provider = selectedTranslationProvider();
    req.targetLanguage = core::TranslationTargetLanguage::SimplifiedChinese;
    req.sourceText = "Hello";
    outConfigured = false;

    switch (req.provider) {
    case core::TranslationProvider::OpenAiCompatible:
        req.openAiBaseUrl = openAiBaseUrlEdit_->text().trimmed().toStdString();
        req.openAiModel = openAiModelCombo_->currentText().trimmed().toStdString();
        req.openAiApiKey = openAiApiKeyEdit_->text().trimmed().toStdString();
        req.openAiApiKeyOptional =
            core::openAiPresetInfo(selectedOpenAiPreset()).apiKeyOptional ||
            core::isLoopbackEndpointUrl(req.openAiBaseUrl);
        outConfigured = !req.openAiBaseUrl.empty() && !req.openAiModel.empty() &&
                        (req.openAiApiKeyOptional || !req.openAiApiKey.empty());
        break;
    case core::TranslationProvider::Youdao:
        req.youdaoAppKey = youdaoAppKeyEdit_->text().trimmed().toStdString();
        req.youdaoAppSecret = youdaoAppSecretEdit_->text().trimmed().toStdString();
        outConfigured = !req.youdaoAppKey.empty() && !req.youdaoAppSecret.empty();
        break;
    case core::TranslationProvider::Baidu:
        req.baiduAppId = baiduAppIdEdit_->text().trimmed().toStdString();
        req.baiduSecretKey = baiduSecretKeyEdit_->text().trimmed().toStdString();
        outConfigured = !req.baiduAppId.empty() && !req.baiduSecretKey.empty();
        break;
    case core::TranslationProvider::DeepL:
        req.deepLAuthKey = deepLAuthKeyEdit_->text().trimmed().toStdString();
        outConfigured = !req.deepLAuthKey.empty();
        break;
    }
    return req;
}

void SettingsDialog::onRefreshModelsClicked() {
    if (activeModelsGen_ != 0) {
        translationService_.cancelPending(activeModelsGen_);
        activeModelsGen_ = 0;
    }

    const std::string baseUrl = openAiBaseUrlEdit_->text().trimmed().toStdString();
    if (baseUrl.empty() || !core::isAllowedTranslationEndpointUrl(baseUrl)) {
        showTranslationFeedback(
            localization_.tr(core::TextKey::SettingsTranslationErrInvalidUrl), true);
        return;
    }

    const std::string apiKey = openAiApiKeyEdit_->text().trimmed().toStdString();
    const std::uint64_t gen = translationService_.nextRequestGeneration();
    activeModelsGen_ = gen;
    modelsFetching_ = true;
    refreshModelsButton_->setEnabled(false);
    refreshModelsButton_->setText(
        localization_.tr(core::TextKey::SettingsButtonRefreshingModels));
    clearTranslationFeedback();

    QPointer<SettingsDialog> self(this);
    translationService_.fetchOpenAiModelsAsync(
        gen,
        baseUrl,
        apiKey,
        [self](std::uint64_t finishedGen, platform::ModelsFetchResult result) {
            if (QCoreApplication::instance() == nullptr) {
                return;
            }
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self, finishedGen, res = std::move(result)]() mutable {
                    if (self) {
                        self->handleModelsFetched(finishedGen, std::move(res));
                    }
                },
                Qt::QueuedConnection);
        });
}

void SettingsDialog::handleModelsFetched(std::uint64_t generation,
                                         platform::ModelsFetchResult result) {
    if (generation != activeModelsGen_) {
        return;
    }
    activeModelsGen_ = 0;
    modelsFetching_ = false;
    refreshModelsButton_->setEnabled(true);
    refreshModelsButton_->setText(localization_.tr(core::TextKey::SettingsButtonRefreshModels));

    if (!result.ok) {
        showTranslationFeedback(formatModelsFetchError(localization_, result), true);
        return;
    }

    if (result.models.empty()) {
        showTranslationFeedback(
            localization_.tr(core::TextKey::SettingsTranslationModelsEmpty), true);
        return;
    }

    const QString previousText = openAiModelCombo_->currentText().trimmed();
    {
        const QSignalBlocker blocker(openAiModelCombo_);
        openAiModelCombo_->clear();
        for (const std::string& modelId : result.models) {
            openAiModelCombo_->addItem(
                QString::fromUtf8(modelId.data(), static_cast<qsizetype>(modelId.size())));
        }
        if (!previousText.isEmpty()) {
            const int found = openAiModelCombo_->findText(previousText);
            if (found >= 0) {
                openAiModelCombo_->setCurrentIndex(found);
            } else {
                openAiModelCombo_->setCurrentText(previousText);
            }
        } else {
            openAiModelCombo_->setCurrentIndex(0);
        }
    }

    showTranslationFeedback(
        localization_.tr(core::TextKey::SettingsTranslationModelsLoaded)
            .arg(static_cast<int>(result.models.size())),
        false);
}

void SettingsDialog::onTestConnectionClicked() {
    if (activeTestGen_ != 0) {
        translationService_.cancelPending(activeTestGen_);
        activeTestGen_ = 0;
    }

    const std::uint64_t gen = translationService_.nextRequestGeneration();
    bool configured = false;
    platform::TranslationRequest req = buildLiveTestRequest(gen, configured);

    if (req.provider == core::TranslationProvider::OpenAiCompatible &&
        !req.openAiBaseUrl.empty() && !core::isAllowedTranslationEndpointUrl(req.openAiBaseUrl)) {
        showTranslationFeedback(
            localization_.tr(core::TextKey::SettingsTranslationErrInvalidUrl), true);
        return;
    }

    if (!configured) {
        platform::TranslationResult unconf;
        unconf.errorKind = platform::TranslationErrorKind::NotConfigured;
        showTranslationFeedback(formatTranslationError(localization_, unconf, false), true);
        return;
    }

    activeTestGen_ = gen;
    testingConnection_ = true;
    testConnectionButton_->setEnabled(false);
    testConnectionButton_->setText(
        localization_.tr(core::TextKey::SettingsButtonTestingConnection));
    clearTranslationFeedback();

    QPointer<SettingsDialog> self(this);
    translationService_.translateAsync(
        std::move(req),
        [self](std::uint64_t finishedGen, platform::TranslationResult result) {
            if (QCoreApplication::instance() == nullptr) {
                return;
            }
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self, finishedGen, res = std::move(result)]() mutable {
                    if (self) {
                        self->handleTestConnectionFinished(finishedGen, std::move(res));
                    }
                },
                Qt::QueuedConnection);
        });
}

void SettingsDialog::handleTestConnectionFinished(std::uint64_t generation,
                                                  platform::TranslationResult result) {
    if (generation != activeTestGen_) {
        return;
    }
    activeTestGen_ = 0;
    testingConnection_ = false;
    testConnectionButton_->setEnabled(true);
    testConnectionButton_->setText(
        localization_.tr(core::TextKey::SettingsButtonTestConnection));

    if (!result.ok) {
        showTranslationFeedback(formatTranslationError(localization_, result, false), true);
        return;
    }

    const QString snippet = QString::fromUtf8(
        result.translatedText.data(), static_cast<qsizetype>(result.translatedText.size()));
    showTranslationFeedback(
        localization_.tr(core::TextKey::SettingsTranslationTestSuccess).arg(snippet), false);
}

void SettingsDialog::cancelTranslationAsyncTasks() {
    if (activeModelsGen_ != 0) {
        translationService_.cancelPending(activeModelsGen_);
        activeModelsGen_ = 0;
    }
    if (activeTestGen_ != 0) {
        translationService_.cancelPending(activeTestGen_);
        activeTestGen_ = 0;
    }
    if (modelsFetching_) {
        modelsFetching_ = false;
        if (refreshModelsButton_ != nullptr) {
            refreshModelsButton_->setEnabled(true);
            refreshModelsButton_->setText(
                localization_.tr(core::TextKey::SettingsButtonRefreshModels));
        }
    }
    if (testingConnection_) {
        testingConnection_ = false;
        if (testConnectionButton_ != nullptr) {
            testConnectionButton_->setEnabled(true);
            testConnectionButton_->setText(
                localization_.tr(core::TextKey::SettingsButtonTestConnection));
        }
    }
}

void SettingsDialog::showTranslationFeedback(const QString& text, bool isError) {
    translationFeedbackLabel_->setText(text);
    translationFeedbackLabel_->setStyleSheet(
        isError ? QStringLiteral("color: #DC2626; font-weight: 500; font-size: 12px;")
                : QStringLiteral("color: #16A34A; font-weight: 500; font-size: 12px;"));
    translationFeedbackLabel_->show();
}

void SettingsDialog::clearTranslationFeedback() {
    if (translationFeedbackLabel_ != nullptr) {
        translationFeedbackLabel_->clear();
        translationFeedbackLabel_->hide();
    }
}

void SettingsDialog::retranslateUi() {
    setWindowTitle(localization_.tr(core::TextKey::SettingsWindowTitle));

    tabWidget_->setTabText(static_cast<int>(SettingsTab::GeneralAndHotkeys),
                           localization_.tr(core::TextKey::SettingsTabGeneralHotkeys));
    tabWidget_->setTabText(static_cast<int>(SettingsTab::Translation),
                           localization_.tr(core::TextKey::SettingsTabTranslation));

    // Tab 0
    hotkeysGroup_->setTitle(localization_.tr(core::TextKey::SettingsGroupGlobalHotkeys));
    captureShortcutsGroup_->setTitle(
        localization_.tr(core::TextKey::SettingsGroupCaptureShortcuts));
    generalGroup_->setTitle(localization_.tr(core::TextKey::SettingsGroupGeneral));
    configGroup_->setTitle(localization_.tr(core::TextKey::SettingsGroupPortableConfig));

    captureRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelCaptureScreen));
    delayedCaptureRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelDelayedCapture));
    pinClipboardRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelPinClipboard));
    togglePinsRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelTogglePins));
    historyPrevRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelHistoryPrev));
    historyNextRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelHistoryNext));

    globalHintLabel_->setText(localization_.tr(core::TextKey::SettingsHintGlobalHotkeys));
    captureHintLabel_->setText(localization_.tr(core::TextKey::SettingsHintCaptureShortcuts));

    const QString clearText = localization_.tr(core::TextKey::SettingsButtonClear);
    for (QPushButton* btn : clearButtons_) {
        if (btn != nullptr) {
            btn->setText(clearText);
        }
    }

    languageLabel_->setText(localization_.tr(core::TextKey::SettingsLabelLanguage));
    languageCombo_->setItemText(0, localization_.tr(core::TextKey::LanguageOptionAuto));

    captureDelayLabel_->setText(localization_.tr(core::TextKey::SettingsLabelCaptureDelay));
    captureDelaySpinBox_->setSuffix(localization_.tr(core::TextKey::SettingsDelaySuffix));

    startupCheckBox_->setText(localization_.tr(core::TextKey::SettingsCheckboxStartup));
    autoUpdateCheckBox_->setText(localization_.tr(core::TextKey::SettingsCheckboxAutoUpdate));
    checkNowButton_->setText(localization_.tr(core::TextKey::SettingsButtonCheckNow));
    updateStartupNoteUi();

    const auto& loc = settings_.location();
    const QString modeText = loc.usingFallback
        ? localization_.tr(core::TextKey::ConfigModeFallback)
        : localization_.tr(core::TextKey::ConfigModePortable);
    const QString iniPath =
        QDir::toNativeSeparators(QString::fromStdWString(loc.settingsFile.wstring()));
    cfgInfoLabel_->setText(localization_.tr(core::TextKey::SettingsConfigInfoHtml)
                               .arg(modeText, iniPath.toHtmlEscaped()));
    openCfgButton_->setText(localization_.tr(core::TextKey::SettingsButtonOpenConfigFolder));

    // Tab 1
    translationEngineGroup_->setTitle(
        localization_.tr(core::TextKey::SettingsGroupTranslationEngine));
    translationCredentialsGroup_->setTitle(
        localization_.tr(core::TextKey::SettingsGroupTranslationCredentials));
    providerRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelTranslationProvider));
    targetLangRowLabel_->setText(
        localization_.tr(core::TextKey::SettingsLabelTranslationTargetLang));

    populateProviderAndPresetCombos();
    populateTargetLanguageCombo(
        targetLangCombo_, localization_, selectedTranslationTargetLanguage());

    openAiPresetRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelOpenAiPreset));
    openAiBaseUrlRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelOpenAiBaseUrl));
    openAiApiKeyRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelOpenAiApiKey));
    openAiModelRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelOpenAiModel));
    if (QLineEdit* modelEdit = openAiModelCombo_->lineEdit()) {
        modelEdit->setPlaceholderText(localization_.tr(core::TextKey::SettingsPlaceholderModel));
    }
    updateOpenAiApiKeyPlaceholder();

    refreshModelsButton_->setText(localization_.tr(
        modelsFetching_ ? core::TextKey::SettingsButtonRefreshingModels
                        : core::TextKey::SettingsButtonRefreshModels));

    youdaoAppKeyRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelYoudaoAppKey));
    youdaoAppSecretRowLabel_->setText(
        localization_.tr(core::TextKey::SettingsLabelYoudaoAppSecret));
    baiduAppIdRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelBaiduAppId));
    baiduSecretKeyRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelBaiduSecretKey));
    deepLAuthKeyRowLabel_->setText(localization_.tr(core::TextKey::SettingsLabelDeepLAuthKey));
    deepLHintLabel_->setText(localization_.tr(core::TextKey::SettingsHintDeepL));

    updateSecretToggleLabels();

    testConnectionButton_->setText(localization_.tr(
        testingConnection_ ? core::TextKey::SettingsButtonTestingConnection
                           : core::TextKey::SettingsButtonTestConnection));
    dpapiNoteLabel_->setText(localization_.tr(core::TextKey::SettingsDpapiSecurityNote));

    // Shared buttons
    resetButton_->setText(localization_.tr(core::TextKey::SettingsButtonResetDefaultHotkeys));
    applyButton_->setText(localization_.tr(core::TextKey::QtButtonApply));
    okButton_->setText(localization_.tr(core::TextKey::QtButtonOk));
    cancelButton_->setText(localization_.tr(core::TextKey::QtButtonCancel));

    validateDraftLive();
}

void SettingsDialog::validateDraftLive() {
    const core::ResolvedLanguage lang = localization_.resolvedLanguage();
    const auto globalValidation = core::validateHotkeySet(currentUiBindings(), lang);
    if (!globalValidation.ok) {
        showStatus(QString::fromUtf8(globalValidation.errorMessage.data(),
                                     static_cast<qsizetype>(globalValidation.errorMessage.size())),
                   true);
        applyButton_->setEnabled(false);
        okButton_->setEnabled(false);
        return;
    }

    const auto captureValidation =
        core::validateCaptureShortcutSet(currentUiCaptureShortcuts(), lang);
    if (!captureValidation.ok) {
        showStatus(QString::fromUtf8(captureValidation.errorMessage.data(),
                                     static_cast<qsizetype>(captureValidation.errorMessage.size())),
                   true);
        applyButton_->setEnabled(false);
        okButton_->setEnabled(false);
        return;
    }

    // Non-blocking Tab 0 saves: validate OpenAI Base URL ONLY when OpenAiCompatible is selected
    // and Base URL is non-empty.
    if (selectedTranslationProvider() == core::TranslationProvider::OpenAiCompatible) {
        const std::string baseUrl = openAiBaseUrlEdit_->text().trimmed().toStdString();
        if (!baseUrl.empty() && !core::isAllowedTranslationEndpointUrl(baseUrl)) {
            showStatus(localization_.tr(core::TextKey::SettingsTranslationErrInvalidUrl), true);
            applyButton_->setEnabled(false);
            okButton_->setEnabled(false);
            return;
        }
    }

    statusLabel_->hide();
    applyButton_->setEnabled(true);
    okButton_->setEnabled(true);
}

bool SettingsDialog::applyChanges() {
    // Exit recording first so global hotkeys are unsuspended before transactional rebinding.
    cancelAllRecording();

    const core::ResolvedLanguage lang = localization_.resolvedLanguage();
    const core::HotkeyBindingSet uiBindings = currentUiBindings();
    const core::CaptureShortcutSet uiCaptureShortcuts = currentUiCaptureShortcuts();
    const core::LanguagePreference uiLangPref = selectedLanguagePreference();

    const auto globalValidation = core::validateHotkeySet(uiBindings, lang);
    if (!globalValidation.ok) {
        showStatus(QString::fromUtf8(globalValidation.errorMessage.data(),
                                     static_cast<qsizetype>(globalValidation.errorMessage.size())),
                   true);
        return false;
    }
    const auto captureValidation = core::validateCaptureShortcutSet(uiCaptureShortcuts, lang);
    if (!captureValidation.ok) {
        showStatus(QString::fromUtf8(captureValidation.errorMessage.data(),
                                     static_cast<qsizetype>(captureValidation.errorMessage.size())),
                   true);
        return false;
    }

    if (selectedTranslationProvider() == core::TranslationProvider::OpenAiCompatible) {
        const std::string baseUrl = openAiBaseUrlEdit_->text().trimmed().toStdString();
        if (!baseUrl.empty() && !core::isAllowedTranslationEndpointUrl(baseUrl)) {
            selectTab(SettingsTab::Translation);
            showStatus(localization_.tr(core::TextKey::SettingsTranslationErrInvalidUrl), true);
            return false;
        }
    }

    bool translationChanged = false;
    const core::TranslationStoredSettings translationDraft =
        buildStoredTranslationDraft(translationChanged);

    const bool hotkeysEdited = (uiBindings != initialUiBindings_);
    const bool captureShortcutsEdited = (uiCaptureShortcuts != initialUiCaptureShortcuts_);
    const bool startupChanged = (startupCheckBox_->isChecked() != initialStartupChecked_);
    const bool autoUpdateChanged = (autoUpdateCheckBox_->isChecked() != initialAutoUpdateChecked_);
    const bool languageChanged = (uiLangPref != initialLanguagePref_);
    const bool delayChanged = (captureDelaySpinBox_->value() != initialDelaySeconds_);

    const bool nothingChanged =
        (!hotkeysEdited && !captureShortcutsEdited && !startupChanged && !autoUpdateChanged &&
         !languageChanged && !delayChanged && !translationChanged);
    const bool shouldApplyHotkeys = hotkeysEdited || nothingChanged;
    const bool shouldApplyCaptureShortcuts = captureShortcutsEdited || nothingChanged;

    if (shouldApplyHotkeys) {
        const auto res = hotkeyCoordinator_.applyHotkeys(uiBindings);
        if (!res.ok) {
            showStatus(QString::fromUtf8(
                           res.errorMessage.data(), static_cast<qsizetype>(res.errorMessage.size())),
                       true);
            return false;
        }

        captureInput_->setHotkeyText(settings_.captureHotkey());
        delayedCaptureInput_->setHotkeyText(settings_.delayedCaptureHotkey());
        pinClipboardInput_->setHotkeyText(settings_.pinClipboardHotkey());
        togglePinsInput_->setHotkeyText(settings_.togglePinsHotkey());
        initialUiBindings_ = currentUiBindings();
    }

    if (shouldApplyCaptureShortcuts) {
        settings_.setCaptureShortcuts(captureValidation.normalized);
        historyPrevInput_->setHotkeyText(settings_.historyPrevShortcut());
        historyNextInput_->setHotkeyText(settings_.historyNextShortcut());
        initialUiCaptureShortcuts_ = currentUiCaptureShortcuts();
        emit captureShortcutsChanged(captureValidation.normalized);
    }

    if (delayChanged) {
        settings_.setCaptureDelaySeconds(captureDelaySpinBox_->value());
        initialDelaySeconds_ = settings_.captureDelaySeconds();
        captureDelaySpinBox_->setValue(initialDelaySeconds_);
        emit captureDelayChanged(initialDelaySeconds_);
    }

    if (startupChanged) {
        const auto startupRes = startupManager_.setEnabled(startupCheckBox_->isChecked());
        if (!startupRes.ok) {
            refreshStartupUi();
            showStatus(localization_.formatStartupError(startupRes.errorKind,
                                                        startupRes.systemErrorDetail,
                                                        startupRes.errorMessage),
                       true);
            return false;
        }
        refreshStartupUi();
    }

    if (autoUpdateChanged) {
        settings_.setAutoCheckUpdatesOnStartup(autoUpdateCheckBox_->isChecked());
        initialAutoUpdateChecked_ = settings_.autoCheckUpdatesOnStartup();
        autoUpdateCheckBox_->setChecked(initialAutoUpdateChecked_);
    }

    if (translationChanged) {
        settings_.setTranslationSettings(translationDraft);
        initialTranslationStored_ = settings_.translationSettings();
        initialOpenAiApiKeyPlain_ = openAiApiKeyEdit_->text().trimmed().toStdString();
        initialYoudaoSecretPlain_ = youdaoAppSecretEdit_->text().trimmed().toStdString();
        initialBaiduSecretPlain_ = baiduSecretKeyEdit_->text().trimmed().toStdString();
        initialDeepLAuthKeyPlain_ = deepLAuthKeyEdit_->text().trimmed().toStdString();
        emit translationSettingsChanged();
    }

    // Apply language BEFORE setting final confirmation banner so status renders in the new language.
    if (languageChanged) {
        localization_.applyLanguagePreference(uiLangPref);
        initialLanguagePref_ = uiLangPref;
    }

    const int changedGroups = static_cast<int>(hotkeysEdited) +
                              static_cast<int>(captureShortcutsEdited) +
                              static_cast<int>(delayChanged) +
                              static_cast<int>(startupChanged) +
                              static_cast<int>(autoUpdateChanged) +
                              static_cast<int>(languageChanged) +
                              static_cast<int>(translationChanged);

    if (changedGroups > 1) {
        showStatus(localization_.tr(core::TextKey::SettingsStatusAppliedAll), false);
    } else if (translationChanged) {
        showStatus(localization_.tr(core::TextKey::SettingsStatusAppliedTranslation), false);
    } else if (languageChanged) {
        showStatus(localization_.tr(core::TextKey::SettingsStatusAppliedLanguage), false);
    } else if (delayChanged) {
        showStatus(localization_.tr(core::TextKey::SettingsStatusAppliedDelay), false);
    } else if (autoUpdateChanged) {
        showStatus(localization_.tr(core::TextKey::SettingsStatusAppliedUpdate), false);
    } else if (startupChanged) {
        showStatus(localization_.tr(core::TextKey::SettingsStatusAppliedStartup), false);
    } else if (shouldApplyCaptureShortcuts && !shouldApplyHotkeys) {
        showStatus(localization_.tr(core::TextKey::SettingsStatusAppliedCaptureShortcuts), false);
    } else {
        showStatus(localization_.tr(core::TextKey::SettingsStatusAppliedShortcuts), false);
    }
    return true;
}

void SettingsDialog::resetDefaults() {
    cancelAllRecording();

    // Per-tab Reset Defaults safety:
    // - Tab 0 resets shortcuts/delay/auto-update without touching saved translation keys.
    // - Tab 1 resets provider/preset/target/URL/model defaults without wiping saved API keys.
    if (tabWidget_->currentIndex() == static_cast<int>(SettingsTab::Translation)) {
        const core::OpenAiPresetInfo defPreset =
            core::openAiPresetInfo(core::OpenAiPreset::DeepSeek);
        {
            const QSignalBlocker b1(providerCombo_);
            const int provIdx = providerCombo_->findData(
                static_cast<int>(core::TranslationProvider::OpenAiCompatible));
            providerCombo_->setCurrentIndex(provIdx >= 0 ? provIdx : 0);
            providerStack_->setCurrentIndex(
                static_cast<int>(core::TranslationProvider::OpenAiCompatible));
        }
        {
            const QSignalBlocker b2(openAiPresetCombo_);
            const int presetIdx =
                openAiPresetCombo_->findData(static_cast<int>(core::OpenAiPreset::DeepSeek));
            openAiPresetCombo_->setCurrentIndex(presetIdx >= 0 ? presetIdx : 0);
        }
        populateTargetLanguageCombo(
            targetLangCombo_, localization_, core::TranslationTargetLanguage::AutoZhEn);
        {
            const QSignalBlocker b3(openAiBaseUrlEdit_);
            openAiBaseUrlEdit_->setText(QString::fromUtf8(
                defPreset.defaultBaseUrl.data(),
                static_cast<qsizetype>(defPreset.defaultBaseUrl.size())));
        }
        {
            const QSignalBlocker b4(openAiModelCombo_);
            openAiModelCombo_->setCurrentText(QString::fromUtf8(
                defPreset.defaultModel.data(),
                static_cast<qsizetype>(defPreset.defaultModel.size())));
        }
        updateOpenAiApiKeyPlaceholder();
        clearTranslationFeedback();
        validateDraftLive();
        return;
    }

    captureInput_->setHotkeyText(QString::fromLatin1(core::AppSettings::kDefaultCaptureHotkey));
    delayedCaptureInput_->setHotkeyText(
        QString::fromLatin1(core::AppSettings::kDefaultDelayedCaptureHotkey));
    pinClipboardInput_->setHotkeyText(
        QString::fromLatin1(core::AppSettings::kDefaultPinClipboardHotkey));
    togglePinsInput_->setHotkeyText(
        QString::fromLatin1(core::AppSettings::kDefaultTogglePinsHotkey));
    historyPrevInput_->setHotkeyText(
        QString::fromLatin1(core::AppSettings::kDefaultHistoryPrevShortcut));
    historyNextInput_->setHotkeyText(
        QString::fromLatin1(core::AppSettings::kDefaultHistoryNextShortcut));
    captureDelaySpinBox_->setValue(core::kDefaultCaptureDelaySeconds);
    autoUpdateCheckBox_->setChecked(true);
    validateDraftLive();
}

void SettingsDialog::openConfigFolder() {
    const QString cfgDir =
        QString::fromStdWString(settings_.location().configDir.wstring());
    QDesktopServices::openUrl(QUrl::fromLocalFile(cfgDir));
}

void SettingsDialog::showStatus(const QString& text, bool isError) {
    statusLabel_->setText(text);
    statusLabel_->setStyleSheet(
        isError ? QStringLiteral("color: #DC2626; font-weight: 500;")
                : QStringLiteral("color: #16A34A; font-weight: 500;"));
    statusLabel_->show();
}

} // namespace aidiediepaste::ui
