#include "platform/windows/SingleInstanceGuard.h"

#include <string>
#include <utility>

#include <windows.h>

namespace aidiediepaste::platform {

SingleInstanceGuard::SingleInstanceGuard(std::wstring_view mutexName) {
    const std::wstring name(mutexName);
    HANDLE mutex = ::CreateMutexW(nullptr, FALSE, name.c_str());
    if (mutex != nullptr) {
        const DWORD lastError = ::GetLastError();
        if (lastError == ERROR_ALREADY_EXISTS) {
            ::CloseHandle(mutex);
            isPrimary_ = false;
        } else {
            handle_ = mutex;
            isPrimary_ = true;
        }
    }
}

SingleInstanceGuard::~SingleInstanceGuard() {
    release();
}

SingleInstanceGuard::SingleInstanceGuard(SingleInstanceGuard&& other) noexcept
    : handle_(std::exchange(other.handle_, nullptr)),
      isPrimary_(std::exchange(other.isPrimary_, false)) {}

SingleInstanceGuard& SingleInstanceGuard::operator=(SingleInstanceGuard&& other) noexcept {
    if (this != &other) {
        release();
        handle_ = std::exchange(other.handle_, nullptr);
        isPrimary_ = std::exchange(other.isPrimary_, false);
    }
    return *this;
}

void SingleInstanceGuard::release() noexcept {
    if (handle_ != nullptr) {
        ::CloseHandle(static_cast<HANDLE>(handle_));
        handle_ = nullptr;
    }
    isPrimary_ = false;
}

} // namespace aidiediepaste::platform
