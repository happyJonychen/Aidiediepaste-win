#include "core/config/TempFileCleanup.h"

#include "core/config/StartupCommandUtils.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace aidiediepaste::core {

std::vector<std::string> selectTempFilesToPrune(std::span<const TempFileEntry> entries,
                                                std::int64_t nowEpochSec,
                                                TempFileRetentionPolicy policy,
                                                std::string_view protectedPath) {
    std::vector<std::string> toPrune;
    std::vector<const TempFileEntry*> candidates;
    candidates.reserve(entries.size());

    std::size_t protectedCount = 0;
    for (const auto& entry : entries) {
        if (entry.path.empty()) {
            continue;
        }
        if (!protectedPath.empty() && isSameWindowsExecutablePath(entry.path, protectedPath)) {
            ++protectedCount;
            continue;
        }

        const bool isExpired = (policy.maxAgeSec > 0) &&
                               (nowEpochSec > entry.modifiedTimeEpochSec) &&
                               ((nowEpochSec - entry.modifiedTimeEpochSec) > policy.maxAgeSec);
        if (isExpired) {
            toPrune.push_back(entry.path);
            continue;
        }

        candidates.push_back(&entry);
    }

    // Sort remaining fresh non-protected entries newest-first with deterministic path tie-breaking.
    std::stable_sort(candidates.begin(),
                     candidates.end(),
                     [](const TempFileEntry* a, const TempFileEntry* b) {
                         if (a->modifiedTimeEpochSec != b->modifiedTimeEpochSec) {
                             return a->modifiedTimeEpochSec > b->modifiedTimeEpochSec;
                         }
                         return a->path > b->path;
                     });

    const std::size_t allowedNonProtected =
        (policy.maxRetainedCount > protectedCount) ? (policy.maxRetainedCount - protectedCount) : 0U;

    for (std::size_t i = allowedNonProtected; i < candidates.size(); ++i) {
        toPrune.push_back(candidates[i]->path);
    }

    return toPrune;
}

} // namespace aidiediepaste::core
