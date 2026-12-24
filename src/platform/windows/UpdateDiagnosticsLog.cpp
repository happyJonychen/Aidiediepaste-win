#include "platform/windows/UpdateDiagnosticsLog.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <system_error>

#include <windows.h>

namespace aidiediepaste::platform {
namespace {

constexpr std::uintmax_t kMaxUpdateLogBytes = 256U * 1024U;

std::string sanitizeSingleLine(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        if (ch == '\r' || ch == '\n') {
            out.push_back(' ');
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

std::string formatDiagnosticLine(std::string_view message) {
    SYSTEMTIME st{};
    ::GetLocalTime(&st);
    const DWORD pid = ::GetCurrentProcessId();

    char prefix[64]{};
    const int n = std::snprintf(prefix,
                                sizeof(prefix),
                                "[%04u-%02u-%02u %02u:%02u:%02u.%03u] [pid=%lu] ",
                                static_cast<unsigned>(st.wYear),
                                static_cast<unsigned>(st.wMonth),
                                static_cast<unsigned>(st.wDay),
                                static_cast<unsigned>(st.wHour),
                                static_cast<unsigned>(st.wMinute),
                                static_cast<unsigned>(st.wSecond),
                                static_cast<unsigned>(st.wMilliseconds),
                                static_cast<unsigned long>(pid));

    std::string line;
    if (n > 0) {
        line.append(prefix, static_cast<std::size_t>(n));
    }
    line += sanitizeSingleLine(message);
    line.push_back('\n');
    return line;
}

void writeLogLine(std::string_view message, bool truncateFirst) noexcept {
    try {
        const std::filesystem::path logPath = defaultUpdateDiagnosticsLogPath();
        if (logPath.empty()) {
            return;
        }

        std::error_code ec;
        std::filesystem::create_directories(logPath.parent_path(), ec);
        if (ec) {
            return;
        }

        if (!truncateFirst) {
            const auto existingSize = std::filesystem::file_size(logPath, ec);
            if (!ec && existingSize >= kMaxUpdateLogBytes) {
                return;
            }
        }

        const std::ios::openmode mode = std::ios::binary |
                                        (truncateFirst ? std::ios::trunc : std::ios::app);
        std::ofstream out(logPath, mode);
        if (!out.is_open()) {
            return;
        }

        const std::string line = formatDiagnosticLine(message);
        out.write(line.data(), static_cast<std::streamsize>(line.size()));
        out.flush();
    } catch (...) {
        // Best-effort diagnostics only; never throw or interfere with update execution.
    }
}

} // namespace

std::filesystem::path defaultUpdateDiagnosticsLogPath() {
    std::error_code ec;
    const auto base = std::filesystem::temp_directory_path(ec);
    if (ec || base.empty()) {
        return {};
    }
    return (base / L"Aidiediepaste" / L"update" / L"updater.log").make_preferred();
}

void resetUpdateDiagnosticsLog(std::string_view message) noexcept {
    writeLogLine(message, true);
}

void appendUpdateDiagnosticsLog(std::string_view message) noexcept {
    writeLogLine(message, false);
}

} // namespace aidiediepaste::platform
