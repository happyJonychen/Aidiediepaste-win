#include "ui/ClipboardFileHelper.h"

#include "core/config/TempFileCleanup.h"
#include "ui/LocalizationManager.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QStandardPaths>
#include <QThreadPool>

#include <atomic>
#include <string>
#include <vector>

namespace aidiediepaste::ui {
namespace {

std::atomic<std::uint64_t> gClipboardGeneration{0};

void pruneStaleTempFiles(const QString& dirPath, const QString& protectedFilePath) {
    QDir dir(dirPath);
    if (!dir.exists()) {
        return;
    }

    const QFileInfoList infos = dir.entryInfoList(
        {QStringLiteral("Aidiediepaste_*.png")}, QDir::Files | QDir::NoDotAndDotDot);
    if (infos.isEmpty()) {
        return;
    }

    std::vector<core::TempFileEntry> entries;
    entries.reserve(static_cast<std::size_t>(infos.size()));
    for (const QFileInfo& info : infos) {
        const QString nativePath = QDir::toNativeSeparators(info.absoluteFilePath());
        entries.push_back({
            .path = nativePath.toStdString(),
            .modifiedTimeEpochSec = info.lastModified().toSecsSinceEpoch(),
        });
    }

    const std::int64_t nowEpochSec = QDateTime::currentSecsSinceEpoch();
    const std::string protectedUtf8 =
        protectedFilePath.isEmpty()
            ? std::string{}
            : QDir::toNativeSeparators(protectedFilePath).toStdString();

    const std::vector<std::string> toDelete =
        core::selectTempFilesToPrune(entries, nowEpochSec, {}, protectedUtf8);
    for (const std::string& pathUtf8 : toDelete) {
        const QString filePath = QString::fromUtf8(
            pathUtf8.data(), static_cast<qsizetype>(pathUtf8.size()));
        // Best-effort cleanup: silently skip files currently locked by Explorer or another app.
        (void)QFile::remove(filePath);
    }
}

void postCompletion(const QPointer<QObject>& guard,
                    ClipboardFileHelper::CompletionCallback onFinished,
                    bool ok,
                    const QString& pathOrError) {
    if (!onFinished || QCoreApplication::instance() == nullptr) {
        return;
    }
    QMetaObject::invokeMethod(
        QCoreApplication::instance(),
        [guard, cb = std::move(onFinished), ok, pathOrError]() {
            if (!guard) {
                return;
            }
            cb(ok, pathOrError);
        },
        Qt::QueuedConnection);
}

} // namespace

std::uint64_t ClipboardFileHelper::advanceClipboardGeneration() noexcept {
    return gClipboardGeneration.fetch_add(1U, std::memory_order_acq_rel) + 1U;
}

std::uint64_t ClipboardFileHelper::currentClipboardGeneration() noexcept {
    return gClipboardGeneration.load(std::memory_order_acquire);
}

QString ClipboardFileHelper::stagingDirectoryPath() {
    QString tempBase = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    if (tempBase.isEmpty()) {
        tempBase = QDir::tempPath();
    }
    return QDir(tempBase).filePath(QStringLiteral("Aidiediepaste/clipboard"));
}

void ClipboardFileHelper::scheduleStartupCleanup() {
    const QString dirPath = stagingDirectoryPath();
    QThreadPool::globalInstance()->start([dirPath]() {
        pruneStaleTempFiles(dirPath, QString());
    });
}

void ClipboardFileHelper::stagePngForClipboardAsync(QImage image,
                                                    core::ResolvedLanguage lang,
                                                    QObject* contextReceiver,
                                                    CompletionCallback onFinished) {
    if (image.isNull()) {
        if (onFinished) {
            onFinished(false,
                       LocalizationManager::trFor(core::TextKey::CopyFileErrEmptyImage, lang));
        }
        return;
    }

    const QString dirPath = stagingDirectoryPath();
    QPointer<QObject> guard(contextReceiver);

    QThreadPool::globalInstance()->start(
        [guard, lang, img = std::move(image), dirPath, cb = std::move(onFinished)]() mutable {
            QDir dir(dirPath);
            if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
                postCompletion(
                    guard,
                    std::move(cb),
                    false,
                    LocalizationManager::trFor(core::TextKey::CopyFileErrCreateDir, lang)
                        .arg(QDir::toNativeSeparators(dirPath)));
                return;
            }

            const QString stamp =
                QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz"));

            QString stagedPath;
            QFile outFile;
            for (int suffix = 0; suffix < 100; ++suffix) {
                const QString fileName = (suffix == 0)
                    ? QStringLiteral("Aidiediepaste_%1.png").arg(stamp)
                    : QStringLiteral("Aidiediepaste_%1_%2.png").arg(stamp).arg(suffix);
                const QString candidate = dir.filePath(fileName);
                outFile.setFileName(candidate);
                if (outFile.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
                    stagedPath = candidate;
                    break;
                }
            }

            if (stagedPath.isEmpty()) {
                postCompletion(
                    guard,
                    std::move(cb),
                    false,
                    LocalizationManager::trFor(core::TextKey::CopyFileErrAllocatePath, lang)
                        .arg(QDir::toNativeSeparators(dirPath)));
                return;
            }

            const bool saved = img.save(&outFile, "PNG");
            outFile.flush();
            outFile.close();

            if (!saved) {
                (void)QFile::remove(stagedPath);
                postCompletion(
                    guard,
                    std::move(cb),
                    false,
                    LocalizationManager::trFor(core::TextKey::CopyFileErrWritePng, lang)
                        .arg(QDir::toNativeSeparators(stagedPath)));
                return;
            }

            const QString nativeStagedPath = QDir::toNativeSeparators(stagedPath);
            pruneStaleTempFiles(dirPath, nativeStagedPath);
            postCompletion(guard, std::move(cb), true, nativeStagedPath);
        });
}

} // namespace aidiediepaste::ui
