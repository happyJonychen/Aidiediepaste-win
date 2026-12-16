#pragma once

#include <string_view>

namespace aidiediepaste::platform {

// RAII Win32 named mutex guard ensuring a single running tray instance per user session.
class SingleInstanceGuard {
public:
    explicit SingleInstanceGuard(std::wstring_view mutexName);
    ~SingleInstanceGuard();

    SingleInstanceGuard(const SingleInstanceGuard&) = delete;
    SingleInstanceGuard& operator=(const SingleInstanceGuard&) = delete;
    SingleInstanceGuard(SingleInstanceGuard&& other) noexcept;
    SingleInstanceGuard& operator=(SingleInstanceGuard&& other) noexcept;

    [[nodiscard]] bool isPrimaryInstance() const noexcept { return isPrimary_; }

private:
    void release() noexcept;

    void* handle_ = nullptr;
    bool isPrimary_ = false;
};

} // namespace aidiediepaste::platform
