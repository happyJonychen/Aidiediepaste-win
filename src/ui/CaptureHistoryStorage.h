#pragma once

#include "core/capture/CaptureHistory.h"

#include <QImage>
#include <QObject>
#include <QString>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace aidiediepaste::ui {

struct HistoryEntryPaths {
    std::string entryDirPath;
    std::vector<std::string> monitorImagePaths;
};

// Ephemeral per-run disk storage under %TEMP%\Aidiediepaste\history\run_<pid>_<startMs>\.
// Writes fast lossless PNGs (QImageWriter compression=1) atomically via .tmp -> rename on
// QThreadPool::globalInstance(), loads lazily on demand only when browsing history (0 disk reads
// on F1), and cleans up completely on aboutToQuit + delayed startup orphan pruning.
class CaptureHistoryStorage {
public:
    using SaveCompletionCallback = std::function<void(std::uint64_t entryId, bool ok)>;

    CaptureHistoryStorage();

    [[nodiscard]] const QString& runDirectoryPath() const noexcept { return runDirPath_; }

    [[nodiscard]] HistoryEntryPaths buildEntryPaths(std::uint64_t entryId,
                                                    std::size_t monitorCount) const;

    void saveEntryImagesAsync(std::uint64_t entryId,
                              std::string entryDirPath,
                              std::vector<std::string> monitorImagePaths,
                              std::vector<QImage> monitorImages,
                              QObject* contextReceiver,
                              SaveCompletionCallback onCompleted) const;

    [[nodiscard]] std::optional<std::vector<QImage>> loadEntryImages(
        const core::CaptureHistoryEntry& entry) const;

    void deleteDirectoriesAsync(std::vector<std::string> dirPaths) const;
    void cleanupRunDirectory() const;
    void scheduleOrphanCleanup() const;

private:
    QString historyRootPath_;
    QString runDirPath_;
    std::uint64_t currentPid_ = 0;
};

} // namespace aidiediepaste::ui
