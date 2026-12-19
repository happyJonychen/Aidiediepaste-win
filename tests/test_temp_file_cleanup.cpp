#include "core/config/TempFileCleanup.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace aidiediepaste::core;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

bool containsPath(const std::vector<std::string>& paths, std::string_view target) {
    return std::find(paths.begin(), paths.end(), target) != paths.end();
}

bool testMaxAgePruning() {
    bool ok = true;
    constexpr std::int64_t kNow = 1'700'000'000;
    constexpr std::int64_t kHour = 3600;

    const std::vector<TempFileEntry> entries = {
        {R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_old1.png)", kNow - 25 * kHour},
        {R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_boundary.png)", kNow - 24 * kHour},
        {R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_fresh.png)", kNow - 2 * kHour},
        {R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_future.png)", kNow + 600},
    };

    const auto pruned = selectTempFilesToPrune(entries, kNow, {.maxAgeSec = 24 * kHour, .maxRetainedCount = 20});
    ok &= expect(pruned.size() == 1, "Only strictly expired (>24h) entry must be pruned");
    ok &= expect(containsPath(pruned, R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_old1.png)"),
                 "25h-old file must be pruned");
    ok &= expect(!containsPath(pruned, R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_boundary.png)"),
                 "Exactly 24h-old file must be retained");
    ok &= expect(!containsPath(pruned, R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_future.png)"),
                 "Future-timestamped file (clock skew) must not be pruned");
    return ok;
}

bool testMaxRetainedCountKeepsNewest() {
    bool ok = true;
    constexpr std::int64_t kNow = 1'700'000'000;

    std::vector<TempFileEntry> entries;
    for (int i = 1; i <= 25; ++i) {
        entries.push_back({
            R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_)" + std::to_string(i) + ".png",
            kNow - (26 - i) * 10, // i=25 is newest, i=1 is oldest
        });
    }

    const auto pruned = selectTempFilesToPrune(entries, kNow, {.maxAgeSec = 86400, .maxRetainedCount = 20});
    ok &= expect(pruned.size() == 5, "25 fresh files with maxRetainedCount=20 must prune 5 oldest");
    for (int i = 1; i <= 5; ++i) {
        const std::string p =
            R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_)" + std::to_string(i) + ".png";
        ok &= expect(containsPath(pruned, p), "Oldest 5 entries must be selected for pruning");
    }
    for (int i = 6; i <= 25; ++i) {
        const std::string p =
            R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_)" + std::to_string(i) + ".png";
        ok &= expect(!containsPath(pruned, p), "Newest 20 entries must be retained");
    }
    return ok;
}

bool testProtectedPathNeverPruned() {
    bool ok = true;
    constexpr std::int64_t kNow = 1'700'000'000;
    constexpr std::int64_t kHour = 3600;

    // Protected path is old AND exceeds count AND uses different slash/case formatting!
    const std::vector<TempFileEntry> entries = {
        {R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_protected.png)", kNow - 48 * kHour},
        {R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_a.png)", kNow - 10},
        {R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_b.png)", kNow - 20},
        {R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_c.png)", kNow - 30},
    };

    const auto pruned = selectTempFilesToPrune(
        entries,
        kNow,
        {.maxAgeSec = 24 * kHour, .maxRetainedCount = 2},
        "c:/temp/aidiediepaste/clipboard/AIDIEDIEPASTE_PROTECTED.PNG");

    ok &= expect(!containsPath(pruned, R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_protected.png)"),
                 "Protected path must NEVER be pruned even if older than maxAge and normalized differently");
    ok &= expect(pruned.size() == 2,
                 "With maxRetainedCount=2 and 1 protected entry, 1 newest non-protected stays and 2 oldest prune");
    ok &= expect(!containsPath(pruned, R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_a.png)"),
                 "Newest non-protected file must be kept alongside protected entry");
    ok &= expect(containsPath(pruned, R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_b.png)") &&
                     containsPath(pruned, R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_c.png)"),
                 "Excess older non-protected files must be pruned");

    // Even when maxRetainedCount == 0, protectedPath must still never be pruned.
    const auto prunedZero = selectTempFilesToPrune(
        entries,
        kNow,
        {.maxAgeSec = 24 * kHour, .maxRetainedCount = 0},
        R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_protected.png)");
    ok &= expect(prunedZero.size() == 3 &&
                     !containsPath(prunedZero,
                                   R"(C:\Temp\Aidiediepaste\clipboard\Aidiediepaste_protected.png)"),
                 "Protected path must never be pruned even when maxRetainedCount == 0");

    return ok;
}

} // namespace

int main() {
    bool allPassed = true;
    allPassed &= testMaxAgePruning();
    allPassed &= testMaxRetainedCountKeepsNewest();
    allPassed &= testProtectedPathNeverPruned();

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All TempFileCleanup tests passed.\n";
    return EXIT_SUCCESS;
}
