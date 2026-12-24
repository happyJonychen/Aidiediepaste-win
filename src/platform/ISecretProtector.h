#pragma once

#include <string>
#include <string_view>

namespace aidiediepaste::platform {

inline constexpr std::string_view kDpapiBlobPrefix = "dpapi:v1:";

// Abstract OS secret protector (zero <windows.h> exposed).
// Implementations encrypt UTF-8 secrets scoped to the current OS user so portable
// config files never store API keys or secrets in plaintext.
class ISecretProtector {
public:
    virtual ~ISecretProtector() = default;

    // Encrypts UTF-8 plaintext into a portable ASCII blob prefixed with "dpapi:v1:".
    // Returns empty string when plaintextUtf8 is empty or protection fails.
    [[nodiscard]] virtual std::string protectSecret(std::string_view plaintextUtf8) const = 0;

    // Decrypts a protected blob previously produced by protectSecret().
    // Returns empty string gracefully if the blob is empty, malformed, tampered,
    // or belongs to another user/machine.
    [[nodiscard]] virtual std::string unprotectSecret(std::string_view protectedBlob) const = 0;
};

} // namespace aidiediepaste::platform
