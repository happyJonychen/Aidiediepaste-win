#include "ui/SettingsDialog.h"

#include "core/config/AppSettings.h"
#include "ui/HotkeyCoordinator.h"
#include "ui/HotkeyInputWidget.h"

#include <QDesktopServices>
#include <QDir>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

namespace aidiediepaste::ui {

SettingsDialog::SettingsDialog(core::AppSettings& settings,
                               HotkeyCoordinator& hotkeyCoordinator,
                               QWidget* parent)
    : QDialog(parent),
      settings_(settings),
      hotkeyCoordinator_(hotkeyCoordinator) {
    setWindowTitle(QStringLiteral("Aidiediepaste Settings"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setMinimumWidth(460);

    // Suspend global hotkeys while recording shortcuts; resume automatically when dialog closes.
    hotkeyCoordinator_.suspendHotkeys();
    connect(this, &QDialog::finished, this, [this](int /*result*/) {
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

    auto* hintLabel = new QLabel(
        QStringLiteral("Click a field and press a key combination (e.g. F1, F3, Shift+F3, "
                       "Ctrl+Shift+A, PrintScreen). Press Backspace or Clear to unbind."),
        hotkeysGroup);
    hintLabel->setWordWrap(true);
    hintLabel->setStyleSheet(QStringLiteral("color: #64748B; font-size: 11px;"));
    form->addRow(hintLabel);

    statusLabel_ = new QLabel(hotkeysGroup);
    statusLabel_->setWordWrap(true);
    statusLabel_->hide();
    form->addRow(statusLabel_);

    root->addWidget(hotkeysGroup);

    // 2. Portable Configuration Group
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

    // 3. Bottom Action Buttons
    auto* btnRow = new QHBoxLayout();
    auto* resetBtn = new QPushButton(QStringLiteral("Reset Defaults"), this);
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

    validateDraftLive();
}

SettingsDialog::~SettingsDialog() {
    hotkeyCoordinator_.resumeHotkeys();
}

core::HotkeyBindingSet SettingsDialog::currentUiBindings() const {
    return {
        .capture = captureInput_->hotkeyText().toStdString(),
        .pinClipboard = pinClipboardInput_->hotkeyText().toStdString(),
        .togglePins = togglePinsInput_->hotkeyText().toStdString(),
    };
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
    const auto res = hotkeyCoordinator_.applyHotkeys(currentUiBindings());
    if (!res.ok) {
        showStatus(QString::fromStdString(res.errorMessage), true);
        return false;
    }

    // Refresh canonical strings in UI fields after successful save.
    captureInput_->setHotkeyText(settings_.captureHotkey());
    pinClipboardInput_->setHotkeyText(settings_.pinClipboardHotkey());
    togglePinsInput_->setHotkeyText(settings_.togglePinsHotkey());
    showStatus(QStringLiteral("Global hotkeys applied and saved to settings.ini."), false);
    return true;
}

void SettingsDialog::resetDefaults() {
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
