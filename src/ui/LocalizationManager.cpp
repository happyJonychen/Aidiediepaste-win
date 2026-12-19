#include "ui/LocalizationManager.h"

#include "core/config/AppSettings.h"

#include <QCoreApplication>
#include <QLocale>
#include <QStringList>

#include <cstring>
#include <string>
#include <string_view>

namespace aidiediepaste::ui {
namespace {

bool isSupportedQtContext(const char* context) noexcept {
    if (context == nullptr) {
        return false;
    }
    return std::strcmp(context, "QPlatformTheme") == 0 ||
           std::strcmp(context, "QDialogButtonBox") == 0 ||
           std::strcmp(context, "QMessageBox") == 0 ||
           std::strcmp(context, "QFileDialog") == 0;
}

std::string stripAmpersands(const char* text) {
    std::string out;
    if (text == nullptr) {
        return out;
    }
    for (const char* p = text; *p != '\0'; ++p) {
        if (*p != '&') {
            out.push_back(*p);
        }
    }
    return out;
}

} // namespace

EmbeddedQtTranslator::EmbeddedQtTranslator(QObject* parent)
    : QTranslator(parent) {}

QString EmbeddedQtTranslator::translate(const char* context,
                                        const char* sourceText,
                                        const char* /*disambiguation*/,
                                        int /*n*/) const {
    if (sourceText == nullptr || !isSupportedQtContext(context)) {
        return {};
    }

    const std::string clean = stripAmpersands(sourceText);
    constexpr auto kLang = core::ResolvedLanguage::SimplifiedChinese;

    if (clean == "OK") {
        return LocalizationManager::trFor(core::TextKey::QtButtonOk, kLang);
    }
    if (clean == "Cancel") {
        return LocalizationManager::trFor(core::TextKey::QtButtonCancel, kLang);
    }
    if (clean == "Apply") {
        return LocalizationManager::trFor(core::TextKey::QtButtonApply, kLang);
    }
    if (clean == "Close") {
        return LocalizationManager::trFor(core::TextKey::QtButtonClose, kLang);
    }
    if (clean == "Yes") {
        return LocalizationManager::trFor(core::TextKey::QtButtonYes, kLang);
    }
    if (clean == "No") {
        return LocalizationManager::trFor(core::TextKey::QtButtonNo, kLang);
    }
    if (clean == "Save") {
        return LocalizationManager::trFor(core::TextKey::QtButtonSave, kLang);
    }
    if (clean == "Open") {
        return LocalizationManager::trFor(core::TextKey::QtButtonOpen, kLang);
    }

    return {};
}

LocalizationManager::LocalizationManager(core::AppSettings& settings, QObject* parent)
    : QObject(parent),
      settings_(settings),
      qtTranslator_(this) {
    preference_ = settings_.uiLanguage();
    resolvedLanguage_ = core::resolveLanguage(preference_, detectSystemUiLocaleName());
    syncQtTranslator(false);
}

LocalizationManager::~LocalizationManager() {
    if (qtTranslatorInstalled_ && QCoreApplication::instance() != nullptr) {
        QCoreApplication::removeTranslator(&qtTranslator_);
        qtTranslatorInstalled_ = false;
    }
}

std::string LocalizationManager::detectSystemUiLocaleName() {
    const QLocale sys = QLocale::system();
    const QStringList uiLangs = sys.uiLanguages();
    if (!uiLangs.isEmpty() && !uiLangs.first().trimmed().isEmpty()) {
        return uiLangs.first().trimmed().toStdString();
    }
    return sys.name().toStdString();
}

void LocalizationManager::syncQtTranslator(bool /*forceEmitReinstall*/) {
    QCoreApplication* app = QCoreApplication::instance();
    if (app == nullptr) {
        return;
    }

    // Explicitly install for SimplifiedChinese and remove for English so QEvent::LanguageChange
    // fires cleanly on Qt standard dialogs and English mode has zero translator overhead.
    if (resolvedLanguage_ == core::ResolvedLanguage::SimplifiedChinese) {
        if (!qtTranslatorInstalled_) {
            qtTranslatorInstalled_ = app->installTranslator(&qtTranslator_);
        }
    } else {
        if (qtTranslatorInstalled_) {
            app->removeTranslator(&qtTranslator_);
            qtTranslatorInstalled_ = false;
        }
    }
}

void LocalizationManager::applyLanguagePreference(core::LanguagePreference preference) {
    preference_ = preference;
    settings_.setUiLanguage(preference_);

    const core::ResolvedLanguage nextResolved =
        core::resolveLanguage(preference_, detectSystemUiLocaleName());
    if (nextResolved == resolvedLanguage_) {
        return;
    }

    resolvedLanguage_ = nextResolved;
    syncQtTranslator(true);
    emit languageChanged(resolvedLanguage_);
}

QString LocalizationManager::tr(core::TextKey key) const {
    return trFor(key, resolvedLanguage_);
}

QString LocalizationManager::trFor(core::TextKey key, core::ResolvedLanguage lang) {
    const std::string_view sv = core::lookupText(key, lang);
    return QString::fromUtf8(sv.data(), static_cast<qsizetype>(sv.size()));
}

QString LocalizationManager::formatStartupError(platform::StartupErrorKind kind,
                                                const std::string& systemDetail,
                                                const std::string& fallbackMessage) const {
    const QString detailQ = QString::fromUtf8(
        systemDetail.data(), static_cast<qsizetype>(systemDetail.size()));

    switch (kind) {
    case platform::StartupErrorKind::None:
        return QString::fromUtf8(
            fallbackMessage.data(), static_cast<qsizetype>(fallbackMessage.size()));
    case platform::StartupErrorKind::ExePathFailed:
        return tr(core::TextKey::SettingsStartupErrExePath).arg(detailQ);
    case platform::StartupErrorKind::ExePathTooLong:
        return tr(core::TextKey::SettingsStartupErrExePathTooLong);
    case platform::StartupErrorKind::FormatCommandFailed:
        return tr(core::TextKey::SettingsStartupErrFormatCommand);
    case platform::StartupErrorKind::RegistryOpenFailed:
        return tr(core::TextKey::SettingsStartupErrOpenKey).arg(detailQ);
    case platform::StartupErrorKind::RegistryQueryFailed:
        return tr(core::TextKey::SettingsStartupErrQueryEntry).arg(detailQ);
    case platform::StartupErrorKind::RegistryReadFailed:
        return tr(core::TextKey::SettingsStartupErrReadEntry).arg(detailQ);
    case platform::StartupErrorKind::RegistrySaveFailed:
        return tr(core::TextKey::SettingsStartupErrSaveEntry).arg(detailQ);
    case platform::StartupErrorKind::RegistryRemoveFailed:
        return tr(core::TextKey::SettingsStartupErrRemoveEntry).arg(detailQ);
    }

    return QString::fromUtf8(
        fallbackMessage.data(), static_cast<qsizetype>(fallbackMessage.size()));
}

QString LocalizationManager::formatClipboardError(platform::ClipboardErrorKind kind,
                                                  const std::string& fallbackMessage) const {
    switch (kind) {
    case platform::ClipboardErrorKind::None:
        return QString::fromUtf8(
            fallbackMessage.data(), static_cast<qsizetype>(fallbackMessage.size()));
    case platform::ClipboardErrorKind::EmptyImage:
        return tr(core::TextKey::ClipboardErrEmptyImage);
    case platform::ClipboardErrorKind::NormalizeFailed:
        return tr(core::TextKey::ClipboardErrNormalize);
    case platform::ClipboardErrorKind::PngEncodeFailed:
        return tr(core::TextKey::ClipboardErrPngEncode);
    case platform::ClipboardErrorKind::ClipboardLocked:
        return tr(core::TextKey::ClipboardErrLocked);
    case platform::ClipboardErrorKind::EmptyClipboardFailed:
        return tr(core::TextKey::ClipboardErrEmpty);
    case platform::ClipboardErrorKind::WriteImageFailed:
        return tr(core::TextKey::ClipboardErrWriteImage);
    case platform::ClipboardErrorKind::InvalidFilePath:
        return tr(core::TextKey::ClipboardErrInvalidPath);
    case platform::ClipboardErrorKind::PathEncodingFailed:
        return tr(core::TextKey::ClipboardErrPathEncoding);
    case platform::ClipboardErrorKind::AllocateBufferFailed:
        return tr(core::TextKey::ClipboardErrAllocBuffer);
    case platform::ClipboardErrorKind::LockBufferFailed:
        return tr(core::TextKey::ClipboardErrLockBuffer);
    case platform::ClipboardErrorKind::WriteFileDropFailed:
        return tr(core::TextKey::ClipboardErrWriteFileDrop);
    case platform::ClipboardErrorKind::NoImageInClipboard:
        return tr(core::TextKey::ClipboardErrNoImage);
    }

    return QString::fromUtf8(
        fallbackMessage.data(), static_cast<qsizetype>(fallbackMessage.size()));
}

} // namespace aidiediepaste::ui
