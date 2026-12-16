#include "ui/AboutDialog.h"

#include "core/config/AppSettings.h"
#include "core/version/AppInfo.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QtGlobal>

namespace aidiediepaste::ui {

AboutDialog::AboutDialog(const core::AppSettings& settings, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("About Aidiediepaste"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setMinimumWidth(480);

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(20, 20, 20, 16);
    rootLayout->setSpacing(12);

    auto* titleLabel = new QLabel(
        QStringLiteral("<b>%1 %2</b>")
            .arg(QString::fromUtf8(core::kAppName.data(),
                                   static_cast<qsizetype>(core::kAppName.size())),
                 QString::fromUtf8(core::kAppVersion.data(),
                                   static_cast<qsizetype>(core::kAppVersion.size()))),
        this);
    QFont titleFont = titleLabel->font();
    titleFont.setPointSize(titleFont.pointSize() + 4);
    titleLabel->setFont(titleFont);
    rootLayout->addWidget(titleLabel);

    auto* summaryLabel = new QLabel(
        QStringLiteral("Fast, lightweight, zero-install portable screenshot and "
                       "screen-pinning utility for Windows.\n"
                       "Licensed under the Apache License, Version 2.0."),
        this);
    summaryLabel->setWordWrap(true);
    rootLayout->addWidget(summaryLabel);

    const auto& loc = settings.location();
    const QString modeText = loc.usingFallback
        ? QStringLiteral("Fallback (Read-Only App Folder)")
        : QStringLiteral("Portable (Application Folder)");
    const QString settingsPath =
        QDir::toNativeSeparators(QString::fromStdWString(loc.settingsFile.wstring()));

    auto* configLabel = new QLabel(
        QStringLiteral("<b>Configuration Mode:</b> %1<br>"
                       "<b>Settings File:</b> <code>%2</code>")
            .arg(modeText, settingsPath.toHtmlEscaped()),
        this);
    configLabel->setWordWrap(true);
    configLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    rootLayout->addWidget(configLabel);

    auto* separator = new QFrame(this);
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Sunken);
    rootLayout->addWidget(separator);

    const QString qtRuntimeVersion = QString::fromLatin1(qVersion());
    const QString qtSourceUrl = QString::fromUtf8(
        core::kQtCorrespondingSourceUrl.data(),
        static_cast<qsizetype>(core::kQtCorrespondingSourceUrl.size()));

    auto* qtNoticeLabel = new QLabel(
        QStringLiteral(
            "<b>Qt LGPLv3 Notice</b><br>"
            "Aidiediepaste dynamically links Qt %1 (Qt Core, Qt Gui, Qt Widgets, and "
            "audited Windows platform/style plugins) under the <b>GNU Lesser General "
            "Public License v3 (LGPLv3)</b>.<br><br>"
            "You may replace the bundled Qt shared libraries with interface-compatible "
            "modified versions. Full license texts (LGPLv3, GPLv3, and bundled third-party "
            "notices) are provided in <code>THIRD_PARTY_LICENSES/</code>.<br><br>"
            "Corresponding Qt source code: <a href=\"%2\">%2</a>")
            .arg(qtRuntimeVersion, qtSourceUrl),
        this);
    qtNoticeLabel->setWordWrap(true);
    qtNoticeLabel->setOpenExternalLinks(true);
    qtNoticeLabel->setTextInteractionFlags(Qt::TextBrowserInteraction);
    rootLayout->addWidget(qtNoticeLabel);

    auto* buttonRow = new QHBoxLayout();
    auto* licensesButton = new QPushButton(QStringLiteral("Open Licenses Folder"), this);
    connect(licensesButton, &QPushButton::clicked, this,
            &AboutDialog::openThirdPartyLicensesFolder);
    buttonRow->addWidget(licensesButton);
    buttonRow->addStretch(1);

    auto* closeButton = new QPushButton(QStringLiteral("Close"), this);
    closeButton->setDefault(true);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    buttonRow->addWidget(closeButton);

    rootLayout->addLayout(buttonRow);
}

void AboutDialog::openThirdPartyLicensesFolder() {
    const QDir appDir(QCoreApplication::applicationDirPath());
    const QString packagedDir = appDir.filePath(QStringLiteral("THIRD_PARTY_LICENSES"));
    if (QFileInfo::exists(packagedDir)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(packagedDir));
        return;
    }

    QMessageBox::information(
        this,
        QStringLiteral("Third-Party Licenses"),
        QStringLiteral(
            "The bundled THIRD_PARTY_LICENSES folder was not found next to the executable.\n\n"
            "If you are running directly from a local CMake build directory, run "
            "scripts/package-portable.ps1 to generate the portable release bundle containing "
            "LICENSE and THIRD_PARTY_LICENSES/."));
}

} // namespace aidiediepaste::ui
