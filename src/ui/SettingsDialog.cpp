#include "ui/SettingsDialog.h"

#include "core/config/AppSettings.h"
#include "platform/IStartupManager.h"
#include "ui/HotkeyCoordinator.h"
#include "ui/HotkeyInputWidget.h"
#include "ui/LocalizationManager.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPalette>
#include <QPushButton>
#include <QShowEvent>
#include <QSpinBox>
#include <QUrl>
#include <QVBoxLayout>

namespace aidiediepaste::ui {

SettingsDialog::SettingsDialog(core::AppSettings& settings,
                               LocalizationManager& localization,
                               HotkeyCoordinator& hotkeyCoordinator,
                               platform::IStartupManager& startupManager,
                               QWidget* parent)
    : QDialog(parent),
      settings_(settings),
      localization_(localization),
      hotkeyCoordinator_(hotkeyCoordinator),
      startupManager_(startupManager) {
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setMinimumWidth(520);

    connect(this, &QDialog::finished, this, [this](int /*result*/) {
        cancelAllRecording();
        hotkeyCoordinator_.resumeHotkeys();
    });

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 14);
    root->setSpacing(12);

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
        clearBtn->setMinimumWidth(56);
        clearBtn->setFocusPolicy(Qt::ClickFocus);
        connect(clearBtn, &QPushButton::clicked, inputOut, &HotkeyInputWidget::clearHotkey);
        clearButtons_.push_back(clearBtn);
        rowLayout->addWidget(clearBtn);
        return rowWidget;
    };

    // 1. Global Hotkeys Group
    hotkeysGroup_ = new QGroupBox(this);
    auto* form = new QFormLayout(hotkeysGroup_);
    form->setSpacing(8);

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

    root->addWidget(hotkeysGroup_);

    // 2. Capture Shortcuts (In-Capture Only) Group — strictly local, never registered globally
    captureShortcutsGroup_ = new QGroupBox(this);
    auto* captureForm = new QFormLayout(captureShortcutsGroup_);
    captureForm->setSpacing(8);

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

    root->addWidget(captureShortcutsGroup_);

    statusLabel_ = new QLabel(this);
    statusLabel_->setWordWrap(true);
    statusLabel_->hide();
    root->addWidget(statusLabel_);

    // 3. General Group (UI Language + opt-in per-user Launch at Startup)
    generalGroup_ = new QGroupBox(this);
    auto* generalLayout = new QVBoxLayout(generalGroup_);
    generalLayout->setSpacing(8);

    auto* langRow = new QHBoxLayout();
    langRow->setContentsMargins(0, 0, 0, 0);
    langRow->setSpacing(8);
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
    langRow->addWidget(languageLabel_);
    langRow->addWidget(languageCombo_, 1);
    generalLayout->addLayout(langRow);

    auto* delayRow = new QHBoxLayout();
    delayRow->setContentsMargins(0, 0, 0, 0);
    delayRow->setSpacing(8);
    captureDelayLabel_ = new QLabel(generalGroup_);
    captureDelaySpinBox_ = new QSpinBox(generalGroup_);
    captureDelaySpinBox_->setRange(core::kMinCaptureDelaySeconds, core::kMaxCaptureDelaySeconds);
    initialDelaySeconds_ = settings_.captureDelaySeconds();
    captureDelaySpinBox_->setValue(initialDelaySeconds_);
    captureDelaySpinBox_->setMinimumWidth(84);
    delayRow->addWidget(captureDelayLabel_);
    delayRow->addWidget(captureDelaySpinBox_);
    delayRow->addStretch(1);
    generalLayout->addLayout(delayRow);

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

    root->addWidget(generalGroup_);

    // 4. Portable Configuration Group
    configGroup_ = new QGroupBox(this);
    auto* cfgLayout = new QVBoxLayout(configGroup_);
    cfgLayout->setSpacing(6);

    cfgInfoLabel_ = new QLabel(configGroup_);
    cfgInfoLabel_->setWordWrap(true);
    cfgInfoLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    cfgLayout->addWidget(cfgInfoLabel_);

    auto* openCfgRow = new QHBoxLayout();
    openCfgButton_ = new QPushButton(configGroup_);
    connect(openCfgButton_, &QPushButton::clicked, this, &SettingsDialog::openConfigFolder);
    openCfgRow->addWidget(openCfgButton_);
    openCfgRow->addStretch(1);
    cfgLayout->addLayout(openCfgRow);

    root->addWidget(configGroup_);

    // 5. Bottom Action Buttons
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

    refreshStartupUi();
    retranslateUi();

    // Ensure initial focus lands on a non-recording control rather than a HotkeyInputWidget.
    okButton_->setFocus();
}

SettingsDialog::~SettingsDialog() {
    cancelAllRecording();
    hotkeyCoordinator_.resumeHotkeys();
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
    QDialog::hideEvent(event);
}

void SettingsDialog::closeEvent(QCloseEvent* event) {
    cancelAllRecording();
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

void SettingsDialog::retranslateUi() {
    setWindowTitle(localization_.tr(core::TextKey::SettingsWindowTitle));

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
    // Index 0 ("Auto") updates with active language; English & Chinese always keep native names.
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

    // Validate BOTH global and in-capture shortcuts BEFORE mutating any active state or INI.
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

    const bool hotkeysEdited = (uiBindings != initialUiBindings_);
    const bool captureShortcutsEdited = (uiCaptureShortcuts != initialUiCaptureShortcuts_);
    const bool startupChanged = (startupCheckBox_->isChecked() != initialStartupChecked_);
    const bool autoUpdateChanged = (autoUpdateCheckBox_->isChecked() != initialAutoUpdateChecked_);
    const bool languageChanged = (uiLangPref != initialLanguagePref_);
    const bool delayChanged = (captureDelaySpinBox_->value() != initialDelaySeconds_);

    const bool nothingChanged = (!hotkeysEdited && !captureShortcutsEdited && !startupChanged &&
                                 !autoUpdateChanged && !languageChanged && !delayChanged);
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

        // Refresh canonical strings in UI fields after successful save.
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
                              static_cast<int>(languageChanged);

    if (changedGroups > 1) {
        showStatus(localization_.tr(core::TextKey::SettingsStatusAppliedAll), false);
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
