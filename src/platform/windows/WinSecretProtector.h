#pragma once

#include "platform/ISecretProtector.h"

namespace aidiediepaste::platform {

// Native Windows DPAPI (CryptProtectData / CryptUnprotectData, current-user scope)
// secret protector using Windows System32 crypt32.dll (zero new bundled DLLs).
class WinSecretProtector final : public ISecretProtector {
public:
    WinSecretProtector() = default;
    ~WinSecretProtector() override = default;

    [[nodiscard]] std::string protectSecret(std::string_view plaintextUtf8) const override;
    [[nodiscard]] std::string unprotectSecret(std::string_view protectedBlob) const override;
};

} // namespace aidiediepaste::platform
