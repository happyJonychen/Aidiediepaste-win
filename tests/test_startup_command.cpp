#include "core/config/StartupCommandUtils.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string>
#include <string_view>

namespace {

using namespace aidiediepaste::core;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

std::string_view fromUtf8(const char8_t* literal) {
    return reinterpret_cast<const char*>(literal);
}

bool testFormatStartupCommand() {
    bool ok = true;

    ok &= expect(formatStartupCommand(R"(C:\Program Files\Aidiediepaste\Aidiediepaste.exe)") ==
                     R"("C:\Program Files\Aidiediepaste\Aidiediepaste.exe")",
                 "Path with spaces must be wrapped in double quotes");

    ok &= expect(formatStartupCommand(R"(C:\Tools\Aidiediepaste.exe)") ==
                     R"("C:\Tools\Aidiediepaste.exe")",
                 "Path without spaces must also be wrapped in double quotes");

    ok &= expect(formatStartupCommand(R"(  C:\Tools\Aidiediepaste.exe  )") ==
                     R"("C:\Tools\Aidiediepaste.exe")",
                 "Surrounding whitespace must be trimmed before quoting");

    ok &= expect(formatStartupCommand(R"("C:\Tools\Aidiediepaste.exe")") ==
                     R"("C:\Tools\Aidiediepaste.exe")",
                 "Already-quoted path must not be double-quoted");

    ok &= expect(formatStartupCommand(fromUtf8(u8"C:\\工具\\My Apps\\Aidiediepaste.exe")) ==
                     fromUtf8(u8"\"C:\\工具\\My Apps\\Aidiediepaste.exe\""),
                 "UTF-8 Unicode path with spaces must be quoted cleanly");

    ok &= expect(formatStartupCommand("").empty(), "Empty path must format as empty string");
    ok &= expect(formatStartupCommand("   \t\r\n ").empty(),
                 "Whitespace-only path must format as empty string");
    ok &= expect(formatStartupCommand("\"\"").empty(),
                 "Empty quoted string must format as empty string");

    return ok;
}

bool testExtractStartupExecutablePath() {
    bool ok = true;

    ok &= expect(extractStartupExecutablePath(
                     R"("C:\Program Files\Aidiediepaste\Aidiediepaste.exe")") ==
                     R"(C:\Program Files\Aidiediepaste\Aidiediepaste.exe)",
                 "Quoted path without args must extract cleanly");

    ok &= expect(extractStartupExecutablePath(
                     R"("C:\Program Files\Aidiediepaste\Aidiediepaste.exe" --minimized --tray)") ==
                     R"(C:\Program Files\Aidiediepaste\Aidiediepaste.exe)",
                 "Quoted path with trailing CLI args must ignore arguments");

    ok &= expect(extractStartupExecutablePath(
                     R"(   "C:\App\Aidiediepaste.exe" /silent   )") ==
                     R"(C:\App\Aidiediepaste.exe)",
                 "Quoted path with surrounding whitespace and args must extract cleanly");

    ok &= expect(extractStartupExecutablePath(R"(C:\Tools\Aidiediepaste.exe)") ==
                     R"(C:\Tools\Aidiediepaste.exe)",
                 "Unquoted path without spaces must extract cleanly");

    ok &= expect(extractStartupExecutablePath(R"(C:\Tools\Aidiediepaste.exe --tray)") ==
                     R"(C:\Tools\Aidiediepaste.exe)",
                 "Unquoted path without spaces + args must strip args");

    ok &= expect(extractStartupExecutablePath(R"(C:\My Tools\Aidiediepaste.exe)") ==
                     R"(C:\My Tools\Aidiediepaste.exe)",
                 "Unquoted path with spaces ending in .exe must extract full path");

    ok &= expect(extractStartupExecutablePath(R"(C:\My Tools\Aidiediepaste.EXE --silent)") ==
                     R"(C:\My Tools\Aidiediepaste.EXE)",
                 "Unquoted path with spaces + uppercase .EXE + args must extract full path");

    ok &= expect(extractStartupExecutablePath(R"(C:\Tools\launcher --flag)") ==
                     R"(C:\Tools\launcher)",
                 "Unquoted non-.exe command with args must stop at first whitespace");

    ok &= expect(extractStartupExecutablePath(R"("C:\Tools\Aidiediepaste.exe)") ==
                     R"(C:\Tools\Aidiediepaste.exe)",
                 "Malformed unclosed quote must gracefully return inner path");

    ok &= expect(extractStartupExecutablePath("").empty(), "Empty command must return empty path");
    ok &= expect(extractStartupExecutablePath("   \t ").empty(),
                 "Whitespace command must return empty path");
    ok &= expect(extractStartupExecutablePath("\"\"").empty(),
                 "Empty quoted command must return empty path");

    return ok;
}

bool testIsSameWindowsExecutablePath() {
    bool ok = true;

    ok &= expect(isSameWindowsExecutablePath(R"(C:\Tools\Aidiediepaste.exe)",
                                             R"(C:\Tools\Aidiediepaste.exe)"),
                 "Identical paths must match");

    ok &= expect(isSameWindowsExecutablePath(R"(c:\tools\aidiediepaste.exe)",
                                             R"(C:\TOOLS\Aidiediepaste.EXE)"),
                 "Case differences must match on Windows");

    ok &= expect(isSameWindowsExecutablePath("C:/Portable/Aidiediepaste/Aidiediepaste.exe",
                                             R"(C:\Portable\Aidiediepaste\Aidiediepaste.exe)"),
                 "Forward slashes and backslashes must normalize equally");

    ok &= expect(isSameWindowsExecutablePath(R"(C:\\Tools\\\Aidiediepaste.exe)",
                                             R"(C:\Tools\Aidiediepaste.exe)"),
                 "Redundant consecutive backslashes must collapse");

    ok &= expect(isSameWindowsExecutablePath(R"(\\?\C:\Tools\Aidiediepaste.exe)",
                                             R"(C:\Tools\Aidiediepaste.exe)"),
                 "Extended-length \\\\?\\ prefix must normalize to regular path");

    ok &= expect(isSameWindowsExecutablePath(R"(\\server\share\Aidiediepaste.exe)",
                                             R"(\\SERVER\Share\aidiediepaste.exe)"),
                 "UNC paths must match case-insensitively");

    ok &= expect(isSameWindowsExecutablePath(R"(\\?\UNC\server\share\Aidiediepaste.exe)",
                                             R"(\\server\share\Aidiediepaste.exe)"),
                 "Extended-length \\\\?\\UNC\\ path must match regular UNC path");

    ok &= expect(!isSameWindowsExecutablePath(R"(\\server\share\Aidiediepaste.exe)",
                                              R"(\server\share\Aidiediepaste.exe)"),
                 "UNC path must not match non-UNC rooted path");

    ok &= expect(!isSameWindowsExecutablePath(R"(D:\Apps\Old\Aidiediepaste.exe)",
                                              R"(D:\Apps\New\Aidiediepaste.exe)"),
                 "Moved portable folder path must be detected as different");

    const std::string_view utf8A = fromUtf8(u8"C:\\工具\\Aidiediepaste.exe");
    const std::string_view utf8B = fromUtf8(u8"c:/工具/aidiediepaste.exe");
    ok &= expect(isSameWindowsExecutablePath(utf8A, utf8B),
                 "Unicode CJK path with mixed case and slashes must match");

    ok &= expect(!isSameWindowsExecutablePath("", ""), "Two empty paths must not match");
    ok &= expect(!isSameWindowsExecutablePath(R"(C:\App.exe)", ""),
                 "Non-empty and empty paths must not match");

    // Round-trip format -> extract -> compare
    const std::array<std::string_view, 3> roundTripPaths = {{
        R"(C:\Users\Standard User\Portable Apps\Aidiediepaste\Aidiediepaste.exe)",
        "D:/Tools/Aidiediepaste/Aidiediepaste.exe",
        R"(\\fileserver\tools\Aidiediepaste.exe)",
    }};
    for (const std::string_view p : roundTripPaths) {
        const std::string cmd = formatStartupCommand(p);
        const std::string extracted = extractStartupExecutablePath(cmd);
        ok &= expect(isSameWindowsExecutablePath(extracted, p),
                     "formatStartupCommand -> extractStartupExecutablePath round-trip must match");
    }

    return ok;
}

bool testStartupApprovedBinaryDisabled() {
    bool ok = true;

    ok &= expect(!isStartupApprovedBinaryDisabled({}),
                 "Empty StartupApproved binary buffer must not report disabled");

    const std::array<std::uint8_t, 12> enabledStandard = {
        0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    ok &= expect(!isStartupApprovedBinaryDisabled(enabledStandard),
                 "0x02 StartupApproved header must report enabled");

    const std::array<std::uint8_t, 12> enabledVariant = {
        0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    ok &= expect(!isStartupApprovedBinaryDisabled(enabledVariant),
                 "0x06 StartupApproved header must report enabled");

    const std::array<std::uint8_t, 12> disabledTaskManager = {
        0x03, 0x00, 0x00, 0x00, 0x7A, 0x91, 0x45, 0xB2, 0x10, 0x22, 0xDA, 0x01};
    ok &= expect(isStartupApprovedBinaryDisabled(disabledTaskManager),
                 "0x03 StartupApproved header must report disabled by Task Manager");

    const std::array<std::uint8_t, 12> disabledVariant1 = {
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    ok &= expect(isStartupApprovedBinaryDisabled(disabledVariant1),
                 "0x01 StartupApproved header must report disabled");

    const std::array<std::uint8_t, 12> disabledVariant7 = {
        0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    ok &= expect(isStartupApprovedBinaryDisabled(disabledVariant7),
                 "0x07 StartupApproved header must report disabled");

    return ok;
}

} // namespace

int main() {
    bool allPassed = true;
    allPassed &= testFormatStartupCommand();
    allPassed &= testExtractStartupExecutablePath();
    allPassed &= testIsSameWindowsExecutablePath();
    allPassed &= testStartupApprovedBinaryDisabled();

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All StartupCommandUtils tests passed.\n";
    return EXIT_SUCCESS;
}
