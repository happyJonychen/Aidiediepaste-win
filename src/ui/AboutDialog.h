#pragma once

#include <QDialog>

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::ui {

class AboutDialog final : public QDialog {
    Q_OBJECT

public:
    explicit AboutDialog(const core::AppSettings& settings, QWidget* parent = nullptr);

private:
    void openThirdPartyLicensesFolder();
};

} // namespace aidiediepaste::ui
