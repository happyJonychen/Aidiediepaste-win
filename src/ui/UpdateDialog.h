#pragma once

#include "core/update/UpdateTypes.h"
#include "platform/IUpdateService.h"

#include <QDialog>
#include <QString>

#include <atomic>
#include <filesystem>
#include <memory>

class QLabel;
class QProgressBar;
class QPushButton;
class QTextBrowser;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::ui {

class LocalizationManager;

// Modeless, single-instance update dialog (Qt::WA_DeleteOnClose -> 0 KB retained when closed).
// Runs WinHTTP checks and streaming download/SHA-256/miniz extraction off the GUI thread.
class UpdateDialog final : public QDialog {
    Q_OBJECT

public:
    UpdateDialog(core::AppSettings& settings,
                 LocalizationManager& localization,
                 platform::IUpdateService& updateService,
                 std::filesystem::path installDir,
                 QWidget* parent = nullptr);
    ~UpdateDialog() override;

    // Starts a fresh live GitHub Releases check (ignores skipped_version on manual check).
    void startManualCheck();

    // Opens directly into UpdateAvailable using a release already fetched by the silent startup check.
    void showPreFetchedRelease(const core::UpdateReleaseInfo& release);

    // Transitions cleanly from Restarting to Error if launching the staged updater helper fails.
    void showLaunchError(const QString& detail);

    // Explicitly permits closing the dialog while in UiState::Restarting during app shutdown.
    void allowCloseForRestart() noexcept;

    [[nodiscard]] bool isRestartingState() const noexcept { return state_ == UiState::Restarting; }
    [[nodiscard]] bool isErrorState() const noexcept { return state_ == UiState::Error; }
    [[nodiscard]] QString lastErrorDetail() const { return lastErrorDetail_; }

signals:
    void updateReadyToRestart(const aidiediepaste::platform::UpdateStageResult& staged);

protected:
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void reject() override;

private:
    enum class UiState {
        Checking,
        UpToDate,
        UpdateAvailable,
        Working,
        Restarting,
        Error,
    };

    void cancelActiveWorker();
    void startDownloadAndStage();
    void applyStateUi();
    void updateThemeStyles();
    void retranslateUi();
    [[nodiscard]] QString formatUpdateError(platform::UpdateErrorKind kind,
                                            int httpStatusCode) const;
    void openUrlSafely(const QString& urlText);

    core::AppSettings& settings_;
    LocalizationManager& localization_;
    platform::IUpdateService& updateService_;
    std::filesystem::path installDir_;

    std::shared_ptr<std::atomic_bool> activeCancelFlag_;
    UiState state_ = UiState::Checking;
    bool allowRestartClose_ = false;

    core::UpdateReleaseInfo currentRelease_;
    bool installDirWritable_ = true;
    platform::UpdateDownloadProgress lastProgress_{};
    platform::UpdateErrorKind lastErrorKind_ = platform::UpdateErrorKind::None;
    int lastHttpStatusCode_ = 0;
    QString lastErrorDetail_;

    QLabel* titleLabel_ = nullptr;
    QLabel* subtitleLabel_ = nullptr;
    QLabel* readOnlyWarningLabel_ = nullptr;
    QLabel* notesHeaderLabel_ = nullptr;
    QTextBrowser* notesBrowser_ = nullptr;
    QProgressBar* progressBar_ = nullptr;
    QLabel* statusDetailLabel_ = nullptr;

    QPushButton* skipButton_ = nullptr;
    QPushButton* laterOrCloseButton_ = nullptr;
    QPushButton* openPageButton_ = nullptr;
    QPushButton* retryButton_ = nullptr;
    QPushButton* downloadButton_ = nullptr;
    QPushButton* cancelWorkButton_ = nullptr;
};

} // namespace aidiediepaste::ui
