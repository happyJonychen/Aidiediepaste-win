#include "ui/ImageSaveHelper.h"

#include "core/config/AppSettings.h"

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
                                         QObject* contextReceiver,
                                         FailureCallback onFailure) {
    if (image.isNull()) {
        if (onFailure) {
            onFailure(QStringLiteral("Aidiediepaste"),
                      QStringLiteral("Cannot save an empty image."));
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
    const QString pngFilter = QStringLiteral("PNG Image (*.png)");
    const QString jpgFilter = QStringLiteral("JPEG Image (*.jpg *.jpeg)");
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
        QStringLiteral("Save Screenshot"),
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
        [guard, img = std::move(image), finalPath, isJpeg, onFailure = std::move(onFailure)]() mutable {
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
                    [guard, finalPath, onFailure]() {
                        if (!guard) {
                            return;
                        }
                        onFailure(QStringLiteral("Aidiediepaste — Save Failed"),
                                  QStringLiteral("Could not save image to:\n%1")
                                      .arg(QDir::toNativeSeparators(finalPath)));
                    },
                    Qt::QueuedConnection);
            }
        });
}

} // namespace aidiediepaste::ui
