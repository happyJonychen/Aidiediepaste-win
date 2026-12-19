#include "ui/CaptureHistoryStorage.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QMetaObject>
#include <QPointer>
#include <QStandardPaths>
#include <QThreadPool>

#include <utility>

namespace aidiediepaste::ui {
namespace {

constexpr int kFastLosslessPngCompression = 1;

[[nodiscard]] QString fromUtf8(const std::string& utf8) {
    return QString::fromUtf8(utf8.data(), static_cast<qsizetype>(utf8.size()));
}

void postSaveCompletion(const QPointer<QObject>& guard,
                        CaptureHistoryStorage::SaveCompletionCallback onCompleted,
                        std::uint64_t entryId,
                        bool ok) {
    if (!onCompleted || QCoreApplication::instance() == nullptr) {
        return;
    }
    QMetaObject::invokeMethod(
        QCoreApplication::instance(),
        [guard, cb = std::move(onCompleted), entryId, ok]() {
            if (!guard) {
                return;
            }
            cb(entryId, ok);
        },
        Qt::QueuedConnection);
}

} // namespace

CaptureHistoryStorage::CaptureHistoryStorage() {
    QString tempBase = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    if (tempBase.isEmpty()) {
        tempBase = QDir::tempPath();
    }
    historyRootPath_ = QDir::toNativeSeparators(
        QDir(tempBase).filePath(QStringLiteral("Aidiediepaste/history")));

    const qint64 pid = QCoreApplication::applicationPid();
    currentPid_ = pid > 0 ? static_cast<std::uint64_t>(pid) : 0U;
    const qint64 startMs = QDateTime::currentMSecsSinceEpoch();
    runDirPath_ = QDir::toNativeSeparators(
        QDir(historyRootPath_)
            .filePath(QStringLiteral("run_%1_%2").arg(currentPid_).arg(startMs)));
}

HistoryEntryPaths CaptureHistoryStorage::buildEntryPaths(std::uint64_t entryId,
                                                         std::size_t monitorCount) const {
    const QString entryDir = QDir::toNativeSeparators(
        QDir(runDirPath_).filePath(QStringLiteral("entry_%1").arg(entryId)));

    HistoryEntryPaths result;
    result.entryDirPath = entryDir.toStdString();
    result.monitorImagePaths.reserve(monitorCount);
    const QDir dir(entryDir);
    for (std::size_t i = 0; i < monitorCount; ++i) {
        const QString imgPath = QDir::toNativeSeparators(
            dir.filePath(QStringLiteral("mon_%1.png").arg(i)));
        result.monitorImagePaths.push_back(imgPath.toStdString());
    }
    return result;
}

void CaptureHistoryStorage::saveEntryImagesAsync(std::uint64_t entryId,
                                                 std::string entryDirPath,
                                                 std::vector<std::string> monitorImagePaths,
                                                 std::vector<QImage> monitorImages,
                                                 QObject* contextReceiver,
                                                 SaveCompletionCallback onCompleted) const {
    if (entryDirPath.empty() || monitorImages.empty() ||
        monitorImages.size() != monitorImagePaths.size()) {
        if (onCompleted) {
            onCompleted(entryId, false);
        }
        return;
    }

    QPointer<QObject> guard(contextReceiver);
    QThreadPool::globalInstance()->start(
        [guard,
         entryId,
         dirPathUtf8 = std::move(entryDirPath),
         imagePaths = std::move(monitorImagePaths),
         images = std::move(monitorImages),
         cb = std::move(onCompleted)]() mutable {
            const QString entryDirQ = fromUtf8(dirPathUtf8);
            bool allOk = QDir().mkpath(entryDirQ);

            if (allOk) {
                for (std::size_t i = 0; i < images.size(); ++i) {
                    const QImage& img = images[i];
                    if (img.isNull()) {
                        allOk = false;
                        break;
                    }

                    const QString finalPath = fromUtf8(imagePaths[i]);
                    const QString tmpPath = finalPath + QStringLiteral(".tmp");

                    bool wroteOk = false;
                    {
                        QFile tmpFile(tmpPath);
                        if (tmpFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                            QImageWriter writer(&tmpFile, "png");
                            writer.setCompression(kFastLosslessPngCompression);
                            wroteOk = writer.write(img);
                            tmpFile.flush();
                            tmpFile.close();
                        }
                    }

                    if (!wroteOk) {
                        (void)QFile::remove(tmpPath);
                        allOk = false;
                        break;
                    }

                    if (QFile::exists(finalPath)) {
                        (void)QFile::remove(finalPath);
                    }
                    if (!QFile::rename(tmpPath, finalPath)) {
                        (void)QFile::remove(tmpPath);
                        allOk = false;
                        break;
                    }
                }
            }

            // Immediately drop all full-screen QImage handles so idle RAM rebounds cleanly.
            images.clear();
            images.shrink_to_fit();

            if (!allOk) {
                QDir(entryDirQ).removeRecursively();
            }

            postSaveCompletion(guard, std::move(cb), entryId, allOk);
        });
}

std::optional<std::vector<QImage>> CaptureHistoryStorage::loadEntryImages(
    const core::CaptureHistoryEntry& entry) const {
    if (!entry.filesReady || entry.monitors.empty() ||
        entry.monitorImagePaths.size() != entry.monitors.size()) {
        return std::nullopt;
    }

    std::vector<QImage> loaded;
    loaded.reserve(entry.monitors.size());

    for (std::size_t i = 0; i < entry.monitors.size(); ++i) {
        const QString imgPath = fromUtf8(entry.monitorImagePaths[i]);
        QImageReader reader(imgPath, "png");
        QImage img = reader.read();
        if (img.isNull()) {
            return std::nullopt;
        }

        const auto& expectedBounds = entry.monitors[i].physicalBounds;
        if (img.width() != expectedBounds.width || img.height() != expectedBounds.height) {
            return std::nullopt;
        }

        if (img.format() != QImage::Format_RGB32) {
            img = img.convertToFormat(QImage::Format_RGB32);
            if (img.isNull()) {
                return std::nullopt;
            }
        }
        loaded.push_back(std::move(img));
    }

    return loaded;
}

void CaptureHistoryStorage::deleteDirectoriesAsync(std::vector<std::string> dirPaths) const {
    if (dirPaths.empty()) {
        return;
    }
    QThreadPool::globalInstance()->start([paths = std::move(dirPaths)]() {
        for (const std::string& p : paths) {
            if (!p.empty()) {
                QDir(fromUtf8(p)).removeRecursively();
            }
        }
    });
}

void CaptureHistoryStorage::cleanupRunDirectory() const {
    if (runDirPath_.isEmpty()) {
        return;
    }
    QDir runDir(runDirPath_);
    if (runDir.exists()) {
        (void)runDir.removeRecursively();
    }
}

void CaptureHistoryStorage::scheduleOrphanCleanup() const {
    const QString rootPath = historyRootPath_;
    const QString currentRun = runDirPath_;
    const std::uint64_t currentPid = currentPid_;

    QThreadPool::globalInstance()->start([rootPath, currentRun, currentPid]() {
        QDir rootDir(rootPath);
        if (!rootDir.exists()) {
            return;
        }

        const QFileInfoList subdirs = rootDir.entryInfoList(
            {QStringLiteral("run_*")}, QDir::Dirs | QDir::NoDotAndDotDot);
        if (subdirs.isEmpty()) {
            return;
        }

        std::vector<core::HistoryRunDirEntry> entries;
        entries.reserve(static_cast<std::size_t>(subdirs.size()));
        for (const QFileInfo& info : subdirs) {
            const QString nativePath = QDir::toNativeSeparators(info.absoluteFilePath());
            const auto parsedPid = core::parseHistoryRunDirPid(info.fileName().toStdString());
            // SingleInstanceGuard ensures only one Aidiediepaste process runs per user session,
            // so any other run_<pid>_* folder belongs to a terminated/crashed prior instance.
            const bool ownerAlive =
                parsedPid.has_value() && currentPid != 0 && (*parsedPid == currentPid);
            entries.push_back({
                .path = nativePath.toStdString(),
                .modifiedTimeEpochSec = info.lastModified().toSecsSinceEpoch(),
                .ownerAlive = ownerAlive,
            });
        }

        const std::int64_t nowEpochSec = QDateTime::currentSecsSinceEpoch();
        const std::vector<std::string> toDelete = core::selectOrphanHistoryDirsToDelete(
            entries, nowEpochSec, currentRun.toStdString());
        for (const std::string& dirUtf8 : toDelete) {
            QDir(fromUtf8(dirUtf8)).removeRecursively();
        }
    });
}

} // namespace aidiediepaste::ui
