#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"
#include "core/i18n/TranslationCatalog.h"
#include "core/update/UpdateTypes.h"
#include "core/update/UpdateUtils.h"
#include "platform/IUpdateService.h"
#include "platform/windows/PortableUpdateApplier.h"
#include "platform/windows/UpdateDiagnosticsLog.h"
#include "platform/windows/WinUpdateService.h"
#include "ui/LocalizationManager.h"
#include "ui/UpdateDialog.h"

#include <miniz.h>

#include <QApplication>
#include <QCoreApplication>
#include <QEventLoop>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>

namespace {

namespace fs = std::filesystem;
using namespace aidiediepaste::core;
using namespace aidiediepaste::platform;

struct TempDir {
    fs::path path;

    explicit TempDir(const std::wstring& suffix) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() /
               (L"aidiediepaste_update_test_" + suffix + L"_" + std::to_wstring(stamp));
        fs::create_directories(path);
    }

    ~TempDir() {
        for (int attempt = 0; attempt < 40; ++attempt) {
            std::error_code ec;
            fs::remove_all(path, ec);
            if (!ec || !fs::exists(path, ec)) {
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }
};

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

void writeFileText(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

std::string readFileText(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

struct ZipEntrySpec {
    std::string name;
    std::string content;
};

bool createTestZip(const fs::path& zipPath, const std::vector<ZipEntrySpec>& entries) {
    fs::create_directories(zipPath.parent_path());
    FILE* fp = nullptr;
    if (::_wfopen_s(&fp, zipPath.c_str(), L"wb") != 0 || fp == nullptr) {
        return false;
    }
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_cfile(&zip, fp, 0)) {
        std::fclose(fp);
        return false;
    }
    bool ok = true;
    for (const auto& entry : entries) {
        if (!mz_zip_writer_add_mem(&zip,
                                   entry.name.c_str(),
                                   entry.content.data(),
                                   entry.content.size(),
                                   static_cast<mz_uint>(MZ_DEFAULT_LEVEL))) {
            ok = false;
            break;
        }
    }
    if (ok) {
        ok = mz_zip_writer_finalize_archive(&zip) != 0;
    }
    mz_zip_writer_end(&zip);
    std::fclose(fp);
    return ok;
}

bool testSemVerParsingAndComparison() {
    bool ok = true;

    const auto v050 = parseSemVer("v0.5.0");
    const auto v060 = parseSemVer("0.6.0");
    const auto v099 = parseSemVer("0.9.9");
    const auto v0100 = parseSemVer("0.10.0");
    const auto v060Rc = parseSemVer("v0.6.0-rc.1");
    const auto v100Build = parseSemVer("V1.0.0+20261222");

    ok &= expect(v050.has_value() && formatSemVer(*v050) == "0.5.0" && !v050->isPrerelease,
                 "parseSemVer('v0.5.0') must succeed");
    ok &= expect(v060.has_value() && v099.has_value() && v0100.has_value(),
                 "parseSemVer numeric versions must succeed");
    ok &= expect(v060Rc.has_value() && v060Rc->isPrerelease && formatSemVer(*v060Rc) == "0.6.0",
                 "parseSemVer('v0.6.0-rc.1') must mark prerelease");
    ok &= expect(v100Build.has_value() && !v100Build->isPrerelease &&
                     formatSemVer(*v100Build) == "1.0.0",
                 "parseSemVer must strip +build metadata cleanly");

    ok &= expect(isNewerStableVersion(*v050, *v060), "v0.5.0 < v0.6.0");
    ok &= expect(!isNewerStableVersion(*v060, *v050), "v0.6.0 is not older than v0.5.0");
    ok &= expect(!isNewerStableVersion(*v060, *v060), "Equal versions are not newer");
    ok &= expect(isNewerStableVersion(*v099, *v0100), "0.10.0 > 0.9.9");
    ok &= expect(!isNewerStableVersion(*v050, *v060Rc),
                 "Prerelease candidate must never trigger stable update");
    ok &= expect(isNewerStableVersion(*v060Rc, *v060),
                 "Stable 0.6.0 must beat prerelease 0.6.0-rc.1");

    for (const char* bad : {"", "v", "0.5", "0.5.0.1", "a.b.c", "0.-1.0", "0.5.0-", "0.5.0+"}) {
        ok &= expect(!parseSemVer(bad).has_value(), "Malformed SemVer string must be rejected");
    }

    return ok;
}

bool testGitHubReleaseJsonParsing() {
    bool ok = true;

    const std::string validJson = R"json({
        "tag_name": "v0.6.0",
        "draft": false,
        "prerelease": false,
        "html_url": "https://github.com/happyJonychen/Aidiediepaste-win/releases/tag/v0.6.0",
        "body": "## Highlights\n- Delayed Capture\n- First-Run User Guide",
        "assets": [
            {
                "name": "Aidiediepaste-0.6.0-win64-portable.zip",
                "size": 36700160,
                "browser_download_url": "https://github.com/happyJonychen/Aidiediepaste-win/releases/download/v0.6.0/Aidiediepaste-0.6.0-win64-portable.zip"
            },
            {
                "name": "SHA256SUMS.txt",
                "size": 108,
                "browser_download_url": "https://github.com/happyJonychen/Aidiediepaste-win/releases/download/v0.6.0/SHA256SUMS.txt"
            }
        ]
    })json";

    const auto parsed = parseGitHubLatestReleaseJson(validJson);
    ok &= expect(parsed.status == ReleaseJsonParseStatus::Ok, "Valid GitHub release JSON must parse");
    ok &= expect(parsed.release.version == "0.6.0", "Canonical version must be 0.6.0");
    ok &= expect(parsed.release.zipAssetName == "Aidiediepaste-0.6.0-win64-portable.zip",
                 "Portable ZIP asset name mismatch");
    ok &= expect(parsed.release.zipSizeBytes == 36700160ULL, "ZIP size mismatch");
    ok &= expect(parsed.release.releaseNotesMarkdown.find("Delayed Capture") != std::string::npos,
                 "Release notes must be extracted");

    const std::string draftJson = R"json({"tag_name":"v0.6.0","draft":true,"prerelease":false,"assets":[]})json";
    ok &= expect(parseGitHubLatestReleaseJson(draftJson).status ==
                     ReleaseJsonParseStatus::SkippedDraftOrPrerelease,
                 "Draft release must be skipped");

    const std::string preJson = R"json({"tag_name":"v0.6.0-beta.1","draft":false,"prerelease":false,"assets":[]})json";
    ok &= expect(parseGitHubLatestReleaseJson(preJson).status ==
                     ReleaseJsonParseStatus::SkippedDraftOrPrerelease,
                 "Prerelease tag must be skipped");

    const std::string missingShaJson = R"json({
        "tag_name": "v0.6.0",
        "draft": false,
        "prerelease": false,
        "assets": [
            {
                "name": "Aidiediepaste-0.6.0-win64-portable.zip",
                "size": 1024,
                "browser_download_url": "https://github.com/happyJonychen/Aidiediepaste-win/releases/download/v0.6.0/Aidiediepaste-0.6.0-win64-portable.zip"
            }
        ]
    })json";
    ok &= expect(parseGitHubLatestReleaseJson(missingShaJson).status ==
                     ReleaseJsonParseStatus::MissingSha256SumsAsset,
                 "Missing SHA256SUMS.txt must fail with MissingSha256SumsAsset");

    const std::string evilHostJson = R"json({
        "tag_name": "v0.6.0",
        "draft": false,
        "prerelease": false,
        "assets": [
            {
                "name": "Aidiediepaste-0.6.0-win64-portable.zip",
                "size": 1024,
                "browser_download_url": "https://evil.example.com/Aidiediepaste-0.6.0-win64-portable.zip"
            },
            {
                "name": "SHA256SUMS.txt",
                "size": 100,
                "browser_download_url": "https://github.com/happyJonychen/Aidiediepaste-win/releases/download/v0.6.0/SHA256SUMS.txt"
            }
        ]
    })json";
    ok &= expect(parseGitHubLatestReleaseJson(evilHostJson).status ==
                     ReleaseJsonParseStatus::DisallowedAssetUrl,
                 "Untrusted download host must fail with DisallowedAssetUrl");

    return ok;
}

bool testSha256SumsParsing() {
    bool ok = true;

    const std::string hashA = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    const std::string hashUpper = "ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789";
    const std::string hashLower = "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789";

    // UTF-8 BOM + CRLF + comment + double-space + binary '*' mode
    const std::string text =
        "\xEF\xBB\xBF# Official release checksums\r\n" +
        hashA + "  Aidiediepaste-0.6.0-win64-portable.zip\r\n" +
        hashUpper + " *./OtherAsset.zip\r\n";

    const auto got1 = parseSha256SumsText(text, "Aidiediepaste-0.6.0-win64-portable.zip");
    ok &= expect(got1.has_value() && *got1 == hashA, "Must parse standard BOM+CRLF SHA256SUMS line");

    const auto got2 = parseSha256SumsText(text, "otherasset.zip");
    ok &= expect(got2.has_value() && *got2 == hashLower,
                 "Must parse binary '*' + './' prefix and normalize uppercase hex to lowercase");

    ok &= expect(!parseSha256SumsText(text, "missing.zip").has_value(),
                 "Missing target asset must return std::nullopt");

    const std::string shortHash = "0123456789abcdef  Aidiediepaste-0.6.0-win64-portable.zip\n";
    ok &= expect(!parseSha256SumsText(shortHash, "Aidiediepaste-0.6.0-win64-portable.zip").has_value(),
                 "Non-64-hex digest must be rejected");

    return ok;
}

bool testUrlAllowlistAndZipSlip() {
    bool ok = true;

    for (const char* allowed : {
             "https://api.github.com/repos/happyJonychen/Aidiediepaste-win/releases/latest",
             "https://github.com/happyJonychen/Aidiediepaste-win/releases/download/v0.6.0/Aidiediepaste-0.6.0-win64-portable.zip",
             "https://objects.githubusercontent.com/github-production-release-asset-2e65be/123?X-Amz-Signature=abc",
             "https://release-assets.githubusercontent.com/file.zip?sig=xyz",
             "https://github-releases.githubusercontent.com:443/bucket/file.zip?token=1",
         }) {
        ok &= expect(isAllowedUpdateDownloadUrl(allowed),
                     "Official HTTPS GitHub release URL must be allowed");
    }

    for (const char* rejected : {
             "http://github.com/happyJonychen/Aidiediepaste-win/releases",
             "file:///C:/Windows/System32/calc.exe",
             "https://user:pass@github.com/repo",
             "https://github.com.evil.com/release.zip",
             "https://evil-github.com/release.zip",
             "https://github.com:8443/release.zip",
             "https://objects.githubusercontent.com/bad path",
             "",
         }) {
        ok &= expect(!isAllowedUpdateDownloadUrl(rejected),
                     "Non-HTTPS or untrusted URL must be rejected");
    }

    ok &= expect(validateZipEntryRelativePath("Aidiediepaste-0.6.0-win64-portable/Aidiediepaste.exe") ==
                     std::optional<std::string>("Aidiediepaste-0.6.0-win64-portable/Aidiediepaste.exe"),
                 "Normal nested relative ZIP path must pass");
    ok &= expect(validateZipEntryRelativePath("platforms\\qwindows.dll") ==
                     std::optional<std::string>("platforms/qwindows.dll"),
                 "Backslash relative ZIP path must normalize cleanly");

    for (const char* badPath : {
             "",
             "../evil.txt",
             "a/../../evil.txt",
             "/abs/path.dll",
             "\\abs\\path.dll",
             "\\\\server\\share\\file.dll",
             "C:\\Windows\\evil.dll",
             "Aidiediepaste.exe:ads",
             "dir/CON.txt",
             "NUL",
             "dir//double.txt",
             "trailing_space /a.txt",
             "trailing_dot./a.txt",
         }) {
        ok &= expect(!validateZipEntryRelativePath(badPath).has_value(),
                     "Unsafe Zip-Slip / Windows device path must be rejected");
    }

    std::string withNul = "good.txt";
    withNul.push_back('\0');
    withNul += "bad";
    ok &= expect(!validateZipEntryRelativePath(withNul).has_value(),
                 "ZIP path containing embedded NUL byte must be rejected");

    ok &= expect(isProtectedPortableRelativePath("config/settings.ini"),
                 "config/settings.ini must be protected");
    ok &= expect(isProtectedPortableRelativePath("CONFIG\\extra.dat"),
                 "Case-insensitive CONFIG\\ must be protected");
    ok &= expect(!isProtectedPortableRelativePath("ocr/ch_PP-OCRv4_det_infer.onnx"),
                 "ocr/ model path must not be marked as config/");

    return ok;
}

bool testBcryptSha256AndMinizExtraction() {
    bool ok = true;

    // Include CJK characters in directory name to verify full UTF-16 Unicode path safety.
    TempDir temp(L"bcrypt_miniz_测试路径");

    // 1. Real BCrypt SHA-256 against NIST "abc" vector
    const fs::path abcFile = temp.path / L"abc_测试.txt";
    writeFileText(abcFile, "abc");
    const auto abcHash = WinUpdateService::computeFileSha256Hex(abcFile);
    ok &= expect(abcHash.has_value() &&
                     *abcHash == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
                 "BCrypt SHA-256('abc') must match official NIST vector");

    // 2. Multi-chunk (> 150 KiB) deterministic SHA-256 consistency
    const fs::path bigFile = temp.path / L"multi_chunk.bin";
    const std::string bigData(160U * 1024U, 'A');
    writeFileText(bigFile, bigData);
    const auto bigHash1 = WinUpdateService::computeFileSha256Hex(bigFile);
    const auto bigHash2 = WinUpdateService::computeFileSha256Hex(bigFile);
    ok &= expect(bigHash1.has_value() && bigHash1->size() == 64U && bigHash1 == bigHash2,
                 "BCrypt multi-chunk SHA-256 must produce deterministic 64-char hex");

    // 3. Single top-level folder ZIP (exact scripts/package-portable.ps1 layout)
    const fs::path nestedZip = temp.path / L"nested_便携.zip";
    ok &= expect(createTestZip(
                     nestedZip,
                     {
                         {"Aidiediepaste-0.6.0-win64-portable/Aidiediepaste.exe", "NEW_EXE_BYTES"},
                         {"Aidiediepaste-0.6.0-win64-portable/Qt6Core.dll", "NEW_QT6CORE"},
                         {"Aidiediepaste-0.6.0-win64-portable/THIRD_PARTY_LICENSES/miniz-LICENSE.txt",
                          "MIT LICENSE TEXT"},
                     }),
                 "Creating nested test ZIP must succeed");

    const fs::path nestedOut = temp.path / L"out_nested_解压";
    const auto nestedRes = WinUpdateService::extractPortableZipSecurely(nestedZip, nestedOut);
    ok &= expect(nestedRes.ok, "Nested portable ZIP extraction must succeed");
    ok &= expect(nestedRes.stagedRootDir == nestedOut / L"Aidiediepaste-0.6.0-win64-portable",
                 "Nested portable ZIP must resolve inner single top-level folder as stagedRootDir");
    ok &= expect(readFileText(nestedRes.stagedRootDir / L"Aidiediepaste.exe") == "NEW_EXE_BYTES",
                 "Extracted Aidiediepaste.exe payload mismatch");
    ok &= expect(readFileText(nestedRes.stagedRootDir / L"THIRD_PARTY_LICENSES" /
                              L"miniz-LICENSE.txt") == "MIT LICENSE TEXT",
                 "Extracted nested license payload mismatch");

    // 4. Flat-root ZIP layout
    const fs::path flatZip = temp.path / L"flat.zip";
    ok &= expect(createTestZip(
                     flatZip,
                     {
                         {"Aidiediepaste.exe", "FLAT_EXE"},
                         {"Qt6Core.dll", "FLAT_QT"},
                     }),
                 "Creating flat test ZIP must succeed");
    const fs::path flatOut = temp.path / L"out_flat";
    const auto flatRes = WinUpdateService::extractPortableZipSecurely(flatZip, flatOut);
    ok &= expect(flatRes.ok && flatRes.stagedRootDir == flatOut,
                 "Flat-root portable ZIP must resolve extractDir as stagedRootDir");

    // 5. Malicious Zip-Slip ZIP must be rejected BEFORE any file escapes
    const fs::path evilZip = temp.path / L"evil_zipslip.zip";
    ok &= expect(createTestZip(
                     evilZip,
                     {
                         {"Aidiediepaste.exe", "OK"},
                         {"../../escaped_pwn.txt", "MALICIOUS"},
                     }),
                 "Creating malicious Zip-Slip test ZIP must succeed");
    const fs::path evilOut = temp.path / L"sub" / L"out_evil";
    const auto evilRes = WinUpdateService::extractPortableZipSecurely(evilZip, evilOut);
    ok &= expect(!evilRes.ok && evilRes.errorKind == UpdateErrorKind::ZipSlipDetected,
                 "Zip-Slip archive must fail with ZipSlipDetected");
    ok &= expect(!fs::exists(temp.path / L"escaped_pwn.txt"),
                 "Zip-Slip entry must NEVER write outside extractDir");

    // 6. Invalid layout ZIP (missing Qt6Core.dll) must fail with InvalidPackageLayout
    const fs::path badLayoutZip = temp.path / L"bad_layout.zip";
    ok &= expect(createTestZip(badLayoutZip, {{"README.txt", "not a bundle"}}),
                 "Creating bad-layout test ZIP must succeed");
    const auto badLayoutRes =
        WinUpdateService::extractPortableZipSecurely(badLayoutZip, temp.path / L"out_bad");
    ok &= expect(!badLayoutRes.ok && badLayoutRes.errorKind == UpdateErrorKind::InvalidPackageLayout,
                 "Archive missing Aidiediepaste.exe/Qt6Core.dll must fail with InvalidPackageLayout");

    return ok;
}

bool testPortableDirectorySwapAndRollback() {
    bool ok = true;

    // Part A: Success + strict config/ protection + shared-folder user file preservation
    {
        TempDir temp(L"applier_success");
        const fs::path srcDir = temp.path / L"staged";
        const fs::path tgtDir = temp.path / L"Downloads_shared";

        // Existing target directory (simulating unzipped into shared Downloads/ folder!)
        writeFileText(tgtDir / L"Aidiediepaste.exe", "OLD_EXE_V050");
        writeFileText(tgtDir / L"Qt6Core.dll", "OLD_QT6_V050");
        writeFileText(tgtDir / L"platforms" / L"qwindows.dll", "OLD_QWIN_V050");
        writeFileText(tgtDir / L"config" / L"settings.ini", "[Hotkeys]\ncapture=F9\n");
        writeFileText(tgtDir / L"notes.txt", "MY_PERSONAL_NOTES");
        writeFileText(tgtDir / L"MyDocs" / L"report.pdf", "IMPORTANT_PDF");

        // Staged update directory (even includes a hostile config/settings.ini to prove it is skipped!)
        writeFileText(srcDir / L"Aidiediepaste.exe", "NEW_EXE_V060");
        writeFileText(srcDir / L"Qt6Core.dll", "NEW_QT6_V060");
        writeFileText(srcDir / L"platforms" / L"qwindows.dll", "NEW_QWIN_V060");
        writeFileText(srcDir / L"THIRD_PARTY_LICENSES" / L"miniz-LICENSE.txt", "MIT_NOTICE");
        writeFileText(srcDir / L"config" / L"settings.ini", "SHOULD_NEVER_OVERWRITE");

        ApplyUpdateOptions opts{};
        opts.sourceDir = srcDir;
        opts.targetDir = tgtDir;
        opts.maxIoRetries = 2;
        opts.retryDelayMs = 10;

        const ApplyUpdateOutcome res = applyPortableDirectoryUpdate(opts);
        ok &= expect(res.ok && !res.rolledBack, "Portable directory swap must succeed");
        ok &= expect(readFileText(tgtDir / L"Aidiediepaste.exe") == "NEW_EXE_V060",
                     "Aidiediepaste.exe must be updated");
        ok &= expect(readFileText(tgtDir / L"Qt6Core.dll") == "NEW_QT6_V060",
                     "Qt6Core.dll must be updated");
        ok &= expect(readFileText(tgtDir / L"platforms" / L"qwindows.dll") == "NEW_QWIN_V060",
                     "Nested platforms/qwindows.dll must be updated");
        ok &= expect(readFileText(tgtDir / L"THIRD_PARTY_LICENSES" / L"miniz-LICENSE.txt") ==
                         "MIT_NOTICE",
                     "Newly introduced nested file must be installed cleanly");
        ok &= expect(readFileText(tgtDir / L"config" / L"settings.ini") ==
                         "[Hotkeys]\ncapture=F9\n",
                     "config/settings.ini MUST remain untouched");
        ok &= expect(readFileText(tgtDir / L"notes.txt") == "MY_PERSONAL_NOTES" &&
                         readFileText(tgtDir / L"MyDocs" / L"report.pdf") == "IMPORTANT_PDF",
                     "Unrelated shared-folder user files MUST remain completely untouched");
    }

    // Part B: Simulated mid-copy failure triggers atomic rollback restoring original files intact
    {
        TempDir temp(L"applier_rollback");
        const fs::path srcDir = temp.path / L"staged";
        const fs::path tgtDir = temp.path / L"target";

        writeFileText(tgtDir / L"Aidiediepaste.exe", "ORIG_EXE_INTACT");
        writeFileText(tgtDir / L"Qt6Core.dll", "ORIG_QT_INTACT");
        writeFileText(tgtDir / L"config" / L"settings.ini", "ORIG_SETTINGS");
        writeFileText(tgtDir / L"notes.txt", "ORIG_NOTES");

        writeFileText(srcDir / L"Aidiediepaste.exe", "CORRUPT_PARTIAL_EXE");
        writeFileText(srcDir / L"Qt6Core.dll", "CORRUPT_PARTIAL_QT");
        writeFileText(srcDir / L"brand_new_subdir" / L"extra.dat", "NEW_EXTRA_FILE");

        ApplyUpdateOptions opts{};
        opts.sourceDir = srcDir;
        opts.targetDir = tgtDir;
        opts.maxIoRetries = 0;
        opts.retryDelayMs = 0;

        int copyCallCount = 0;
        const ApplyUpdateOutcome res = applyPortableDirectoryUpdate(
            opts,
            [&copyCallCount](const fs::path& from, const fs::path& to) -> bool {
                ++copyCallCount;
                if (copyCallCount == 2) {
                    return false; // Simulate mid-update disk full / locked file failure on 2nd file.
                }
                std::error_code ec;
                return fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec) && !ec;
            });

        ok &= expect(!res.ok && res.rolledBack,
                     "Mid-copy failure must return ok=false with rolledBack=true");
        ok &= expect(readFileText(tgtDir / L"Aidiediepaste.exe") == "ORIG_EXE_INTACT",
                     "Rollback must restore original Aidiediepaste.exe byte-for-byte");
        ok &= expect(readFileText(tgtDir / L"Qt6Core.dll") == "ORIG_QT_INTACT",
                     "Rollback must restore original Qt6Core.dll byte-for-byte");
        ok &= expect(!fs::exists(tgtDir / L"brand_new_subdir" / L"extra.dat"),
                     "Rollback must remove any newly written files");
        ok &= expect(!fs::exists(res.backupDirUsed),
                     "Rollback must remove temporary backup directory");
        ok &= expect(readFileText(tgtDir / L"config" / L"settings.ini") == "ORIG_SETTINGS" &&
                         readFileText(tgtDir / L"notes.txt") == "ORIG_NOTES",
                     "Rollback must preserve config/ and unrelated user files");
    }

    return ok;
}

fs::path currentExecutablePath() {
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        const DWORD len = ::GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) {
            return {};
        }
        if (len < buf.size() - 1U) {
            buf.resize(len);
            return fs::path(buf).make_preferred();
        }
        buf.resize(buf.size() * 2U);
    }
}

std::string wideToUtf8Local(std::wstring_view wide) {
    if (wide.empty()) {
        return {};
    }
    const int needed = ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<std::size_t>(needed), '\0');
    ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

class MockUpdateService final : public IUpdateService {
public:
    UpdateStageResult stageResultToReturn;

    UpdateCheckResult checkLatestRelease(std::string_view /*currentVersion*/,
                                         const std::atomic_bool& /*cancelFlag*/) override {
        return {};
    }

    bool isInstallDirectoryWritable(const fs::path& /*installDir*/,
                                    std::string& /*reasonOut*/) override {
        return true;
    }

    UpdateStageResult downloadVerifyAndStage(const UpdateReleaseInfo& /*release*/,
                                             const std::atomic_bool& /*cancelFlag*/,
                                             ProgressCallback onProgress) override {
        if (onProgress) {
            onProgress({UpdateStagePhase::DownloadingZip, 1024, 1024});
        }
        return stageResultToReturn;
    }

    UpdateLaunchResult launchStagedUpdater(const UpdateStageResult& /*staged*/,
                                           const fs::path& /*targetDir*/,
                                           std::uint32_t /*currentPid*/) override {
        return {.ok = true, .errorKind = UpdateErrorKind::None, .errorDetail = {}};
    }

    void cleanupStaleTempUpdates(const fs::path& /*explicitCleanupDir*/,
                                 const fs::path& /*explicitBackupDir*/) override {}

    void cancelActiveRequests(const std::atomic_bool* /*cancelFlag*/) noexcept override {}
};

QPushButton* findVisibleButtonByText(QWidget* root, const QString& expectedText) {
    const auto buttons = root->findChildren<QPushButton*>();
    for (QPushButton* btn : buttons) {
        if (btn != nullptr && btn->isVisibleTo(root) && btn->text() == expectedText) {
            return btn;
        }
    }
    return nullptr;
}

bool testStagedLauncherAndCliApplyEndToEnd() {
    bool ok = true;

    const fs::path selfExe = currentExecutablePath();
    if (!expect(!selfExe.empty() && fs::is_regular_file(selfExe),
                "Current test executable path must be resolvable")) {
        return false;
    }

    resetUpdateDiagnosticsLog("test_e2e_begin");

    // Unicode + spaces in all staged/target/cleanup paths to exercise CreateProcessW quoting.
    TempDir temp(L"e2e_cli_测试 dir");
    const fs::path stagedRoot = temp.path / L"staged 测试 dir";
    const fs::path targetDir = temp.path / L"target 测试 dir";
    const fs::path cleanupRoot = temp.path / L"cleanup 测试 root";

    fs::create_directories(stagedRoot);
    fs::create_directories(targetDir);
    fs::create_directories(cleanupRoot);

    // Stage a real copy of test_update.exe as Aidiediepaste.exe (NO fake Qt6*.dll here so
    // Windows loads real Qt6 DLLs from PATH on both local runs and CI).
    std::error_code copyEc;
    fs::copy_file(selfExe, stagedRoot / L"Aidiediepaste.exe", fs::copy_options::overwrite_existing, copyEc);
    if (!expect(!copyEc, "Copying test executable into stagedRoot must succeed")) {
        return false;
    }
    writeFileText(stagedRoot / L"payload.txt", "NEW_PAYLOAD_0.8.0");
    writeFileText(stagedRoot / L"sub" / L"extra.dat", "NEW_EXTRA_0.8.0");
    writeFileText(stagedRoot / L"config" / L"settings.ini", "HOSTILE_OVERWRITE_MUST_BE_SKIPPED");

    // Populate targetDir simulating an older portable installation with user config & notes.
    writeFileText(targetDir / L"Aidiediepaste.exe", "OLD_EXE_STUB");
    writeFileText(targetDir / L"payload.txt", "OLD_PAYLOAD_0.7.0");
    writeFileText(targetDir / L"config" / L"settings.ini", "[General]\nlanguage=en\n");
    writeFileText(targetDir / L"user_notes.txt", "KEEP_USER_NOTES");
    writeFileText(cleanupRoot / L"stage_marker.tmp", "temp");

    // Spawn a real helper process that sleeps ~250 ms and exits cleanly, giving a live oldPid.
    std::wstring dummyCmd = L"\"" + selfExe.wstring() + L"\" --test-dummy-old-process 250";
    std::vector<wchar_t> mutableDummyCmd(dummyCmd.begin(), dummyCmd.end());
    mutableDummyCmd.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const BOOL spawnedOld = ::CreateProcessW(selfExe.c_str(),
                                             mutableDummyCmd.data(),
                                             nullptr,
                                             nullptr,
                                             FALSE,
                                             0,
                                             nullptr,
                                             temp.path.c_str(),
                                             &si,
                                             &pi);
    if (!expect(spawnedOld != FALSE, "Spawning dummy exiting old process must succeed")) {
        return false;
    }
    ::CloseHandle(pi.hThread);
    const std::uint32_t oldPid = static_cast<std::uint32_t>(pi.dwProcessId);

    UpdateStageResult staged{};
    staged.ok = true;
    staged.stagedRootDir = stagedRoot;
    staged.cleanupRootDir = cleanupRoot;
    staged.version = "0.8.0";

    WinUpdateService service;
    const UpdateLaunchResult launchRes = service.launchStagedUpdater(staged, targetDir, oldPid);
    ok &= expect(launchRes.ok, "WinUpdateService::launchStagedUpdater must launch staged child");

    const DWORD oldWait = ::WaitForSingleObject(pi.hProcess, 5000);
    ::CloseHandle(pi.hProcess);
    ok &= expect(oldWait == WAIT_OBJECT_0, "Dummy old process must exit cleanly");

    const fs::path relaunchMarker = targetDir / L"relaunch_marker.txt";
    bool markerFound = false;
    for (int i = 0; i < 200; ++i) {
        std::error_code exEc;
        if (fs::is_regular_file(relaunchMarker, exEc) && !exEc) {
            markerFound = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    ok &= expect(markerFound,
                 "Staged --apply-update child must wait for oldPid, replace files, and relaunch target");
    if (markerFound) {
        const std::string markerText = readFileText(relaunchMarker);
        ok &= expect(markerText.find("version=0.8.0\n") != std::string::npos,
                     "Relaunched target must receive --updated-version 0.8.0");
        ok &= expect(markerText.find("failed=\n") != std::string::npos,
                     "Relaunched target must not report --update-failed");
        ok &= expect(markerText.find("backup=") != std::string::npos &&
                         markerText.find("_update_backup_") != std::string::npos,
                     "Relaunched target must receive --backup-dir");
        ok &= expect(markerText.find("cleanup=") != std::string::npos &&
                         markerText.find("cleanup ") != std::string::npos,
                     "Relaunched target must receive --post-update-cleanup");
    }

    ok &= expect(readFileText(targetDir / L"payload.txt") == "NEW_PAYLOAD_0.8.0",
                 "Target payload.txt must be updated by --apply-update child");
    ok &= expect(readFileText(targetDir / L"sub" / L"extra.dat") == "NEW_EXTRA_0.8.0",
                 "Target sub/extra.dat must be installed by --apply-update child");
    ok &= expect(readFileText(targetDir / L"config" / L"settings.ini") == "[General]\nlanguage=en\n",
                 "Target config/settings.ini must remain untouched");
    ok &= expect(readFileText(targetDir / L"user_notes.txt") == "KEEP_USER_NOTES",
                 "Target unrelated user_notes.txt must remain untouched");

    // Verify bounded updater.log recorded both launcher and child applier milestones.
    const fs::path logPath = defaultUpdateDiagnosticsLogPath();
    ok &= expect(!logPath.empty() && fs::is_regular_file(logPath),
                 "updater.log must exist after staged launch & apply");
    if (!logPath.empty() && fs::is_regular_file(logPath)) {
        const std::string logText = readFileText(logPath);
        ok &= expect(logText.find("launch_updater_ok") != std::string::npos,
                     "updater.log must record launch_updater_ok");
        ok &= expect(logText.find("applier_entered") != std::string::npos,
                     "updater.log must record applier_entered");
        ok &= expect(logText.find("applier_swap_ok") != std::string::npos,
                     "updater.log must record applier_swap_ok");
        ok &= expect(logText.find("applier_relaunch_ok") != std::string::npos,
                     "updater.log must record applier_relaunch_ok");
    }

    // Brief settle so the relaunched target child finishes exiting cleanly before TempDir cleanup.
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    return ok;
}

bool testUpdateDialogRestartQuitAndErrorTransitions() {
    bool ok = true;

    TempDir cfgTemp(L"dialog_cfg");
    auto loc = resolveConfigLocation(cfgTemp.path, cfgTemp.path);
    AppSettings settings(std::move(loc));
    aidiediepaste::ui::LocalizationManager localization(settings);

    UpdateReleaseInfo release{};
    release.version = "0.8.0";
    release.zipAssetName = "Aidiediepaste-0.8.0-win64-portable.zip";
    release.zipSizeBytes = 1024;
    release.releaseNotesMarkdown = "## Bug Fixes\n- Fixed self-updater restart";

    MockUpdateService mockService;
    mockService.stageResultToReturn.ok = true;
    mockService.stageResultToReturn.version = "0.8.0";
    mockService.stageResultToReturn.stagedRootDir = cfgTemp.path / L"staged";
    mockService.stageResultToReturn.cleanupRootDir = cfgTemp.path / L"cleanup";

    const QString downloadText = localization.tr(TextKey::UpdateButtonDownloadAndUpdate);

    // Part A: Launch failure transitions cleanly from Restarting -> Error with visible detail,
    // and allows closing/rejecting the dialog cleanly.
    {
        auto* dlg = new aidiediepaste::ui::UpdateDialog(
            settings, localization, mockService, cfgTemp.path);
        QPointer<aidiediepaste::ui::UpdateDialog> guard(dlg);

        bool sawReadySignal = false;
        bool wasRestartingOnSignal = false;
        QEventLoop loop;
        QTimer watchdog;
        watchdog.setSingleShot(true);
        QObject::connect(&watchdog, &QTimer::timeout, &loop, &QEventLoop::quit);

        QObject::connect(dlg,
                         &aidiediepaste::ui::UpdateDialog::updateReadyToRestart,
                         dlg,
                         [&](const UpdateStageResult&) {
                             sawReadySignal = true;
                             wasRestartingOnSignal = dlg->isRestartingState();
                             dlg->showLaunchError(QStringLiteral("CreateProcessW failed: 5"));
                             loop.quit();
                         });

        dlg->showPreFetchedRelease(release);
        dlg->show();
        QCoreApplication::processEvents();

        QPushButton* downloadBtn = findVisibleButtonByText(dlg, downloadText);
        ok &= expect(downloadBtn != nullptr, "Download & Update button must be visible");
        if (downloadBtn != nullptr) {
            watchdog.start(3000);
            downloadBtn->click();
            if (!sawReadySignal) {
                loop.exec();
            }
            watchdog.stop();
        }

        ok &= expect(sawReadySignal && wasRestartingOnSignal,
                     "UpdateDialog must enter Restarting state and emit updateReadyToRestart");
        ok &= expect(!dlg->isRestartingState() && dlg->isErrorState(),
                     "showLaunchError must transition UpdateDialog out of Restarting into Error");
        ok &= expect(dlg->lastErrorDetail() == QStringLiteral("CreateProcessW failed: 5"),
                     "showLaunchError must preserve error detail");

        bool detailVisible = false;
        for (QLabel* lbl : dlg->findChildren<QLabel*>()) {
            if (lbl != nullptr && lbl->isVisibleTo(dlg) &&
                lbl->text().contains(QStringLiteral("CreateProcessW failed: 5"))) {
                detailVisible = true;
                break;
            }
        }
        ok &= expect(detailVisible, "Error detail must be visibly displayed in UiState::Error");

        static_cast<QDialog*>(dlg)->reject();
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        ok &= expect(guard.isNull(),
                     "UpdateDialog in Error state must close and destroy cleanly on reject()");
    }

    // Part B (Direct Bug 2 Regression): Calling QCoreApplication::quit() while UpdateDialog is
    // visible in UiState::Restarting MUST NOT be aborted by UpdateDialog::closeEvent/reject()!
    {
        auto* dlg = new aidiediepaste::ui::UpdateDialog(
            settings, localization, mockService, cfgTemp.path);
        QPointer<aidiediepaste::ui::UpdateDialog> guard(dlg);

        bool sawReadySignal = false;
        bool wasRestartingOnSignal = false;
        bool timedOut = false;

        QTimer watchdog;
        watchdog.setSingleShot(true);
        QObject::connect(&watchdog, &QTimer::timeout, qApp, [&]() {
            timedOut = true;
            QCoreApplication::exit(99);
        });

        QObject::connect(dlg,
                         &aidiediepaste::ui::UpdateDialog::updateReadyToRestart,
                         qApp,
                         [&](const UpdateStageResult&) {
                             sawReadySignal = true;
                             wasRestartingOnSignal = dlg->isRestartingState();
                             QCoreApplication::quit();
                         });

        dlg->showPreFetchedRelease(release);
        dlg->show();
        QCoreApplication::processEvents();

        QPushButton* downloadBtn = findVisibleButtonByText(dlg, downloadText);
        ok &= expect(downloadBtn != nullptr, "Download & Update button must be visible (Part B)");
        if (downloadBtn != nullptr) {
            watchdog.start(3000);
            QTimer::singleShot(0, downloadBtn, &QPushButton::click);
            const int exitCode = QApplication::exec();
            watchdog.stop();
            ok &= expect(!timedOut && exitCode == 0,
                         "QCoreApplication::quit() MUST exit cleanly while UpdateDialog is Restarting");
        }

        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        ok &= expect(sawReadySignal && wasRestartingOnSignal,
                     "Part B must exercise Restarting -> QCoreApplication::quit()");
        ok &= expect(guard.isNull(),
                     "UpdateDialog must close and destroy cleanly on QCoreApplication::quit()");
    }

    // Part C: Explicit prepareForUpdateRestart path (allowCloseForRestart + close + quit).
    {
        auto* dlg = new aidiediepaste::ui::UpdateDialog(
            settings, localization, mockService, cfgTemp.path);
        QPointer<aidiediepaste::ui::UpdateDialog> guard(dlg);

        bool timedOut = false;
        QTimer watchdog;
        watchdog.setSingleShot(true);
        QObject::connect(&watchdog, &QTimer::timeout, qApp, [&]() {
            timedOut = true;
            QCoreApplication::exit(99);
        });

        QObject::connect(dlg,
                         &aidiediepaste::ui::UpdateDialog::updateReadyToRestart,
                         qApp,
                         [&](const UpdateStageResult&) {
                             dlg->allowCloseForRestart();
                             dlg->close();
                             QCoreApplication::quit();
                         });

        dlg->showPreFetchedRelease(release);
        dlg->show();
        QCoreApplication::processEvents();

        QPushButton* downloadBtn = findVisibleButtonByText(dlg, downloadText);
        ok &= expect(downloadBtn != nullptr, "Download & Update button must be visible (Part C)");
        if (downloadBtn != nullptr) {
            watchdog.start(3000);
            QTimer::singleShot(0, downloadBtn, &QPushButton::click);
            const int exitCode = QApplication::exec();
            watchdog.stop();
            ok &= expect(!timedOut && exitCode == 0,
                         "allowCloseForRestart() + close() + quit() must exit cleanly");
        }

        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        ok &= expect(guard.isNull(),
                     "UpdateDialog must destroy cleanly on allowCloseForRestart() + close()");
    }

    (void)QThreadPool::globalInstance()->waitForDone(2000);
    return ok;
}

} // namespace

int main(int argc, char* argv[]) {
    // Helper mode 1: Simulate an exiting old Aidiediepaste.exe process with a live PID.
    if (argc >= 3 && std::string(argv[1]) == "--test-dummy-old-process") {
        const int sleepMs = std::max(0, std::atoi(argv[2]));
        std::this_thread::sleep_for(std::chrono::milliseconds(sleepMs));
        return 0;
    }

    // Helper mode 2: Run the REAL pre-GUI Win32 --apply-update CLI handler before QApplication.
    if (const auto cliExit = tryRunApplyUpdateCliMode(); cliExit.has_value()) {
        return *cliExit;
    }

    // Helper mode 3: Handle post-update relaunch flags and emit atomic marker file for E2E test.
    const PostUpdateLaunchInfo postInfo = parsePostUpdateCliFlags();
    if (!postInfo.updatedVersion.empty() || !postInfo.updateFailedReason.empty()) {
        const fs::path selfDir = currentExecutablePath().parent_path();
        if (!selfDir.empty()) {
            const fs::path tmpMarker = selfDir / L"relaunch_marker.txt.tmp";
            const fs::path finalMarker = selfDir / L"relaunch_marker.txt";
            std::ostringstream ss;
            ss << "version=" << postInfo.updatedVersion << '\n'
               << "failed=" << postInfo.updateFailedReason << '\n'
               << "cleanup=" << wideToUtf8Local(postInfo.cleanupRoot.wstring()) << '\n'
               << "backup=" << wideToUtf8Local(postInfo.backupDir.wstring()) << '\n';
            writeFileText(tmpMarker, ss.str());
            ::MoveFileExW(tmpMarker.c_str(), finalMarker.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
        return 0;
    }

    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);

    bool ok = true;
    ok &= testSemVerParsingAndComparison();
    ok &= testGitHubReleaseJsonParsing();
    ok &= testSha256SumsParsing();
    ok &= testUrlAllowlistAndZipSlip();
    ok &= testBcryptSha256AndMinizExtraction();
    ok &= testPortableDirectorySwapAndRollback();
    ok &= testStagedLauncherAndCliApplyEndToEnd();
    ok &= testUpdateDialogRestartQuitAndErrorTransitions();

    if (!ok) {
        return EXIT_FAILURE;
    }

    std::cout << "All update domain, BCrypt SHA-256, miniz extraction, UpdateDialog quit/error, "
                 "and end-to-end self-updater CLI tests passed.\n";
    return EXIT_SUCCESS;
}
