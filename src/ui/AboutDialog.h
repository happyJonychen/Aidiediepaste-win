#pragma once

#include <QDialog>

class QLabel;
class QPushButton;

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::ui {

class LocalizationManager;

class AboutDialog final : public QDialog {
    Q_OBJECT

public:
    AboutDialog(const core::AppSettings& settings,
                LocalizationManager& localization,
                QWidget* parent = nullptr);

signals:
    void userGuideRequested();
    void checkForUpdatesRequested();

private:
    void retranslateUi();
    void openThirdPartyLicensesFolder();

    const core::AppSettings& settings_;
    LocalizationManager& localization_;

    QLabel* summaryLabel_ = nullptr;
    QLabel* configLabel_ = nullptr;
    QLabel* qtNoticeLabel_ = nullptr;
    QPushButton* licensesButton_ = nullptr;
    QPushButton* userGuideButton_ = nullptr;
    QPushButton* checkForUpdatesButton_ = nullptr;
    QPushButton* closeButton_ = nullptr;
};

} // namespace aidiediepaste::ui
