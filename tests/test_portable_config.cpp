#include "core/annotation/ColorUtils.h"
#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"

#include <QCoreApplication>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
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

bool testOnboardingCompletedPersistence() {
    TempDir temp("onboarding_completed");
    const fs::path exeDir = temp.path / "app";
    const fs::path fallbackDir = temp.path / "localappdata";
    fs::create_directories(exeDir);

    const auto loc = aidiediepaste::core::resolveConfigLocation(exeDir, fallbackDir);
    const fs::path settingsPath = loc.settingsFile;

    auto readIniText = [&]() {
        std::ifstream in(settingsPath, std::ios::binary);
        std::ostringstream ss;
        ss << in.rdbuf();
        return ss.str();
    };

    bool ok = true;

    // 1. Fresh AppSettings defaults onboarding_completed to false under [General] (not [%General]).
    {
        aidiediepaste::core::AppSettings settings(loc);
        ok &= expect(!settings.onboardingCompleted(),
                     "Fresh AppSettings must default onboardingCompleted() to false");
    }
    {
        const std::string iniText = readIniText();
        ok &= expect(iniText.find("[General]") != std::string::npos,
                     "settings.ini must contain [General] section");
        ok &= expect(iniText.find("[%General]") == std::string::npos,
                     "settings.ini must NOT contain escaped [%General] section");
        ok &= expect(iniText.find("onboarding_completed=false") != std::string::npos,
                     "settings.ini must persist default onboarding_completed=false under [General]");
    }

    // 2. Round-trip true -> false across reloads.
    {
        aidiediepaste::core::AppSettings settings(loc);
        settings.setOnboardingCompleted(true);
    }
    {
        const std::string iniText = readIniText();
        ok &= expect(iniText.find("onboarding_completed=true") != std::string::npos,
                     "settings.ini must persist onboarding_completed=true");
        aidiediepaste::core::AppSettings reloaded(loc);
        ok &= expect(reloaded.onboardingCompleted(),
                     "Reloaded onboardingCompleted() must be true");
        reloaded.setOnboardingCompleted(false);
    }
    {
        aidiediepaste::core::AppSettings reloaded(loc);
        ok &= expect(!reloaded.onboardingCompleted(),
                     "Reloaded onboardingCompleted() must be false after reset");
    }

    // 3. Strict INI parsing for hand-edited / invalid values (only true/1 are truthy).
    auto writeRawOnboardingValue = [&](const char* rawValue) {
        std::ofstream out(settingsPath, std::ios::binary | std::ios::trunc);
        out << "[General]\nschema_version=1\nonboarding_completed=" << rawValue << "\n";
    };

    writeRawOnboardingValue("1");
    {
        aidiediepaste::core::AppSettings reloaded(loc);
        ok &= expect(reloaded.onboardingCompleted(),
                     "onboarding_completed=1 must parse as true");
    }

    writeRawOnboardingValue("TRUE");
    {
        aidiediepaste::core::AppSettings reloaded(loc);
        ok &= expect(reloaded.onboardingCompleted(),
                     "onboarding_completed=TRUE must parse as true");
    }

    for (const char* falsyValue : {"0", "false", "FALSE", "yes", "garbage", ""}) {
        writeRawOnboardingValue(falsyValue);
        aidiediepaste::core::AppSettings reloaded(loc);
        ok &= expect(!reloaded.onboardingCompleted(),
                     "Non-true/1 onboarding_completed INI value must safely fall back to false");
    }

    return ok;
}

bool testUpdateSettingsPersistence() {
    TempDir temp("update_settings");
    const fs::path exeDir = temp.path / "app";
    const fs::path fallbackDir = temp.path / "localappdata";
    fs::create_directories(exeDir);

    const auto loc = aidiediepaste::core::resolveConfigLocation(exeDir, fallbackDir);
    const fs::path settingsPath = loc.settingsFile;

    bool ok = true;

    // 1. Fresh AppSettings defaults auto_check_on_startup=true and skipped_version=""
    {
        aidiediepaste::core::AppSettings settings(loc);
        ok &= expect(settings.autoCheckUpdatesOnStartup(),
                     "Fresh AppSettings must default autoCheckUpdatesOnStartup() to true");
        ok &= expect(settings.skippedUpdateVersion().isEmpty(),
                     "Fresh AppSettings must default skippedUpdateVersion() to empty");
    }

    // 2. Round-trip false -> true and skipped version normalization (strips leading 'v')
    {
        aidiediepaste::core::AppSettings settings(loc);
        settings.setAutoCheckUpdatesOnStartup(false);
        settings.setSkippedUpdateVersion(QStringLiteral("v0.6.0"));
    }
    {
        aidiediepaste::core::AppSettings reloaded(loc);
        ok &= expect(!reloaded.autoCheckUpdatesOnStartup(),
                     "Reloaded autoCheckUpdatesOnStartup() must be false");
        ok &= expect(reloaded.skippedUpdateVersion() == QStringLiteral("0.6.0"),
                     "skippedUpdateVersion() must normalize leading 'v' and persist");
        reloaded.setAutoCheckUpdatesOnStartup(true);
        reloaded.setSkippedUpdateVersion(QString());
    }
    {
        aidiediepaste::core::AppSettings reloaded(loc);
        ok &= expect(reloaded.autoCheckUpdatesOnStartup(),
                     "Reloaded autoCheckUpdatesOnStartup() must be true");
        ok &= expect(reloaded.skippedUpdateVersion().isEmpty(),
                     "Cleared skippedUpdateVersion() must persist empty");
    }

    // 3. Strict boolean parsing defaulting to true when absent/invalid (only false/0 return false)
    auto writeRawAutoCheck = [&](const char* rawValue) {
        std::ofstream out(settingsPath, std::ios::binary | std::ios::trunc);
        out << "[General]\nschema_version=1\n[Update]\nauto_check_on_startup=" << rawValue << "\n";
    };

    for (const char* falsyVal : {"false", "FALSE", "0"}) {
        writeRawAutoCheck(falsyVal);
        aidiediepaste::core::AppSettings reloaded(loc);
        ok &= expect(!reloaded.autoCheckUpdatesOnStartup(),
                     "Explicit false/0 auto_check_on_startup must evaluate false");
    }
    for (const char* truthyOrInvalid : {"true", "TRUE", "1", "garbage", ""}) {
        writeRawAutoCheck(truthyOrInvalid);
        aidiediepaste::core::AppSettings reloaded(loc);
        ok &= expect(reloaded.autoCheckUpdatesOnStartup(),
                     "Truthy or invalid auto_check_on_startup must safely default to true");
    }

    return ok;
}

bool testCustomAnnotationColorAndRecentColorsPersistence() {
    using namespace aidiediepaste::core;

    TempDir temp("custom_colors");
    const fs::path exeDir = temp.path / "app";
    const fs::path fallbackDir = temp.path / "localappdata";
    fs::create_directories(exeDir);

    const auto loc = resolveConfigLocation(exeDir, fallbackDir);
    const fs::path settingsPath = loc.settingsFile;

    bool ok = true;

    // 1. Fresh settings default annotationColor to #EF4444 and empty recent custom colors
    {
        AppSettings settings(loc);
        ok &= expect(settings.annotationColor() == QStringLiteral("#EF4444"),
                     "Fresh AppSettings annotationColor must default to #EF4444");
        ok &= expect(settings.recentCustomAnnotationColors().empty(),
                     "Fresh AppSettings recentCustomAnnotationColors must be empty");

        // Persist arbitrary non-preset custom colors & shorthand
        settings.setAnnotationColor(QStringLiteral("  #10b981  "));
        const std::vector<RgbaColor> customList = {
            kAnnotationPresetColors[0], // Preset Red -> must be filtered out
            {0x10, 0xB9, 0x81, 255},
            {0x8B, 0x5C, 0xF6, 255},
            {0xEC, 0x48, 0x99, 255},
            {0x14, 0xB8, 0xA6, 255},
            {0xF9, 0x73, 0x16, 255},
            {0x63, 0x66, 0xF1, 255},
            {0xAA, 0xBB, 0xCC, 255}, // 7th custom -> capped at 6
        };
        settings.setRecentCustomAnnotationColors(customList);
    }

    // 2. Verify INI file uses semicolon delimiter (no comma-list splitting) & round-trips cleanly
    {
        std::ifstream in(settingsPath, std::ios::binary);
        std::ostringstream ss;
        ss << in.rdbuf();
        const std::string iniText = ss.str();
        ok &= expect(iniText.find("color=#10B981") != std::string::npos,
                     "Custom annotation color must persist canonically as #10B981 in settings.ini");
        ok &= expect(
            iniText.find("recent_custom_colors=\"#10B981;#8B5CF6;#EC4899;#14B8A6;#F97316;#6366F1\"") !=
                std::string::npos,
            "recent_custom_colors must persist semicolon-delimited, preset-filtered, capped at 6");
    }

    {
        AppSettings reloaded(loc);
        ok &= expect(reloaded.annotationColor() == QStringLiteral("#10B981"),
                     "Reloaded custom annotationColor must match #10B981");
        const auto recent = reloaded.recentCustomAnnotationColors();
        ok &= expect(recent.size() == kMaxRecentCustomColors &&
                         recent[0] == RgbaColor{0x10, 0xB9, 0x81, 255} &&
                         recent[5] == RgbaColor{0x63, 0x66, 0xF1, 255},
                     "Reloaded recentCustomAnnotationColors must match exact 6 persisted colors");

        // Shorthand #RGB canonicalizes to #RRGGBB
        reloaded.setAnnotationColor(QStringLiteral("#0af"));
    }
    {
        AppSettings reloaded(loc);
        ok &= expect(reloaded.annotationColor() == QStringLiteral("#00AAFF"),
                     "Shorthand #0af must canonicalize and reload as #00AAFF");
    }

    // 3. Hand-edited invalid Annotation/color & noisy recent_custom_colors degrade safely
    //    (semicolons inside INI values are quoted per standard INI syntax so ';' isn't a comment)
    {
        std::ofstream out(settingsPath, std::ios::binary | std::ios::trunc);
        out << "[General]\nschema_version=1\n"
            << "[Annotation]\n"
            << "color=not_a_hex\n"
            << "recent_custom_colors=\"not_hex;#EF4444;#123456; ;#123456;#abc\"\n";
    }
    {
        AppSettings reloaded(loc);
        ok &= expect(reloaded.annotationColor() == QStringLiteral("#EF4444"),
                     "Malformed hand-edited Annotation/color must fall back to #EF4444");
        const auto recent = reloaded.recentCustomAnnotationColors();
        ok &= expect(recent.size() == 2U &&
                         recent[0] == RgbaColor{0x12, 0x34, 0x56, 255} &&
                         recent[1] == RgbaColor{0xAA, 0xBB, 0xCC, 255},
                     "Hand-edited recent_custom_colors must ignore bad/preset/dup tokens cleanly");
    }

    return ok;
}

bool testColorPickerFormatPersistence() {
    using namespace aidiediepaste::core;

    TempDir temp("color_picker_format");
    const fs::path exeDir = temp.path / "app";
    const fs::path fallbackDir = temp.path / "localappdata";
    fs::create_directories(exeDir);

    const auto loc = resolveConfigLocation(exeDir, fallbackDir);
    const fs::path settingsPath = loc.settingsFile;

    bool ok = true;

    // 1. Fresh settings default to ColorCopyFormat::Hex
    {
        AppSettings settings(loc);
        ok &= expect(settings.colorPickerFormat() == ColorCopyFormat::Hex,
                     "Fresh AppSettings colorPickerFormat must default to Hex");
        settings.setColorPickerFormat(ColorCopyFormat::Rgb);
    }

    // 2. Verify INI persistence under [Capture]/color_picker_format and reload as Rgb -> Hex
    {
        std::ifstream in(settingsPath, std::ios::binary);
        std::ostringstream ss;
        ss << in.rdbuf();
        const std::string iniText = ss.str();
        ok &= expect(iniText.find("[Capture]") != std::string::npos &&
                         iniText.find("color_picker_format=rgb") != std::string::npos,
                     "settings.ini must persist color_picker_format=rgb under [Capture]");
    }
    {
        AppSettings reloaded(loc);
        ok &= expect(reloaded.colorPickerFormat() == ColorCopyFormat::Rgb,
                     "Reloaded colorPickerFormat must match Rgb");
        reloaded.setColorPickerFormat(ColorCopyFormat::Hex);
    }
    {
        AppSettings reloaded(loc);
        ok &= expect(reloaded.colorPickerFormat() == ColorCopyFormat::Hex,
                     "Reloaded colorPickerFormat must match Hex after toggling back");
    }

    // 3. Hand-edited case-insensitive & invalid INI values degrade safely
    auto writeRawFormat = [&](const char* rawVal) {
        std::ofstream out(settingsPath, std::ios::binary | std::ios::trunc);
        out << "[General]\nschema_version=1\n[Capture]\ncolor_picker_format=" << rawVal << "\n";
    };

    writeRawFormat("  RGB  ");
    {
        AppSettings reloaded(loc);
        ok &= expect(reloaded.colorPickerFormat() == ColorCopyFormat::Rgb,
                     "Trimmed uppercase 'RGB' in settings.ini must parse as Rgb");
    }
    for (const char* invalidVal : {"", "hsv", "cmyk", "123"}) {
        writeRawFormat(invalidVal);
        AppSettings reloaded(loc);
        ok &= expect(reloaded.colorPickerFormat() == ColorCopyFormat::Hex,
                     "Invalid or empty color_picker_format must fall back cleanly to Hex");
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
    allPassed &= testOnboardingCompletedPersistence();
    allPassed &= testUpdateSettingsPersistence();
    allPassed &= testCustomAnnotationColorAndRecentColorsPersistence();
    allPassed &= testColorPickerFormatPersistence();

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All PortableConfig and AppSettings tests passed.\n";
    return EXIT_SUCCESS;
}
