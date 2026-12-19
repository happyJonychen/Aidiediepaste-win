#pragma once

#include "core/annotation/AnnotationTypes.h"
#include "core/capture/GeometryTypes.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aidiediepaste::core {

struct CaptureHistoryEntry {
    std::uint64_t id = 0;
    std::vector<MonitorDescriptor> monitors;
    PhysicalRect selection;
    std::vector<AnnotationItem> annotations;
    std::string entryDirPath;
    std::vector<std::string> monitorImagePaths; // Aligned 1:1 with monitors
    bool filesReady = false;
};

struct AddHistoryResult {
    std::uint64_t id = 0;
    std::vector<std::string> evictedDirPaths;
};

struct HistoryCursorStatus {
    std::uint64_t entryId = 0; // 0 == Live desktop
    std::size_t oneBasedIndex = 0;
    std::size_t totalAvailable = 0;

    [[nodiscard]] constexpr bool isViewingHistory() const noexcept { return entryId != 0; }
};

struct HistoryRunDirEntry {
    std::string path;
    std::int64_t modifiedTimeEpochSec = 0;
    bool ownerAlive = false;
};

// Verifies !liveMonitors.empty(), exact monitor count, monitorImagePaths alignment,
// and index-aligned per-monitor physicalBounds equality.
[[nodiscard]] bool isCompatibleWithMonitors(
    const CaptureHistoryEntry& entry,
    std::span<const MonitorDescriptor> liveMonitors) noexcept;

// Parses the process ID from a run directory name formatted as "run_<pid>_<startMs>".
[[nodiscard]] std::optional<std::uint64_t> parseHistoryRunDirPid(
    std::string_view dirName) noexcept;

// Selects orphaned history run directories for deletion:
// - Never deletes `currentRunDirPath` (matched with Windows slash/case normalization).
// - Deletes any other run directory where `!ownerAlive` or age exceeds `maxAgeSec`.
[[nodiscard]] std::vector<std::string> selectOrphanHistoryDirsToDelete(
    std::span<const HistoryRunDirEntry> entries,
    std::int64_t nowEpochSec,
    std::string_view currentRunDirPath,
    std::int64_t maxAgeSec = 24 * 60 * 60);

// Ephemeral in-RAM ring buffer of completed capture metadata & editable vector annotations.
// Retains ZERO full-screen QImage/QPixmap buffers; monitor PNGs live lazily in %TEMP%.
class CaptureHistoryStore {
public:
    static constexpr std::size_t kDefaultMaxEntries = 12;

    explicit CaptureHistoryStore(std::size_t maxEntries = kDefaultMaxEntries) noexcept;

    [[nodiscard]] std::uint64_t allocateNextId() noexcept;

    [[nodiscard]] AddHistoryResult addPendingEntry(std::uint64_t id,
                                                   std::vector<MonitorDescriptor> monitors,
                                                   PhysicalRect selection,
                                                   std::vector<AnnotationItem> annotations,
                                                   std::string entryDirPath,
                                                   std::vector<std::string> monitorImagePaths);

    bool markEntryReady(std::uint64_t id) noexcept;
    [[nodiscard]] std::optional<std::string> removeEntry(std::uint64_t id);
    bool updateEntryState(std::uint64_t id,
                          PhysicalRect selection,
                          std::vector<AnnotationItem> annotations);

    [[nodiscard]] const CaptureHistoryEntry* findById(std::uint64_t id) const noexcept;

    // Returns ready & topology-compatible entry IDs ordered newest-to-oldest (slot 1..N).
    [[nodiscard]] std::vector<std::uint64_t> navigableEntryIds(
        std::span<const MonitorDescriptor> liveMonitors) const;

    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }
    [[nodiscard]] std::size_t maxEntries() const noexcept { return maxEntries_; }
    void clear() noexcept { entries_.clear(); }

private:
    std::size_t maxEntries_ = kDefaultMaxEntries;
    std::uint64_t nextId_ = 1;
    std::deque<CaptureHistoryEntry> entries_;
};

// Per-session cursor navigating between Live desktop (entryId == 0) and ready/compatible
// historical entries ordered newest-to-oldest (1..N).
class CaptureHistoryNavigator {
public:
    void resetToLive() noexcept { activeEntryId_ = 0; }
    void setActiveEntryId(std::uint64_t entryId) noexcept { activeEntryId_ = entryId; }

    [[nodiscard]] std::uint64_t activeEntryId() const noexcept { return activeEntryId_; }
    [[nodiscard]] bool isViewingHistory() const noexcept { return activeEntryId_ != 0; }

    [[nodiscard]] std::optional<std::uint64_t> peekOlder(
        const CaptureHistoryStore& store,
        std::span<const MonitorDescriptor> liveMonitors) const;
    [[nodiscard]] std::optional<std::uint64_t> peekNewer(
        const CaptureHistoryStore& store,
        std::span<const MonitorDescriptor> liveMonitors) const;
    [[nodiscard]] HistoryCursorStatus status(
        const CaptureHistoryStore& store,
        std::span<const MonitorDescriptor> liveMonitors) const;

private:
    std::uint64_t activeEntryId_ = 0;
};

} // namespace aidiediepaste::core
