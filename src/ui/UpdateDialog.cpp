#include "ui/UpdateDialog.h"

#include "core/config/AppSettings.h"
#include "core/i18n/TranslationCatalog.h"
#include "core/update/UpdateUtils.h"
#include "core/version/AppInfo.h"
#include "ui/LocalizationManager.h"

#include <QCloseEvent>
#include <QDesktopServices>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QPalette>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QTextBrowser>
#include <QThreadPool>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariant>

namespace aidiediepaste::ui {
namespace {

// Hardened read-only Markdown viewer (Safeguard 4):
// blocks external/remote resource loads in loadResource() and opens ONLY https:// links.
class SafeReleaseNotesBrowser final : public QTextBrowser {
public:
    explicit SafeReleaseNotesBrowser(QWidget* parent = nullptr)
        : QTextBrowser(parent) {
        setReadOnly(true);
        setOpenExternalLinks(false);
        setOpenLinks(false);
        setMinimumHeight(140);
        setMaximumHeight(220);
    }

protected:
    QVariant loadResource(int type, const QUrl& name) override {
        if (!name.scheme().isEmpty()) {
            return {};
        }
        return QTextBrowser::loadResource(type, name);
    }
};

QString qStringFromUtf8View(std::string_view sv) {
    return QString::fromUtf8(sv.data(), static_cast<qsizetype>(sv.size()));
}

} // namespace

UpdateDialog::UpdateDialog(core::AppSettings& settings,
                           LocalizationManager& localization,
                           platform::IUpdateService& updateService,
                           std::filesystem::path installDir,
                           QWidget* parent)
    : QDialog(parent),
      settings_(settings),
      localization_(localization),
      updateService_(updateService),
      installDir_(std::move(installDir)) {
    setAttribute(Qt::WA_DeleteOnClose, true);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setMinimumWidth(480);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(10);

    titleLabel_ = new QLabel(this);
    titleLabel_->setWordWrap(true);
    QFont titleFont = titleLabel_->font();
    titleFont.setPointSize(titleFont.pointSize() + 2);
    titleFont.setWeight(QFont::DemiBold);
    titleLabel_->setFont(titleFont);
    root->addWidget(titleLabel_);

    subtitleLabel_ = new QLabel(this);
    subtitleLabel_->setWordWrap(true);
    subtitleLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(subtitleLabel_);

    readOnlyWarningLabel_ = new QLabel(this);
    readOnlyWarningLabel_->setWordWrap(true);
    readOnlyWarningLabel_->hide();
    root->addWidget(readOnlyWarningLabel_);

    notesHeaderLabel_ = new QLabel(this);
    QFont headerFont = notesHeaderLabel_->font();
    headerFont.setWeight(QFont::DemiBold);
    notesHeaderLabel_->setFont(headerFont);
    notesHeaderLabel_->hide();
    root->addWidget(notesHeaderLabel_);

    notesBrowser_ = new SafeReleaseNotesBrowser(this);
    connect(notesBrowser_, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
        if (url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0) {
            QDesktopServices::openUrl(url);
        }
    });
    notesBrowser_->hide();
    root->addWidget(notesBrowser_, 1);

    progressBar_ = new QProgressBar(this);
    progressBar_->setTextVisible(false);
    progressBar_->setFixedHeight(8);
    progressBar_->hide();
    root->addWidget(progressBar_);

    statusDetailLabel_ = new QLabel(this);
    statusDetailLabel_->setWordWrap(true);
    statusDetailLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statusDetailLabel_->hide();
    root->addWidget(statusDetailLabel_);

    auto* buttonRow = new QHBoxLayout();
    buttonRow->setSpacing(8);

    skipButton_ = new QPushButton(this);
    connect(skipButton_, &QPushButton::clicked, this, [this]() {
        if (!currentRelease_.version.empty()) {
            settings_.setSkippedUpdateVersion(qStringFromUtf8View(currentRelease_.version));
        }
        accept();
    });
    buttonRow->addWidget(skipButton_);

    openPageButton_ = new QPushButton(this);
    connect(openPageButton_, &QPushButton::clicked, this, [this]() {
        const QString url = !currentRelease_.releasePageUrl.empty()
            ? qStringFromUtf8View(currentRelease_.releasePageUrl)
            : qStringFromUtf8View(core::kGitHubReleasesPageUrl);
        openUrlSafely(url);
    });
    buttonRow->addWidget(openPageButton_);

    buttonRow->addStretch(1);

    retryButton_ = new QPushButton(this);
    connect(retryButton_, &QPushButton::clicked, this, &UpdateDialog::startManualCheck);
    buttonRow->addWidget(retryButton_);

    downloadButton_ = new QPushButton(this);
    connect(downloadButton_, &QPushButton::clicked, this, &UpdateDialog::startDownloadAndStage);
    buttonRow->addWidget(downloadButton_);

    cancelWorkButton_ = new QPushButton(this);
    connect(cancelWorkButton_, &QPushButton::clicked, this, [this]() {
        cancelActiveWorker();
        reject();
    });
    buttonRow->addWidget(cancelWorkButton_);

    laterOrCloseButton_ = new QPushButton(this);
    connect(laterOrCloseButton_, &QPushButton::clicked, this, &QDialog::reject);
    buttonRow->addWidget(laterOrCloseButton_);

    root->addLayout(buttonRow);

    connect(&localization_, &LocalizationManager::languageChanged, this, &UpdateDialog::retranslateUi);

    updateThemeStyles();
    retranslateUi();
}

UpdateDialog::~UpdateDialog() {
    cancelActiveWorker();
}

void UpdateDialog::cancelActiveWorker() {
    if (activeCancelFlag_) {
        activeCancelFlag_->store(true, std::memory_order_relaxed);
        updateService_.cancelActiveRequests(activeCancelFlag_.get());
    }
}

void UpdateDialog::startManualCheck() {
    cancelActiveWorker();
    activeCancelFlag_ = std::make_shared<std::atomic_bool>(false);
    const auto cancelToken = activeCancelFlag_;

    currentRelease_ = {};
    lastErrorKind_ = platform::UpdateErrorKind::None;
    lastHttpStatusCode_ = 0;
    lastErrorDetail_.clear();
    allowRestartClose_ = false;
    state_ = UiState::Checking;
    applyStateUi();

    QPointer<UpdateDialog> self(this);
    platform::IUpdateService* updateService = &updateService_;
    const std::string currentVer(core::kAppVersion);

    QThreadPool::globalInstance()->start([updateService, self, cancelToken, currentVer]() {
        const platform::UpdateCheckResult res =
            updateService->checkLatestRelease(currentVer, *cancelToken);

        QMetaObject::invokeMethod(
            self,
            [self, cancelToken, res]() {
                if (!self || cancelToken->load(std::memory_order_relaxed) ||
                    self->activeCancelFlag_ != cancelToken) {
                    return;
                }
                if (!res.ok) {
                    if (res.errorKind == platform::UpdateErrorKind::Cancelled) {
                        return;
                    }
                    self->lastErrorKind_ = res.errorKind;
                    self->lastHttpStatusCode_ = res.httpStatusCode;
                    self->lastErrorDetail_ = qStringFromUtf8View(res.errorDetail);
                    self->state_ = UiState::Error;
                    self->applyStateUi();
                    return;
                }

                if (!res.updateAvailable) {
                    self->state_ = UiState::UpToDate;
                    self->applyStateUi();
                    return;
                }

                self->showPreFetchedRelease(res.release);
            },
            Qt::QueuedConnection);
    });
}

void UpdateDialog::showPreFetchedRelease(const core::UpdateReleaseInfo& release) {
    cancelActiveWorker();
    currentRelease_ = release;
    lastErrorKind_ = platform::UpdateErrorKind::None;
    lastHttpStatusCode_ = 0;
    lastErrorDetail_.clear();
    allowRestartClose_ = false;

    std::string writeReason;
    installDirWritable_ = updateService_.isInstallDirectoryWritable(installDir_, writeReason);

    if (currentRelease_.releaseNotesMarkdown.empty()) {
        notesBrowser_->setPlainText(localization_.tr(core::TextKey::UpdateNoReleaseNotes));
    } else {
        notesBrowser_->setMarkdown(qStringFromUtf8View(currentRelease_.releaseNotesMarkdown));
    }

    state_ = UiState::UpdateAvailable;
    applyStateUi();
}

void UpdateDialog::startDownloadAndStage() {
    std::string writeReason;
    installDirWritable_ = updateService_.isInstallDirectoryWritable(installDir_, writeReason);
    if (!installDirWritable_) {
        applyStateUi();
        return;
    }

    cancelActiveWorker();
    activeCancelFlag_ = std::make_shared<std::atomic_bool>(false);
    const auto cancelToken = activeCancelFlag_;
    const core::UpdateReleaseInfo releaseCopy = currentRelease_;

    lastProgress_ = {platform::UpdateStagePhase::FetchingChecksums, 0, releaseCopy.zipSizeBytes};
    allowRestartClose_ = false;
    state_ = UiState::Working;
    applyStateUi();

    QPointer<UpdateDialog> self(this);
    platform::IUpdateService* updateService = &updateService_;

    QThreadPool::globalInstance()->start([updateService, self, cancelToken, releaseCopy]() {
        const platform::UpdateStageResult stageRes = updateService->downloadVerifyAndStage(
            releaseCopy,
            *cancelToken,
            [self, cancelToken](const platform::UpdateDownloadProgress& prog) {
                QMetaObject::invokeMethod(
                    self,
                    [self, cancelToken, prog]() {
                        if (!self || cancelToken->load(std::memory_order_relaxed) ||
                            self->activeCancelFlag_ != cancelToken ||
                            self->state_ != UiState::Working) {
                            return;
                        }
                        self->lastProgress_ = prog;
                        self->applyStateUi();
                    },
                    Qt::QueuedConnection);
            });

        QMetaObject::invokeMethod(
            self,
            [self, cancelToken, stageRes]() {
                if (!self || cancelToken->load(std::memory_order_relaxed) ||
                    self->activeCancelFlag_ != cancelToken) {
                    return;
                }
                if (!stageRes.ok) {
                    if (stageRes.errorKind == platform::UpdateErrorKind::Cancelled) {
                        return;
                    }
                    self->lastErrorKind_ = stageRes.errorKind;
                    self->lastHttpStatusCode_ = stageRes.httpStatusCode;
                    self->lastErrorDetail_ = qStringFromUtf8View(stageRes.errorDetail);
                    self->state_ = UiState::Error;
                    self->applyStateUi();
                    return;
                }

                self->state_ = UiState::Restarting;
                self->applyStateUi();
                emit self->updateReadyToRestart(stageRes);
            },
            Qt::QueuedConnection);
    });
}

void UpdateDialog::showLaunchError(const QString& detail) {
    allowRestartClose_ = false;
    lastErrorKind_ = platform::UpdateErrorKind::LaunchHelperFailed;
    lastHttpStatusCode_ = 0;
    lastErrorDetail_ = detail;
    state_ = UiState::Error;
    applyStateUi();
}

void UpdateDialog::allowCloseForRestart() noexcept {
    allowRestartClose_ = true;
}

void UpdateDialog::changeEvent(QEvent* event) {
    if (event != nullptr && event->type() == QEvent::PaletteChange) {
        updateThemeStyles();
    }
    QDialog::changeEvent(event);
}

void UpdateDialog::closeEvent(QCloseEvent* event) {
    if (state_ == UiState::Restarting) {
        // Never block programmatic closes (QCoreApplication::quit() -> tryCloseAllWindows(),
        // TrayController::closeOpenDialogs(), or explicit prepareForUpdateRestart()).
        // Note: QDialog::closeEvent() routes through reject() and calls event->ignore() if
        // reject() returns early, which would abort QCoreApplication::quit() completely!
        if (allowRestartClose_ || (event != nullptr && !event->spontaneous())) {
            cancelActiveWorker();
            if (event != nullptr) {
                event->accept();
            }
            QWidget::closeEvent(event);
            return;
        }
        if (event != nullptr) {
            event->ignore();
        }
        return;
    }
    cancelActiveWorker();
    QDialog::closeEvent(event);
}

void UpdateDialog::reject() {
    if (state_ == UiState::Restarting && !allowRestartClose_) {
        return;
    }
    cancelActiveWorker();
    QDialog::reject();
}

void UpdateDialog::updateThemeStyles() {
    const bool dark = palette().color(QPalette::Window).lightness() < 128;
    const QString warnStyle = dark
        ? QStringLiteral(
              "QLabel { background-color: #3A2A12; color: #FDE68A; "
              "border: 1px solid #92400E; border-radius: 6px; padding: 8px 10px; }")
        : QStringLiteral(
              "QLabel { background-color: #FFFBEB; color: #92400E; "
              "border: 1px solid #FDE68A; border-radius: 6px; padding: 8px 10px; }");
    readOnlyWarningLabel_->setStyleSheet(warnStyle);

    const QString mutedStyle = dark
        ? QStringLiteral("QLabel { color: #A6AAC4; }")
        : QStringLiteral("QLabel { color: #5A5D7A; }");
    statusDetailLabel_->setStyleSheet(mutedStyle);
}

void UpdateDialog::retranslateUi() {
    setWindowTitle(localization_.tr(core::TextKey::UpdateWindowTitle));
    notesHeaderLabel_->setText(localization_.tr(core::TextKey::UpdateReleaseNotesLabel));
    readOnlyWarningLabel_->setText(localization_.tr(core::TextKey::UpdateReadOnlyWarning));
    skipButton_->setText(localization_.tr(core::TextKey::UpdateButtonSkipVersion));
    downloadButton_->setText(localization_.tr(core::TextKey::UpdateButtonDownloadAndUpdate));
    retryButton_->setText(localization_.tr(core::TextKey::UpdateButtonRetry));
    cancelWorkButton_->setText(localization_.tr(core::TextKey::QtButtonCancel));

    if (state_ == UiState::UpdateAvailable && currentRelease_.releaseNotesMarkdown.empty()) {
        notesBrowser_->setPlainText(localization_.tr(core::TextKey::UpdateNoReleaseNotes));
    }

    applyStateUi();
}

void UpdateDialog::applyStateUi() {
    const QString currentVer = qStringFromUtf8View(core::kAppVersion);

    readOnlyWarningLabel_->hide();
    notesHeaderLabel_->hide();
    notesBrowser_->hide();
    progressBar_->hide();
    statusDetailLabel_->hide();

    skipButton_->hide();
    openPageButton_->hide();
    retryButton_->hide();
    downloadButton_->hide();
    cancelWorkButton_->hide();
    laterOrCloseButton_->hide();

    downloadButton_->setDefault(false);
    openPageButton_->setDefault(false);
    retryButton_->setDefault(false);
    laterOrCloseButton_->setDefault(false);

    switch (state_) {
    case UiState::Checking:
        titleLabel_->setText(localization_.tr(core::TextKey::UpdateCheckingStatus));
        subtitleLabel_->clear();
        subtitleLabel_->hide();
        progressBar_->setRange(0, 0);
        progressBar_->show();
        cancelWorkButton_->show();
        cancelWorkButton_->setEnabled(true);
        break;

    case UiState::UpToDate:
        titleLabel_->setText(localization_.tr(core::TextKey::UpdateUpToDateTitle));
        subtitleLabel_->setText(
            localization_.tr(core::TextKey::UpdateUpToDateMessage).arg(currentVer));
        subtitleLabel_->show();
        laterOrCloseButton_->setText(localization_.tr(core::TextKey::QtButtonClose));
        laterOrCloseButton_->setDefault(true);
        laterOrCloseButton_->show();
        break;

    case UiState::UpdateAvailable: {
        const QString latestVer = qStringFromUtf8View(currentRelease_.version);
        const QString sizeStr = qStringFromUtf8View(core::formatByteSize(currentRelease_.zipSizeBytes));
        titleLabel_->setText(localization_.tr(core::TextKey::UpdateAvailableTitle));
        subtitleLabel_->setText(
            localization_.tr(core::TextKey::UpdateVersionSummary)
                .arg(currentVer, latestVer, sizeStr));
        subtitleLabel_->show();

        readOnlyWarningLabel_->setVisible(!installDirWritable_);
        notesHeaderLabel_->show();
        notesBrowser_->show();

        skipButton_->show();
        openPageButton_->setText(localization_.tr(core::TextKey::UpdateButtonOpenReleasePage));
        openPageButton_->show();

        laterOrCloseButton_->setText(localization_.tr(core::TextKey::UpdateButtonLater));
        laterOrCloseButton_->show();

        if (installDirWritable_) {
            downloadButton_->setEnabled(true);
            downloadButton_->setDefault(true);
            downloadButton_->show();
        } else {
            downloadButton_->setEnabled(false);
            downloadButton_->hide();
            openPageButton_->setDefault(true);
        }
        break;
    }

    case UiState::Working: {
        const QString latestVer = qStringFromUtf8View(currentRelease_.version);
        titleLabel_->setText(localization_.tr(core::TextKey::UpdateAvailableTitle));
        subtitleLabel_->setText(QStringLiteral("v%1  →  v%2").arg(currentVer, latestVer));
        subtitleLabel_->show();

        switch (lastProgress_.phase) {
        case platform::UpdateStagePhase::FetchingChecksums:
            progressBar_->setRange(0, 0);
            statusDetailLabel_->setText(
                localization_.tr(core::TextKey::UpdateStageFetchingChecksums));
            break;
        case platform::UpdateStagePhase::DownloadingZip:
            if (lastProgress_.totalBytes > 0) {
                const int permille = static_cast<int>(
                    std::min<std::uint64_t>(
                        1000ULL,
                        (lastProgress_.bytesReceived * 1000ULL) / lastProgress_.totalBytes));
                progressBar_->setRange(0, 1000);
                progressBar_->setValue(permille);
                statusDetailLabel_->setText(
                    localization_.tr(core::TextKey::UpdateStageDownloading)
                        .arg(qStringFromUtf8View(core::formatByteSize(lastProgress_.bytesReceived)),
                             qStringFromUtf8View(core::formatByteSize(lastProgress_.totalBytes))));
            } else {
                progressBar_->setRange(0, 0);
                statusDetailLabel_->setText(
                    localization_.tr(core::TextKey::UpdateStageDownloadingUnknown)
                        .arg(qStringFromUtf8View(core::formatByteSize(lastProgress_.bytesReceived))));
            }
            break;
        case platform::UpdateStagePhase::VerifyingSha256:
            progressBar_->setRange(0, 0);
            statusDetailLabel_->setText(localization_.tr(core::TextKey::UpdateStageVerifying));
            break;
        case platform::UpdateStagePhase::ExtractingZip:
            progressBar_->setRange(0, 0);
            statusDetailLabel_->setText(localization_.tr(core::TextKey::UpdateStageExtracting));
            break;
        }
        progressBar_->show();
        statusDetailLabel_->show();
        cancelWorkButton_->show();
        cancelWorkButton_->setEnabled(true);
        break;
    }

    case UiState::Restarting:
        titleLabel_->setText(localization_.tr(core::TextKey::UpdateStageRestarting));
        subtitleLabel_->clear();
        subtitleLabel_->hide();
        progressBar_->setRange(0, 0);
        progressBar_->show();
        break;

    case UiState::Error:
        titleLabel_->setText(localization_.tr(core::TextKey::UpdateErrorTitle));
        subtitleLabel_->setText(formatUpdateError(lastErrorKind_, lastHttpStatusCode_));
        subtitleLabel_->show();
        if (!lastErrorDetail_.isEmpty()) {
            statusDetailLabel_->setText(lastErrorDetail_);
            statusDetailLabel_->show();
        }

        openPageButton_->setText(localization_.tr(core::TextKey::UpdateButtonOpenReleasesBrowser));
        openPageButton_->show();
        retryButton_->setDefault(true);
        retryButton_->show();
        laterOrCloseButton_->setText(localization_.tr(core::TextKey::QtButtonClose));
        laterOrCloseButton_->show();
        break;
    }

    adjustSize();
}

QString UpdateDialog::formatUpdateError(platform::UpdateErrorKind kind,
                                        int httpStatusCode) const {
    switch (kind) {
    case platform::UpdateErrorKind::Timeout:
        return localization_.tr(core::TextKey::UpdateErrTimeout);
    case platform::UpdateErrorKind::RateLimited:
        return localization_.tr(core::TextKey::UpdateErrRateLimited);
    case platform::UpdateErrorKind::HttpError:
        return localization_.tr(core::TextKey::UpdateErrHttp).arg(httpStatusCode);
    case platform::UpdateErrorKind::DisallowedUrl:
    case platform::UpdateErrorKind::TooManyRedirects:
        return localization_.tr(core::TextKey::UpdateErrDisallowedUrl);
    case platform::UpdateErrorKind::ParseError:
        return localization_.tr(core::TextKey::UpdateErrParse);
    case platform::UpdateErrorKind::MissingAsset:
        return localization_.tr(core::TextKey::UpdateErrMissingAsset);
    case platform::UpdateErrorKind::Sha256Mismatch:
        return localization_.tr(core::TextKey::UpdateErrSha256Mismatch);
    case platform::UpdateErrorKind::ExtractionFailed:
    case platform::UpdateErrorKind::ZipSlipDetected:
    case platform::UpdateErrorKind::InvalidPackageLayout:
        return localization_.tr(core::TextKey::UpdateErrExtract);
    case platform::UpdateErrorKind::InstallDirReadOnly:
        return localization_.tr(core::TextKey::UpdateErrReadOnly);
    case platform::UpdateErrorKind::LaunchHelperFailed:
        return localization_.tr(core::TextKey::UpdateErrLaunchHelper);
    case platform::UpdateErrorKind::NetworkUnavailable:
    case platform::UpdateErrorKind::IoError:
    case platform::UpdateErrorKind::Cancelled:
    case platform::UpdateErrorKind::None:
        return localization_.tr(core::TextKey::UpdateErrNetwork);
    }
    return localization_.tr(core::TextKey::UpdateErrNetwork);
}

void UpdateDialog::openUrlSafely(const QString& urlText) {
    const QUrl url(urlText);
    if (url.isValid() && url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0) {
        QDesktopServices::openUrl(url);
    }
}

} // namespace aidiediepaste::ui
