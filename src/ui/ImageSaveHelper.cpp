#include "ui/ImageSaveHelper.h"

#include "core/config/AppSettings.h"
#include "ui/LocalizationManager.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMetaObject>
#include <QPainter>
#include <QPointer>
#include <QStandardPaths>
#include <QThreadPool>

namespace aidiediepaste::ui {
namespace {
constexpr int kJpegSaveQuality = 92;
}

void ImageSaveHelper::promptAndSaveAsync(QImage image,
                                         core::AppSettings& settings,
                                         const LocalizationManager& localization,
                                         QObject* contextReceiver,
                                         FailureCallback onFailure) {
    const core::ResolvedLanguage lang = localization.resolvedLanguage();
    if (image.isNull()) {
        if (onFailure) {
            onFailure(QStringLiteral("Aidiediepaste"),
                      localization.tr(core::TextKey::SaveErrEmptyImage));
        }
        return;
    }

    QString startDir = settings.lastSaveDirectory();
    if (startDir.isEmpty() || !QDir(startDir).exists()) {
        startDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
        if (startDir.isEmpty()) {
            startDir = QDir::homePath();
        }
    }

    const QString lastFmt = settings.lastSaveFormat();
    const QString pngFilter = localization.tr(core::TextKey::SaveFilterPng);
    const QString jpgFilter = localization.tr(core::TextKey::SaveFilterJpeg);
    QString selectedFilter = (lastFmt == QStringLiteral("jpg")) ? jpgFilter : pngFilter;
    const QString defaultExt =
        (lastFmt == QStringLiteral("jpg")) ? QStringLiteral("jpg") : QStringLiteral("png");

    const QString defaultFileName =
        QStringLiteral("Aidiediepaste_%1.%2")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")),
                 defaultExt);
    const QString initialPath = QDir(startDir).filePath(defaultFileName);

    const QString chosenPath = QFileDialog::getSaveFileName(
        nullptr,
        localization.tr(core::TextKey::SaveDialogTitle),
        initialPath,
        QStringLiteral("%1;;%2").arg(pngFilter, jpgFilter),
        &selectedFilter);

    if (chosenPath.isEmpty()) {
        return;
    }

    const QFileInfo info(chosenPath);
    const QString suffix = info.suffix().toLower();
    bool isJpeg = (suffix == QStringLiteral("jpg") || suffix == QStringLiteral("jpeg"));
    if (suffix.isEmpty()) {
        isJpeg = (selectedFilter == jpgFilter);
    }

    QString finalPath = chosenPath;
    if (suffix.isEmpty()) {
        finalPath += isJpeg ? QStringLiteral(".jpg") : QStringLiteral(".png");
    }

    settings.setLastSaveDirectory(QFileInfo(finalPath).absolutePath());
    settings.setLastSaveFormat(isJpeg ? QStringLiteral("jpg") : QStringLiteral("png"));

    QPointer<QObject> guard(contextReceiver);
    QThreadPool::globalInstance()->start(
        [guard, lang, img = std::move(image), finalPath, isJpeg, onFailure = std::move(onFailure)]() mutable {
            QImage output = std::move(img);
            if (isJpeg) {
                QImage opaque(output.size(), QImage::Format_RGB32);
                opaque.fill(Qt::black);
                QPainter painter(&opaque);
                painter.drawImage(0, 0, output);
                output = std::move(opaque);
            }

            const bool saved = isJpeg ? output.save(finalPath, "JPG", kJpegSaveQuality)
                                      : output.save(finalPath, "PNG");

            if (!saved && onFailure && QCoreApplication::instance() != nullptr) {
                QMetaObject::invokeMethod(
                    QCoreApplication::instance(),
                    [guard, lang, finalPath, onFailure]() {
                        if (!guard) {
                            return;
                        }
                        onFailure(
                            LocalizationManager::trFor(core::TextKey::NotifySaveFailedTitle, lang),
                            LocalizationManager::trFor(core::TextKey::SaveErrWriteFailed, lang)
                                .arg(QDir::toNativeSeparators(finalPath)));
                    },
                    Qt::QueuedConnection);
            }
        });
}

} // namespace aidiediepaste::ui
