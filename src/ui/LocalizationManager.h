#pragma once

#include "core/i18n/AppLanguage.h"
#include "core/i18n/TranslationCatalog.h"
#include "platform/IClipboardService.h"
#include "platform/IStartupManager.h"

#include <QObject>
#include <QString>
#include <QTranslator>

#include <string>

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::ui {

// Translates Qt standard button/dialog captions (OK, Cancel, Apply, Close, Yes, No, Save, Open)
// directly from core::TranslationCatalog — zero external .qm files or LinguistTools needed.
class EmbeddedQtTranslator final : public QTranslator {
    Q_OBJECT

public:
    explicit EmbeddedQtTranslator(QObject* parent = nullptr);

    [[nodiscard]] QString translate(const char* context,
                                    const char* sourceText,
                                    const char* disambiguation = nullptr,
                                    int n = -1) const override;
};

// Owns active UI language state, detects Windows UI locale for Auto mode, manages
// EmbeddedQtTranslator install/remove lifecycle, and broadcasts live languageChanged updates.
class LocalizationManager final : public QObject {
    Q_OBJECT

public:
    explicit LocalizationManager(core::AppSettings& settings, QObject* parent = nullptr);
    ~LocalizationManager() override;

    [[nodiscard]] core::LanguagePreference preference() const noexcept { return preference_; }
    [[nodiscard]] core::ResolvedLanguage resolvedLanguage() const noexcept {
        return resolvedLanguage_;
    }

    // Persists preference to settings.ini, updates translator install/remove state,
    // and emits languageChanged() if the resolved language changed.
    void applyLanguagePreference(core::LanguagePreference preference);

    [[nodiscard]] QString tr(core::TextKey key) const;
    [[nodiscard]] static QString trFor(core::TextKey key, core::ResolvedLanguage lang);

    [[nodiscard]] QString formatStartupError(platform::StartupErrorKind kind,
                                             const std::string& systemDetail,
                                             const std::string& fallbackMessage) const;
    [[nodiscard]] QString formatClipboardError(platform::ClipboardErrorKind kind,
                                               const std::string& fallbackMessage) const;

signals:
    void languageChanged(core::ResolvedLanguage resolvedLanguage);

private:
    [[nodiscard]] static std::string detectSystemUiLocaleName();
    void syncQtTranslator(bool forceEmitReinstall = false);

    core::AppSettings& settings_;
    core::LanguagePreference preference_ = core::LanguagePreference::Auto;
    core::ResolvedLanguage resolvedLanguage_ = core::ResolvedLanguage::English;
    EmbeddedQtTranslator qtTranslator_;
    bool qtTranslatorInstalled_ = false;
};

} // namespace aidiediepaste::ui
