#include "core/annotation/AnnotationDocument.h"
#include "core/capture/CaptureHistory.h"
#include "core/capture/CaptureSession.h"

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

std::vector<MonitorDescriptor> makeDualMonitors() {
    return {
        MonitorDescriptor{
            .id = R"(\\.\DISPLAY1)",
            .physicalBounds = {0, 0, 3840, 2160},
            .logicalBounds = {0, 0, 2560, 1440},
            .devicePixelRatio = 1.5,
            .isPrimary = true,
        },
        MonitorDescriptor{
            .id = R"(\\.\DISPLAY2)",
            .physicalBounds = {-1920, 0, 1920, 1080},
            .logicalBounds = {-1920, 0, 1920, 1080},
            .devicePixelRatio = 1.0,
            .isPrimary = false,
        },
    };
}

bool testRingBufferEvictionBeyondMaxEntries() {
    bool ok = true;
    CaptureHistoryStore store(12);
    const auto monitors = makeDualMonitors();

    for (std::uint64_t i = 1; i <= 15; ++i) {
        const std::uint64_t id = store.allocateNextId();
        ok &= expect(id == i, "Monotonic history entry IDs must start at 1 and increment");

        const std::string dir = R"(C:\Temp\Aidiediepaste\history\run_1\entry_)" + std::to_string(id);
        const std::vector<std::string> paths = {dir + R"(\mon_0.png)", dir + R"(\mon_1.png)"};
        const auto res = store.addPendingEntry(
            id, monitors, {10, 20, 300, 200}, {}, dir, paths);

        if (i <= 12) {
            ok &= expect(res.evictedDirPaths.empty(), "First 12 entries must not trigger eviction");
            ok &= expect(store.size() == static_cast<std::size_t>(i), "Store size tracks insertions");
        } else {
            ok &= expect(store.size() == 12, "Store size must stay capped at maxEntries (12)");
            ok &= expect(res.evictedDirPaths.size() == 1, "Each insert past 12 evicts 1 oldest entry");
            const std::string expectedEvicted =
                R"(C:\Temp\Aidiediepaste\history\run_1\entry_)" + std::to_string(i - 12);
            ok &= expect(res.evictedDirPaths.front() == expectedEvicted,
                         "Evicted directory must match exact oldest entry");
            ok &= expect(store.findById(i - 12) == nullptr, "Evicted entry must be removed from store");
        }
    }

    ok &= expect(!store.markEntryReady(1), "Marking already-evicted entry ready must return false");
    ok &= expect(store.markEntryReady(15), "Marking newest retained entry ready must return true");
    return ok;
}

bool testFilesReadyGatingAndCursorTraversal() {
    bool ok = true;
    CaptureHistoryStore store(12);
    const auto monitors = makeDualMonitors();

    const auto addEntry = [&](PhysicalRect sel, bool markReady) -> std::uint64_t {
        const std::uint64_t id = store.allocateNextId();
        const std::string dir = R"(C:\Temp\run_1\entry_)" + std::to_string(id);
        (void)store.addPendingEntry(
            id, monitors, sel, {}, dir, {dir + R"(\mon_0.png)", dir + R"(\mon_1.png)"});
        if (markReady) {
            (void)store.markEntryReady(id);
        }
        return id;
    };

    const std::uint64_t id1 = addEntry({10, 10, 100, 100}, true);  // oldest ready
    const std::uint64_t id2 = addEntry({20, 20, 100, 100}, false); // pending (not ready yet!)
    const std::uint64_t id3 = addEntry({30, 30, 100, 100}, true);  // newest ready

    CaptureHistoryNavigator nav;
    ok &= expect(!nav.isViewingHistory() && nav.activeEntryId() == 0, "Navigator starts on Live (0)");
    ok &= expect(!nav.peekNewer(store, monitors).has_value(),
                 "Stepping newer from Live (0) must clamp cleanly");

    // Step older (','): Live -> id3 (slot 1/2), skipping pending id2 -> id1 (slot 2/2) -> clamp
    const auto step1 = nav.peekOlder(store, monitors);
    ok &= expect(step1.has_value() && *step1 == id3, "First ',' steps to newest ready entry (id3)");
    nav.setActiveEntryId(*step1);
    const auto st1 = nav.status(store, monitors);
    ok &= expect(st1.isViewingHistory() && st1.oneBasedIndex == 1 && st1.totalAvailable == 2,
                 "Status at id3 must be 1 / 2");

    const auto step2 = nav.peekOlder(store, monitors);
    ok &= expect(step2.has_value() && *step2 == id1,
                 "Second ',' skips unready id2 and lands on id1");
    nav.setActiveEntryId(*step2);
    const auto st2 = nav.status(store, monitors);
    ok &= expect(st2.oneBasedIndex == 2 && st2.totalAvailable == 2, "Status at id1 must be 2 / 2");

    ok &= expect(!nav.peekOlder(store, monitors).has_value(),
                 "',' at oldest entry must clamp cleanly");

    // Now id2 finishes writing on background thread -> becomes navigable immediately!
    ok &= expect(store.markEntryReady(id2), "id2 becomes ready");
    const auto st2After = nav.status(store, monitors);
    ok &= expect(st2After.oneBasedIndex == 3 && st2After.totalAvailable == 3,
                 "Status updates dynamically to 3 / 3 once id2 finishes writing");

    // Step newer ('.'): id1 -> id2 -> id3 -> Live (0)
    const auto newer1 = nav.peekNewer(store, monitors);
    ok &= expect(newer1.has_value() && *newer1 == id2, "'.' steps from id1 to newly ready id2");
    nav.setActiveEntryId(*newer1);

    const auto newer2 = nav.peekNewer(store, monitors);
    ok &= expect(newer2.has_value() && *newer2 == id3, "'.' steps from id2 to id3");
    nav.setActiveEntryId(*newer2);

    const auto newer3 = nav.peekNewer(store, monitors);
    ok &= expect(newer3.has_value() && *newer3 == 0, "'.' from newest entry returns to Live (0)");
    nav.setActiveEntryId(*newer3);
    ok &= expect(!nav.isViewingHistory(), "Navigator is back on Live");

    // Failed write removal returns directory path cleanly
    const auto removedDir = store.removeEntry(id2);
    ok &= expect(removedDir.has_value() && *removedDir == R"(C:\Temp\run_1\entry_2)",
                 "removeEntry must return removed directory path");
    ok &= expect(store.findById(id2) == nullptr, "Removed entry must no longer exist");
    return ok;
}

bool testTopologyCompatibilityChecks() {
    bool ok = true;
    const auto dual = makeDualMonitors();
    CaptureHistoryEntry entry{
        .id = 1,
        .monitors = dual,
        .selection = {100, 100, 400, 300},
        .annotations = {},
        .entryDirPath = R"(C:\Temp\run_1\entry_1)",
        .monitorImagePaths = {R"(C:\Temp\run_1\entry_1\mon_0.png)",
                              R"(C:\Temp\run_1\entry_1\mon_1.png)"},
        .filesReady = true,
    };

    ok &= expect(isCompatibleWithMonitors(entry, dual),
                 "Exact multi-monitor topology match must be compatible");

    // Empty live monitors must never be compatible
    const std::vector<MonitorDescriptor> emptyLive;
    ok &= expect(!isCompatibleWithMonitors(entry, emptyLive),
                 "Empty live monitor list must be incompatible");

    // Unplugged second monitor
    std::vector<MonitorDescriptor> single = {dual.front()};
    ok &= expect(!isCompatibleWithMonitors(entry, single),
                 "Unplugged monitor count mismatch must be incompatible");

    // Resized resolution on primary monitor
    auto resized = dual;
    resized[0].physicalBounds = {0, 0, 2560, 1440};
    ok &= expect(!isCompatibleWithMonitors(entry, resized),
                 "Changed monitor resolution must be incompatible");

    // Misaligned monitorImagePaths count
    auto badPaths = entry;
    badPaths.monitorImagePaths.pop_back();
    ok &= expect(!isCompatibleWithMonitors(badPaths, dual),
                 "Mismatched monitorImagePaths count must be incompatible");

    // Store navigableEntryIds filters out incompatible entries
    CaptureHistoryStore store(12);
    const std::uint64_t id = store.allocateNextId();
    (void)store.addPendingEntry(
        id, dual, entry.selection, {}, entry.entryDirPath, entry.monitorImagePaths);
    (void)store.markEntryReady(id);
    ok &= expect(store.navigableEntryIds(dual).size() == 1,
                 "Compatible topology yields 1 navigable entry");
    ok &= expect(store.navigableEntryIds(single).empty(),
                 "Incompatible topology filters out entry cleanly");
    return ok;
}

bool testInPlaceUpdateAndSessionDocumentHooks() {
    bool ok = true;
    CaptureHistoryStore store(12);
    const auto monitors = makeDualMonitors();
    const std::uint64_t id = store.allocateNextId();
    const BoxAnnotation box1{.bounds = {50, 50, 100, 80}, .strokeWidthPx = 4};
    const ArrowAnnotation dashedLine{
        .start = {60, 60},
        .end = {200, 160},
        .strokeWidthPx = 4,
        .headStyle = LineHeadStyle::None,
        .strokeStyle = LineStrokeStyle::Dashed,
    };

    (void)store.addPendingEntry(id,
                                monitors,
                                {10, 10, 500, 400},
                                {AnnotationItem{box1}},
                                R"(C:\Temp\run_1\entry_1)",
                                {R"(C:\Temp\run_1\entry_1\mon_0.png)",
                                 R"(C:\Temp\run_1\entry_1\mon_1.png)"});
    (void)store.markEntryReady(id);

    const bool updated =
        store.updateEntryState(id, {25, 35, 600, 450}, {AnnotationItem{box1}, AnnotationItem{dashedLine}});
    ok &= expect(updated, "In-place updateEntryState must succeed for existing ID");
    const CaptureHistoryEntry* found = store.findById(id);
    ok &= expect(found != nullptr && found->filesReady &&
                     found->selection == PhysicalRect{25, 35, 600, 450} &&
                     found->annotations.size() == 2 &&
                     found->monitorImagePaths.size() == 2,
                 "In-place update must preserve readiness/paths and update selection + annotations");
    ok &= expect(!store.updateEntryState(999, {0, 0, 10, 10}, {}),
                 "In-place update for nonexistent ID must return false");

    // CaptureSession::restoreSelection + setWindowHoverEnabled(false)
    CaptureSession session;
    ok &= expect(session.beginCapture(), "beginCapture succeeds");
    ok &= expect(session.onMonitorsCaptured(monitors), "onMonitorsCaptured succeeds");
    session.setWindowCandidates({WindowCandidate{.nativeHandle = 0x101, .bounds = {100, 100, 500, 400}}});
    ok &= expect(session.updateHoverWindow({200, 200}) && session.hoveredWindowRect().has_value(),
                 "Live mode highlights hovered window");

    session.setWindowHoverEnabled(false);
    ok &= expect(!session.hoveredWindowRect().has_value(),
                 "Disabling window hover clears hoveredWindowRect immediately");
    ok &= expect(!session.updateHoverWindow({200, 200}) && !session.hoveredWindowRect().has_value(),
                 "History mode suppresses live window hover candidates");

    session.restoreSelection({50, 50, 400, 300});
    ok &= expect(session.state() == CaptureState::Adjusting &&
                     session.selection() == PhysicalRect{50, 50, 400, 300},
                 "restoreSelection transitions cleanly into Adjusting");

    session.restoreSelection({});
    ok &= expect(session.state() == CaptureState::Selecting && !session.hasSelection(),
                 "restoreSelection({}) transitions cleanly back to Selecting");

    session.setWindowHoverEnabled(true);
    ok &= expect(session.updateHoverWindow({200, 200}) &&
                     session.hoveredWindowRect() == PhysicalRect{100, 100, 500, 400},
                 "Re-enabling window hover resumes live window auto-detection immediately");

    // AnnotationDocument::replaceAll bumps revision even on identical/empty sets
    AnnotationDocument doc;
    const auto r0 = doc.revision();
    doc.replaceAll({AnnotationItem{box1}});
    const auto r1 = doc.revision();
    doc.replaceAll({});
    const auto r2 = doc.revision();
    doc.replaceAll({});
    const auto r3 = doc.revision();
    ok &= expect(r1 > r0 && r2 > r1 && r3 > r2,
                 "AnnotationDocument::replaceAll must always increment revision()");
    return ok;
}

bool testOrphanHistoryDirSelectionAndPidParsing() {
    bool ok = true;

    ok &= expect(parseHistoryRunDirPid("run_4218_1700000000123") == 4218U,
                 "Valid run_<pid>_<ms> must parse PID");
    ok &= expect(parseHistoryRunDirPid("RUN_99_1") == 99U,
                 "Case-insensitive RUN_ prefix must parse PID");
    ok &= expect(!parseHistoryRunDirPid("run_0_123").has_value(), "PID 0 must be rejected");
    ok &= expect(!parseHistoryRunDirPid("entry_1").has_value(), "Non-run prefix must be rejected");
    ok &= expect(!parseHistoryRunDirPid("run_abc_123").has_value(), "Non-numeric PID must be rejected");

    constexpr std::int64_t kNow = 1'700'000'000;
    constexpr std::int64_t kHour = 3600;
    const std::vector<HistoryRunDirEntry> dirs = {
        {R"(C:\Temp\Aidiediepaste\history\run_100_1)", kNow - 48 * kHour, false}, // current run!
        {R"(C:\Temp\Aidiediepaste\history\run_200_2)", kNow - 60, false},        // dead crashed run
        {R"(C:\Temp\Aidiediepaste\history\run_300_3)", kNow - 60, true},         // alive fresh
        {R"(C:\Temp\Aidiediepaste\history\run_400_4)", kNow - 25 * kHour, true}, // expired (>24h)
    };

    const auto toDelete = selectOrphanHistoryDirsToDelete(
        dirs,
        kNow,
        "c:/temp/aidiediepaste/history/RUN_100_1",
        24 * kHour);

    const auto has = [&](std::string_view p) {
        return std::find(toDelete.begin(), toDelete.end(), p) != toDelete.end();
    };
    ok &= expect(!has(R"(C:\Temp\Aidiediepaste\history\run_100_1)"),
                 "Current run directory must NEVER be deleted");
    ok &= expect(has(R"(C:\Temp\Aidiediepaste\history\run_200_2)"),
                 "Dead-PID orphan run directory must be deleted");
    ok &= expect(!has(R"(C:\Temp\Aidiediepaste\history\run_300_3)"),
                 "Fresh live run directory must be retained");
    ok &= expect(has(R"(C:\Temp\Aidiediepaste\history\run_400_4)"),
                 "Expired (>24h) run directory must be deleted");
    return ok;
}

} // namespace

int main() {
    bool allPassed = true;
    allPassed &= testRingBufferEvictionBeyondMaxEntries();
    allPassed &= testFilesReadyGatingAndCursorTraversal();
    allPassed &= testTopologyCompatibilityChecks();
    allPassed &= testInPlaceUpdateAndSessionDocumentHooks();
    allPassed &= testOrphanHistoryDirSelectionAndPidParsing();

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All CaptureHistory tests passed.\n";
    return EXIT_SUCCESS;
}
