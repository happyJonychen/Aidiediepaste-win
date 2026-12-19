#include "core/capture/CaptureHistory.h"

#include "core/config/StartupCommandUtils.h"

#include <algorithm>
#include <limits>

namespace aidiediepaste::core {

bool isCompatibleWithMonitors(const CaptureHistoryEntry& entry,
                              std::span<const MonitorDescriptor> liveMonitors) noexcept {
    if (liveMonitors.empty() || entry.monitors.empty()) {
        return false;
    }
    if (entry.monitors.size() != liveMonitors.size()) {
        return false;
    }
    if (entry.monitorImagePaths.size() != entry.monitors.size()) {
        return false;
    }

    for (std::size_t i = 0; i < liveMonitors.size(); ++i) {
        if (entry.monitors[i].physicalBounds != liveMonitors[i].physicalBounds) {
            return false;
        }
        if (entry.monitorImagePaths[i].empty()) {
            return false;
        }
    }
    return true;
}

std::optional<std::uint64_t> parseHistoryRunDirPid(std::string_view dirName) noexcept {
    if (dirName.size() < 5) {
        return std::nullopt;
    }
    const auto toLower = [](char ch) noexcept -> char {
        return (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch + ('a' - 'A')) : ch;
    };
    if (toLower(dirName[0]) != 'r' || toLower(dirName[1]) != 'u' ||
        toLower(dirName[2]) != 'n' || dirName[3] != '_') {
        return std::nullopt;
    }

    std::size_t idx = 4;
    std::uint64_t pid = 0;
    std::size_t digits = 0;
    while (idx < dirName.size() && dirName[idx] >= '0' && dirName[idx] <= '9') {
        const std::uint64_t digit = static_cast<std::uint64_t>(dirName[idx] - '0');
        if (pid > (std::numeric_limits<std::uint64_t>::max() - digit) / 10U) {
            return std::nullopt;
        }
        pid = pid * 10U + digit;
        ++digits;
        ++idx;
    }

    if (digits == 0 || pid == 0) {
        return std::nullopt;
    }
    if (idx < dirName.size() && dirName[idx] != '_') {
        return std::nullopt;
    }
    return pid;
}

std::vector<std::string> selectOrphanHistoryDirsToDelete(
    std::span<const HistoryRunDirEntry> entries,
    std::int64_t nowEpochSec,
    std::string_view currentRunDirPath,
    std::int64_t maxAgeSec) {
    std::vector<std::string> toDelete;
    for (const auto& entry : entries) {
        if (entry.path.empty()) {
            continue;
        }
        if (!currentRunDirPath.empty() &&
            isSameWindowsExecutablePath(entry.path, currentRunDirPath)) {
            continue;
        }

        const bool isExpired = (maxAgeSec > 0) &&
                               (nowEpochSec > entry.modifiedTimeEpochSec) &&
                               ((nowEpochSec - entry.modifiedTimeEpochSec) > maxAgeSec);
        if (!entry.ownerAlive || isExpired) {
            toDelete.push_back(entry.path);
        }
    }
    return toDelete;
}

CaptureHistoryStore::CaptureHistoryStore(std::size_t maxEntries) noexcept
    : maxEntries_(maxEntries) {}

std::uint64_t CaptureHistoryStore::allocateNextId() noexcept {
    return nextId_++;
}

AddHistoryResult CaptureHistoryStore::addPendingEntry(
    std::uint64_t id,
    std::vector<MonitorDescriptor> monitors,
    PhysicalRect selection,
    std::vector<AnnotationItem> annotations,
    std::string entryDirPath,
    std::vector<std::string> monitorImagePaths) {
    if (id == 0) {
        id = allocateNextId();
    } else if (id >= nextId_) {
        nextId_ = id + 1U;
    }

    AddHistoryResult result{.id = id, .evictedDirPaths = {}};
    if (maxEntries_ == 0) {
        if (!entryDirPath.empty()) {
            result.evictedDirPaths.push_back(std::move(entryDirPath));
        }
        return result;
    }

    entries_.push_back(CaptureHistoryEntry{
        .id = id,
        .monitors = std::move(monitors),
        .selection = selection,
        .annotations = std::move(annotations),
        .entryDirPath = std::move(entryDirPath),
        .monitorImagePaths = std::move(monitorImagePaths),
        .filesReady = false,
    });

    while (entries_.size() > maxEntries_) {
        if (!entries_.front().entryDirPath.empty()) {
            result.evictedDirPaths.push_back(std::move(entries_.front().entryDirPath));
        }
        entries_.pop_front();
    }

    return result;
}

bool CaptureHistoryStore::markEntryReady(std::uint64_t id) noexcept {
    for (auto& entry : entries_) {
        if (entry.id == id) {
            entry.filesReady = true;
            return true;
        }
    }
    return false;
}

std::optional<std::string> CaptureHistoryStore::removeEntry(std::uint64_t id) {
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (it->id == id) {
            std::string dirPath = std::move(it->entryDirPath);
            entries_.erase(it);
            return dirPath;
        }
    }
    return std::nullopt;
}

bool CaptureHistoryStore::updateEntryState(std::uint64_t id,
                                           PhysicalRect selection,
                                           std::vector<AnnotationItem> annotations) {
    for (auto& entry : entries_) {
        if (entry.id == id) {
            entry.selection = selection;
            entry.annotations = std::move(annotations);
            return true;
        }
    }
    return false;
}

const CaptureHistoryEntry* CaptureHistoryStore::findById(std::uint64_t id) const noexcept {
    for (const auto& entry : entries_) {
        if (entry.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

std::vector<std::uint64_t> CaptureHistoryStore::navigableEntryIds(
    std::span<const MonitorDescriptor> liveMonitors) const {
    std::vector<std::uint64_t> ids;
    ids.reserve(entries_.size());
    for (auto it = entries_.rbegin(); it != entries_.rend(); ++it) {
        if (it->filesReady && isCompatibleWithMonitors(*it, liveMonitors)) {
            ids.push_back(it->id);
        }
    }
    return ids;
}

std::optional<std::uint64_t> CaptureHistoryNavigator::peekOlder(
    const CaptureHistoryStore& store,
    std::span<const MonitorDescriptor> liveMonitors) const {
    const std::vector<std::uint64_t> ids = store.navigableEntryIds(liveMonitors);
    if (ids.empty()) {
        return std::nullopt;
    }

    if (activeEntryId_ == 0) {
        return ids.front();
    }

    const auto it = std::find(ids.begin(), ids.end(), activeEntryId_);
    if (it == ids.end()) {
        return ids.front();
    }
    const std::size_t idx = static_cast<std::size_t>(it - ids.begin());
    if (idx + 1U < ids.size()) {
        return ids[idx + 1U];
    }
    return std::nullopt;
}

std::optional<std::uint64_t> CaptureHistoryNavigator::peekNewer(
    const CaptureHistoryStore& store,
    std::span<const MonitorDescriptor> liveMonitors) const {
    if (activeEntryId_ == 0) {
        return std::nullopt;
    }

    const std::vector<std::uint64_t> ids = store.navigableEntryIds(liveMonitors);
    const auto it = std::find(ids.begin(), ids.end(), activeEntryId_);
    if (it == ids.end() || it == ids.begin()) {
        return std::uint64_t{0};
    }
    const std::size_t idx = static_cast<std::size_t>(it - ids.begin());
    return ids[idx - 1U];
}

HistoryCursorStatus CaptureHistoryNavigator::status(
    const CaptureHistoryStore& store,
    std::span<const MonitorDescriptor> liveMonitors) const {
    const std::vector<std::uint64_t> ids = store.navigableEntryIds(liveMonitors);
    if (activeEntryId_ == 0) {
        return {
            .entryId = 0,
            .oneBasedIndex = 0,
            .totalAvailable = ids.size(),
        };
    }

    const auto it = std::find(ids.begin(), ids.end(), activeEntryId_);
    const std::size_t oneBased =
        (it != ids.end()) ? (static_cast<std::size_t>(it - ids.begin()) + 1U) : 0U;
    return {
        .entryId = activeEntryId_,
        .oneBasedIndex = oneBased,
        .totalAvailable = ids.size(),
    };
}

} // namespace aidiediepaste::core
