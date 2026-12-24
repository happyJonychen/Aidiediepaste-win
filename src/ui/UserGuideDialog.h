#pragma once

#include <QDialog>

class QComboBox;
class QEvent;
class QKeyEvent;
class QLabel;
class QPushButton;
class QWidget;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::platform {
class IScrollHelper;
}

namespace aidiediepaste::ui {

class HotkeyCoordinator;
class LocalizationManager;

// Compact, bilingual, pure-QPainter 5-page First-Run User Guide dialog.
// - Lazily created and destroyed on close (Qt::WA_DeleteOnClose -> 0 KB idle memory).
// - Displays live configured shortcuts from AppSettings and retranslates live via LocalizationManager.
// - Marks [General]/onboarding_completed=true on every exit path (Finish, Skip, Try Capture, Esc, Close).
class UserGuideDialog final : public QDialog {
    Q_OBJECT

public:
    static constexpr int kPageCount = 5;

    UserGuideDialog(core::AppSettings& settings,
                    LocalizationManager& localization,
                    HotkeyCoordinator& hotkeyCoordinator,
                    platform::IScrollHelper* windowHelper = nullptr,
                    QWidget* parent = nullptr);
    ~UserGuideDialog() override = default;

    void done(int r) override;

signals:
    void tryCaptureNowRequested();

protected:
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void setCurrentPage(int index);
    void refreshPageContent();
    void syncLanguageComboFromManager();
    void retranslateUi();
    void updateThemeStyles();
    void markOnboardingCompletedOnce();

    [[nodiscard]] bool isDarkTheme() const noexcept;
    [[nodiscard]] QString formatEscapedShortcut(const QString& rawShortcut) const;
    [[nodiscard]] QString wrapThemedHtml(const QString& semanticBodyHtml) const;

    core::AppSettings& settings_;
    LocalizationManager& localization_;
    HotkeyCoordinator& hotkeyCoordinator_;
    platform::IScrollHelper* windowHelper_ = nullptr;

    QWidget* illustrationBanner_ = nullptr;
    QLabel* pageTitleLabel_ = nullptr;
    QLabel* stepCounterLabel_ = nullptr;
    QWidget* page1LanguageRow_ = nullptr;
    QLabel* languageLabel_ = nullptr;
    QComboBox* languageCombo_ = nullptr;
    QLabel* bodyLabel_ = nullptr;
    QWidget* stepDots_ = nullptr;

    QPushButton* skipButton_ = nullptr;
    QPushButton* prevButton_ = nullptr;
    QPushButton* nextButton_ = nullptr;
    QPushButton* tryCaptureButton_ = nullptr;
    QPushButton* finishButton_ = nullptr;

    int currentPage_ = 0;
    bool completionMarked_ = false;
};

} // namespace aidiediepaste::ui
