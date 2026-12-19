#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aidiediepaste::core {

struct TempFileEntry {
    std::string path;
    std::int64_t modifiedTimeEpochSec = 0;
};

struct TempFileRetentionPolicy {
    std::int64_t maxAgeSec = 24 * 60 * 60; // 24 hours
    std::size_t maxRetainedCount = 20;
};

// Selects stale ephemeral files from `entries` to delete according to `policy`:
// 1. Never selects `protectedPath` (matched with Windows slash/case normalization).
// 2. Deletes any non-protected entry strictly older than `nowEpochSec - policy.maxAgeSec`
//    (clock-skew safe when modifiedTimeEpochSec > nowEpochSec).
// 3. Keeps at most `policy.maxRetainedCount` newest entries total (counting `protectedPath`
//    when present in `entries`), deleting excess oldest non-protected entries.
[[nodiscard]] std::vector<std::string> selectTempFilesToPrune(
    std::span<const TempFileEntry> entries,
    std::int64_t nowEpochSec,
    TempFileRetentionPolicy policy = {},
    std::string_view protectedPath = {});

} // namespace aidiediepaste::core
