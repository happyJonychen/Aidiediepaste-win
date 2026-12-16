#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"

#include <QCoreApplication>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

namespace fs = std::filesystem;

struct TempDir {
    fs::path path;

    explicit TempDir(const std::string& suffix) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() /
               ("aidiediepaste_test_" + suffix + "_" + std::to_string(stamp));
        fs::create_directories(path);
    }

    ~TempDir() {
        std::error_code ec;
        // Clear read-only flags before cleanup in case a test marked files read-only.
        if (fs::exists(path, ec)) {
            for (const auto& entry : fs::recursive_directory_iterator(path, ec)) {
                fs::permissions(entry.path(),
                                fs::perms::owner_write | fs::perms::group_write |
                                    fs::perms::others_write,
                                fs::perm_options::add,
                                ec);
            }
        }
        fs::remove_all(path, ec);
    }
};

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

bool testWritablePortableDir() {
    TempDir temp("writable");
    const fs::path exeDir = temp.path / "app";
    const fs::path fallbackDir = temp.path / "localappdata";
    fs::create_directories(exeDir);

    const auto loc = aidiediepaste::core::resolveConfigLocation(exeDir, fallbackDir);

    bool ok = true;
    ok &= expect(!loc.usingFallback, "Writable exeDir must not use fallback");
    ok &= expect(loc.fallbackReason.empty(), "Writable exeDir must have empty fallbackReason");
    ok &= expect(loc.configDir == exeDir / "config", "Portable configDir mismatch");
    ok &= expect(loc.settingsFile == exeDir / "config" / "settings.ini",
                 "Portable settingsFile mismatch");
    ok &= expect(fs::is_directory(loc.configDir), "Portable configDir should be created");

    // Verify no leftover write-probe files remain.
    int remainingFiles = 0;
    for (const auto& entry : fs::directory_iterator(loc.configDir)) {
        (void)entry;
        ++remainingFiles;
    }
    ok &= expect(remainingFiles == 0, "Write probe file must be removed after probing");
    return ok;
}

bool testBlockedConfigFallsBack() {
    TempDir temp("blocked");
    const fs::path exeDir = temp.path / "app";
    const fs::path fallbackDir = temp.path / "localappdata";
    fs::create_directories(exeDir);

    // Create a regular file named "config" to simulate an unwritable/unusable config path.
    {
        std::ofstream blocker(exeDir / "config", std::ios::binary);
        blocker << "blocked";
    }

    const auto loc = aidiediepaste::core::resolveConfigLocation(exeDir, fallbackDir);

    bool ok = true;
    ok &= expect(loc.usingFallback, "Blocked portable config must use fallback");
    ok &= expect(!loc.fallbackReason.empty(), "Fallback must explain failure reason");
    ok &= expect(loc.configDir == fallbackDir / "config", "Fallback configDir mismatch");
    ok &= expect(loc.settingsFile == fallbackDir / "config" / "settings.ini",
                 "Fallback settingsFile mismatch");
    ok &= expect(fs::is_directory(loc.configDir), "Fallback configDir should be created");
    return ok;
}

bool testReadOnlySettingsFileFallsBack() {
    TempDir temp("readonly_ini");
    const fs::path exeDir = temp.path / "app";
    const fs::path fallbackDir = temp.path / "localappdata";
    const fs::path portableConfig = exeDir / "config";
    const fs::path portableIni = portableConfig / "settings.ini";
    fs::create_directories(portableConfig);

    {
        std::ofstream ini(portableIni, std::ios::binary);
        ini << "[General]\nschema_version=1\n";
    }
    fs::permissions(portableIni,
                    fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                    fs::perm_options::remove);

    const auto loc = aidiediepaste::core::resolveConfigLocation(exeDir, fallbackDir);

    bool ok = true;
    ok &= expect(loc.usingFallback, "Read-only settings.ini must trigger fallback");
    ok &= expect(!loc.fallbackReason.empty(), "Read-only fallback must populate reason");
    ok &= expect(loc.settingsFile == fallbackDir / "config" / "settings.ini",
                 "Read-only fallback settingsFile mismatch");
    return ok;
}

bool testAppSettingsIniRoundTrip() {
    TempDir temp("settings_roundtrip");
    const fs::path exeDir = temp.path / "app";
    const fs::path fallbackDir = temp.path / "localappdata";
    fs::create_directories(exeDir);

    auto loc = aidiediepaste::core::resolveConfigLocation(exeDir, fallbackDir);
    const fs::path settingsPath = loc.settingsFile;

    {
        aidiediepaste::core::AppSettings settings(loc);
        settings.setValue(QStringLiteral("Hotkeys/capture"), QStringLiteral("F1"));
        settings.sync();
    }

    bool ok = true;
    ok &= expect(fs::is_regular_file(settingsPath), "settings.ini must be created on disk");

    {
        aidiediepaste::core::AppSettings reloaded(loc);
        ok &= expect(reloaded.value(QStringLiteral("schema_version")).toInt() == 1,
                     "schema_version must persist as 1");
        ok &= expect(reloaded.value(QStringLiteral("Hotkeys/capture")).toString() ==
                         QStringLiteral("F1"),
                     "Custom INI value must persist across reloads");
    }

    return ok;
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    bool allPassed = true;
    allPassed &= testWritablePortableDir();
    allPassed &= testBlockedConfigFallsBack();
    allPassed &= testReadOnlySettingsFileFallsBack();
    allPassed &= testAppSettingsIniRoundTrip();

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All PortableConfig and AppSettings tests passed.\n";
    return EXIT_SUCCESS;
}
