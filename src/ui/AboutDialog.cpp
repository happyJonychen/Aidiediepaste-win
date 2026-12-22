#include "ui/AboutDialog.h"

#include "core/config/AppSettings.h"
#include "core/version/AppInfo.h"
#include "ui/AppIcon.h"
#include "ui/LocalizationManager.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPaintEvent>
#include <QPainter>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QtGlobal>

namespace aidiediepaste::ui {
namespace {

class AboutEmblemWidget final : public QWidget {
public:
    explicit AboutEmblemWidget(QWidget* parent = nullptr)
        : QWidget(parent) {
        setFixedSize(64, 64);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAutoFillBackground(false);
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        paintAppIcon(painter, QRectF(rect()), false);
    }
};

} // namespace

AboutDialog::AboutDialog(const core::AppSettings& settings,
                         LocalizationManager& localization,
                         QWidget* parent)
    : QDialog(parent),
      settings_(settings),
      localization_(localization) {
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setMinimumWidth(480);

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(20, 20, 20, 16);
    rootLayout->setSpacing(12);

    auto* headerRow = new QHBoxLayout();
    headerRow->setSpacing(14);

    auto* emblem = new AboutEmblemWidget(this);
    headerRow->addWidget(emblem, 0, Qt::AlignTop);

    auto* headerTextCol = new QVBoxLayout();
    headerTextCol->setContentsMargins(0, 2, 0, 0);
    headerTextCol->setSpacing(6);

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
    headerTextCol->addWidget(titleLabel);

    summaryLabel_ = new QLabel(this);
    summaryLabel_->setWordWrap(true);
    headerTextCol->addWidget(summaryLabel_);

    headerRow->addLayout(headerTextCol, 1);
    rootLayout->addLayout(headerRow);

    configLabel_ = new QLabel(this);
    configLabel_->setWordWrap(true);
    configLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    rootLayout->addWidget(configLabel_);

    auto* separator = new QFrame(this);
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Sunken);
    rootLayout->addWidget(separator);

    qtNoticeLabel_ = new QLabel(this);
    qtNoticeLabel_->setWordWrap(true);
    qtNoticeLabel_->setOpenExternalLinks(true);
    qtNoticeLabel_->setTextInteractionFlags(Qt::TextBrowserInteraction);
    rootLayout->addWidget(qtNoticeLabel_);

    auto* buttonRow = new QHBoxLayout();
    licensesButton_ = new QPushButton(this);
    connect(licensesButton_, &QPushButton::clicked, this,
            &AboutDialog::openThirdPartyLicensesFolder);
    buttonRow->addWidget(licensesButton_);

    userGuideButton_ = new QPushButton(this);
    connect(userGuideButton_, &QPushButton::clicked, this, &AboutDialog::userGuideRequested);
    buttonRow->addWidget(userGuideButton_);

    checkForUpdatesButton_ = new QPushButton(this);
    connect(checkForUpdatesButton_,
            &QPushButton::clicked,
            this,
            &AboutDialog::checkForUpdatesRequested);
    buttonRow->addWidget(checkForUpdatesButton_);

    buttonRow->addStretch(1);

    closeButton_ = new QPushButton(this);
    closeButton_->setDefault(true);
    connect(closeButton_, &QPushButton::clicked, this, &QDialog::accept);
    buttonRow->addWidget(closeButton_);

    rootLayout->addLayout(buttonRow);

    connect(&localization_, &LocalizationManager::languageChanged, this, &AboutDialog::retranslateUi);
    retranslateUi();
}

void AboutDialog::retranslateUi() {
    setWindowTitle(localization_.tr(core::TextKey::AboutWindowTitle));
    summaryLabel_->setText(localization_.tr(core::TextKey::AboutSummary));

    const auto& loc = settings_.location();
    const QString modeText = loc.usingFallback
        ? localization_.tr(core::TextKey::ConfigModeFallback)
        : localization_.tr(core::TextKey::ConfigModePortable);
    const QString settingsPath =
        QDir::toNativeSeparators(QString::fromStdWString(loc.settingsFile.wstring()));
    configLabel_->setText(localization_.tr(core::TextKey::AboutConfigInfoHtml)
                              .arg(modeText, settingsPath.toHtmlEscaped()));

    const QString qtRuntimeVersion = QString::fromLatin1(qVersion());
    const QString qtSourceUrl = QString::fromUtf8(
        core::kQtCorrespondingSourceUrl.data(),
        static_cast<qsizetype>(core::kQtCorrespondingSourceUrl.size()));
    qtNoticeLabel_->setText(localization_.tr(core::TextKey::AboutQtNoticeHtml)
                                .arg(qtRuntimeVersion, qtSourceUrl));

    licensesButton_->setText(localization_.tr(core::TextKey::AboutButtonOpenLicenses));
    userGuideButton_->setText(localization_.tr(core::TextKey::AboutButtonUserGuide));
    checkForUpdatesButton_->setText(localization_.tr(core::TextKey::AboutButtonCheckForUpdates));
    closeButton_->setText(localization_.tr(core::TextKey::QtButtonClose));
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
        localization_.tr(core::TextKey::AboutLicensesMissingTitle),
        localization_.tr(core::TextKey::AboutLicensesMissingMessage));
}

} // namespace aidiediepaste::ui
