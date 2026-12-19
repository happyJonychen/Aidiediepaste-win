#include "ui/SettingsDialog.h"

#include "core/config/AppSettings.h"
#include "platform/IStartupManager.h"
#include "ui/HotkeyCoordinator.h"
#include "ui/HotkeyInputWidget.h"

#include <QCheckBox>
#include <QCloseEvent>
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
#include <QUrl>
#include <QVBoxLayout>

namespace aidiediepaste::ui {

SettingsDialog::SettingsDialog(core::AppSettings& settings,
                               HotkeyCoordinator& hotkeyCoordinator,
                               platform::IStartupManager& startupManager,
                               QWidget* parent)
    : QDialog(parent),
      settings_(settings),
      hotkeyCoordinator_(hotkeyCoordinator),
      startupManager_(startupManager) {
    setWindowTitle(QStringLiteral("Aidiediepaste Settings"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setMinimumWidth(500);

    connect(this, &QDialog::finished, this, [this](int /*result*/) {
        cancelAllRecording();
        hotkeyCoordinator_.resumeHotkeys();
    });

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 14);
    root->setSpacing(12);

    // 1. Global Hotkeys Group
    auto* hotkeysGroup = new QGroupBox(QStringLiteral("Global Hotkeys"), this);
    auto* form = new QFormLayout(hotkeysGroup);
    form->setSpacing(8);

    const auto makeRow = [this, hotkeysGroup](HotkeyInputWidget*& inputOut,
                                              const QString& initialValue) -> QWidget* {
        auto* rowWidget = new QWidget(hotkeysGroup);
        auto* rowLayout = new QHBoxLayout(rowWidget);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(6);

        inputOut = new HotkeyInputWidget(rowWidget);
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
        rowLayout->addWidget(inputOut, 1);

        auto* clearBtn = new QPushButton(QStringLiteral("Clear"), rowWidget);
        clearBtn->setFixedWidth(56);
        clearBtn->setFocusPolicy(Qt::ClickFocus);
        connect(clearBtn, &QPushButton::clicked, inputOut, &HotkeyInputWidget::clearHotkey);
        rowLayout->addWidget(clearBtn);
        return rowWidget;
    };

    form->addRow(QStringLiteral("Capture Screen:"),
                 makeRow(captureInput_, settings_.captureHotkey()));
    form->addRow(QStringLiteral("Pin from Clipboard:"),
                 makeRow(pinClipboardInput_, settings_.pinClipboardHotkey()));
    form->addRow(QStringLiteral("Show / Hide All Pins:"),
                 makeRow(togglePinsInput_, settings_.togglePinsHotkey()));

    initialUiBindings_ = currentUiBindings();

    auto* hintLabel = new QLabel(
        QStringLiteral("Click a field to record a shortcut (e.g. F1, F3, Shift+F3, "
                       "Ctrl+Shift+A, PrintScreen). Press Esc to cancel recording, or "
                       "Backspace / Clear to unbind."),
        hotkeysGroup);
    hintLabel->setWordWrap(true);
    hintLabel->setStyleSheet(QStringLiteral("color: #64748B; font-size: 11px;"));
    form->addRow(hintLabel);

    statusLabel_ = new QLabel(hotkeysGroup);
    statusLabel_->setWordWrap(true);
    statusLabel_->hide();
    form->addRow(statusLabel_);

    root->addWidget(hotkeysGroup);

    // 2. General / Startup Group (opt-in, strictly per-user non-admin HKCU\...\Run)
    auto* generalGroup = new QGroupBox(QStringLiteral("General"), this);
    auto* generalLayout = new QVBoxLayout(generalGroup);
    generalLayout->setSpacing(6);

    startupCheckBox_ = new QCheckBox(
        QStringLiteral("Launch Aidiediepaste at Windows startup (current user)"), generalGroup);
    generalLayout->addWidget(startupCheckBox_);

    startupNoteLabel_ = new QLabel(generalGroup);
    startupNoteLabel_->setWordWrap(true);
    startupNoteLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    startupNoteLabel_->hide();
    generalLayout->addWidget(startupNoteLabel_);

    root->addWidget(generalGroup);

    // 3. Portable Configuration Group
    auto* configGroup = new QGroupBox(QStringLiteral("Portable Configuration"), this);
    auto* cfgLayout = new QVBoxLayout(configGroup);
    cfgLayout->setSpacing(6);

    const auto& loc = settings_.location();
    const QString modeText = loc.usingFallback
        ? QStringLiteral("Fallback (Read-Only App Folder)")
        : QStringLiteral("Portable (Application Folder)");
    const QString iniPath =
        QDir::toNativeSeparators(QString::fromStdWString(loc.settingsFile.wstring()));

    auto* cfgInfo = new QLabel(
        QStringLiteral("<b>Storage Mode:</b> %1<br><b>Settings File:</b> <code>%2</code>")
            .arg(modeText, iniPath.toHtmlEscaped()),
        configGroup);
    cfgInfo->setWordWrap(true);
    cfgInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    cfgLayout->addWidget(cfgInfo);

    auto* openCfgRow = new QHBoxLayout();
    auto* openCfgBtn = new QPushButton(QStringLiteral("Open Config Folder"), configGroup);
    connect(openCfgBtn, &QPushButton::clicked, this, &SettingsDialog::openConfigFolder);
    openCfgRow->addWidget(openCfgBtn);
    openCfgRow->addStretch(1);
    cfgLayout->addLayout(openCfgRow);

    root->addWidget(configGroup);

    // 4. Bottom Action Buttons
    auto* btnRow = new QHBoxLayout();
    auto* resetBtn = new QPushButton(QStringLiteral("Reset Default Hotkeys"), this);
    connect(resetBtn, &QPushButton::clicked, this, &SettingsDialog::resetDefaults);
    btnRow->addWidget(resetBtn);
    btnRow->addStretch(1);

    applyButton_ = new QPushButton(QStringLiteral("Apply"), this);
    connect(applyButton_, &QPushButton::clicked, this, [this]() { (void)applyChanges(); });
    btnRow->addWidget(applyButton_);

    okButton_ = new QPushButton(QStringLiteral("OK"), this);
    okButton_->setDefault(true);
    connect(okButton_, &QPushButton::clicked, this, [this]() {
        if (applyChanges()) {
            accept();
        }
    });
    btnRow->addWidget(okButton_);

    auto* cancelBtn = new QPushButton(QStringLiteral("Cancel"), this);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    btnRow->addWidget(cancelBtn);

    root->addLayout(btnRow);

    refreshStartupUi();
    validateDraftLive();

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

core::HotkeyBindingSet SettingsDialog::currentUiBindings() const {
    return {
        .capture = captureInput_->hotkeyText().toStdString(),
        .pinClipboard = pinClipboardInput_->hotkeyText().toStdString(),
        .togglePins = togglePinsInput_->hotkeyText().toStdString(),
    };
}

bool SettingsDialog::isAnyHotkeyRecording() const noexcept {
    return (captureInput_ != nullptr && captureInput_->isRecording()) ||
           (pinClipboardInput_ != nullptr && pinClipboardInput_->isRecording()) ||
           (togglePinsInput_ != nullptr && togglePinsInput_->isRecording());
}

void SettingsDialog::onHotkeyRecordingChanged(HotkeyInputWidget* source, bool recording) {
    if (recording) {
        if (captureInput_ != nullptr && captureInput_ != source) {
            captureInput_->cancelRecording();
        }
        if (pinClipboardInput_ != nullptr && pinClipboardInput_ != source) {
            pinClipboardInput_->cancelRecording();
        }
        if (togglePinsInput_ != nullptr && togglePinsInput_ != source) {
            togglePinsInput_->cancelRecording();
        }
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
    if (captureInput_ != nullptr) {
        captureInput_->cancelRecording();
    }
    if (pinClipboardInput_ != nullptr) {
        pinClipboardInput_->cancelRecording();
    }
    if (togglePinsInput_ != nullptr) {
        togglePinsInput_->cancelRecording();
    }
    syncHotkeySuspension();
}

void SettingsDialog::refreshStartupUi() {
    const platform::StartupQueryResult query = startupManager_.queryStatus();
    initialStartupChecked_ = (query.status == platform::StartupStatus::EnabledCurrentPath);
    startupCheckBox_->setChecked(initialStartupChecked_);

    const bool darkBg = palette().color(QPalette::Window).lightness() < 128;
    const QString warnStyle = darkBg
        ? QStringLiteral("color: #FBBF24; font-size: 11px;")
        : QStringLiteral("color: #B45309; font-size: 11px;");
    const QString errStyle = darkBg
        ? QStringLiteral("color: #F87171; font-size: 11px;")
        : QStringLiteral("color: #DC2626; font-size: 11px;");

    if (!query.errorMessage.empty()) {
        startupNoteLabel_->setStyleSheet(errStyle);
        startupNoteLabel_->setText(QString::fromUtf8(query.errorMessage));
        startupNoteLabel_->show();
        return;
    }

    if (query.status == platform::StartupStatus::EnabledDifferentPath) {
        const QString nativeRegisteredPath =
            QDir::toNativeSeparators(QString::fromUtf8(query.registeredPath));
        QString note = QStringLiteral(
                           "Startup currently points to a different location:\n%1\n"
                           "Check the box above and click Apply to update it to this folder.")
                           .arg(nativeRegisteredPath);
        if (query.disabledByTaskManager) {
            note += QStringLiteral(
                "\nNote: Currently disabled in Windows Task Manager → Startup apps.");
        }
        startupNoteLabel_->setStyleSheet(warnStyle);
        startupNoteLabel_->setText(note);
        startupNoteLabel_->show();
        return;
    }

    if (query.status == platform::StartupStatus::EnabledCurrentPath &&
        query.disabledByTaskManager) {
        startupNoteLabel_->setStyleSheet(warnStyle);
        startupNoteLabel_->setText(QStringLiteral(
            "Note: Currently disabled in Windows Task Manager → Startup apps."));
        startupNoteLabel_->show();
        return;
    }

    startupNoteLabel_->hide();
}

void SettingsDialog::validateDraftLive() {
    const auto validation = core::validateHotkeySet(currentUiBindings());
    if (!validation.ok) {
        showStatus(QString::fromStdString(validation.errorMessage), true);
        applyButton_->setEnabled(false);
        okButton_->setEnabled(false);
    } else {
        statusLabel_->hide();
        applyButton_->setEnabled(true);
        okButton_->setEnabled(true);
    }
}

bool SettingsDialog::applyChanges() {
    // Exit recording first so global hotkeys are unsuspended before transactional rebinding.
    cancelAllRecording();

    const core::HotkeyBindingSet uiBindings = currentUiBindings();
    const bool hotkeysEdited = (uiBindings != initialUiBindings_);
    const bool startupChanged = (startupCheckBox_->isChecked() != initialStartupChecked_);

    const bool shouldApplyHotkeys = hotkeysEdited || !startupChanged;
    if (shouldApplyHotkeys) {
        const auto res = hotkeyCoordinator_.applyHotkeys(uiBindings);
        if (!res.ok) {
            showStatus(QString::fromStdString(res.errorMessage), true);
            return false;
        }

        // Refresh canonical strings in UI fields after successful save.
        captureInput_->setHotkeyText(settings_.captureHotkey());
        pinClipboardInput_->setHotkeyText(settings_.pinClipboardHotkey());
        togglePinsInput_->setHotkeyText(settings_.togglePinsHotkey());
        initialUiBindings_ = currentUiBindings();
    }

    if (startupChanged) {
        const auto startupRes = startupManager_.setEnabled(startupCheckBox_->isChecked());
        if (!startupRes.ok) {
            refreshStartupUi();
            showStatus(QString::fromUtf8(startupRes.errorMessage), true);
            return false;
        }
        refreshStartupUi();
    }

    if (shouldApplyHotkeys && startupChanged) {
        showStatus(QStringLiteral("Global hotkeys and startup setting applied."), false);
    } else if (startupChanged) {
        showStatus(QStringLiteral("Windows startup setting updated."), false);
    } else {
        showStatus(QStringLiteral("Global hotkeys applied and saved to settings.ini."), false);
    }
    return true;
}

void SettingsDialog::resetDefaults() {
    cancelAllRecording();
    captureInput_->setHotkeyText(QString::fromLatin1(core::AppSettings::kDefaultCaptureHotkey));
    pinClipboardInput_->setHotkeyText(
        QString::fromLatin1(core::AppSettings::kDefaultPinClipboardHotkey));
    togglePinsInput_->setHotkeyText(
        QString::fromLatin1(core::AppSettings::kDefaultTogglePinsHotkey));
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
