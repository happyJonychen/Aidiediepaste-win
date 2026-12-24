#include "platform/windows/WinSecretProtector.h"

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include <windows.h>
#include <wincrypt.h>
#include <dpapi.h>

namespace aidiediepaste::platform {
namespace {

constexpr std::string_view kAppDpapiEntropy = "Aidiediepaste.DPAPI.v1";

std::string_view trimAsciiWhitespace(std::string_view sv) noexcept {
    while (!sv.empty() && static_cast<unsigned char>(sv.front()) <= 0x20U) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && static_cast<unsigned char>(sv.back()) <= 0x20U) {
        sv.remove_suffix(1);
    }
    return sv;
}

DATA_BLOB makeEntropyBlob() noexcept {
    DATA_BLOB blob{};
    blob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(kAppDpapiEntropy.data()));
    blob.cbData = static_cast<DWORD>(kAppDpapiEntropy.size());
    return blob;
}

} // namespace

std::string WinSecretProtector::protectSecret(std::string_view plaintextUtf8) const {
    if (plaintextUtf8.empty() ||
        plaintextUtf8.size() > static_cast<std::size_t>((std::numeric_limits<DWORD>::max)())) {
        return {};
    }

    DATA_BLOB inBlob{};
    inBlob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(plaintextUtf8.data()));
    inBlob.cbData = static_cast<DWORD>(plaintextUtf8.size());

    DATA_BLOB entropyBlob = makeEntropyBlob();
    DATA_BLOB outBlob{};
    if (!::CryptProtectData(&inBlob,
                            L"Aidiediepaste Secret",
                            &entropyBlob,
                            nullptr,
                            nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN,
                            &outBlob)) {
        return {};
    }

    struct LocalBlobGuard {
        DATA_BLOB* blob = nullptr;
        ~LocalBlobGuard() {
            if (blob != nullptr && blob->pbData != nullptr) {
                ::LocalFree(blob->pbData);
                blob->pbData = nullptr;
                blob->cbData = 0;
            }
        }
    } outGuard{&outBlob};

    DWORD base64Len = 0;
    if (!::CryptBinaryToStringA(outBlob.pbData,
                                outBlob.cbData,
                                CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
                                nullptr,
                                &base64Len) ||
        base64Len == 0) {
        return {};
    }

    std::string base64(static_cast<std::size_t>(base64Len), '\0');
    if (!::CryptBinaryToStringA(outBlob.pbData,
                                outBlob.cbData,
                                CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
                                base64.data(),
                                &base64Len)) {
        return {};
    }

    while (!base64.empty() && base64.back() == '\0') {
        base64.pop_back();
    }

    std::string result;
    result.reserve(kDpapiBlobPrefix.size() + base64.size());
    result.append(kDpapiBlobPrefix);
    result.append(base64);
    return result;
}

std::string WinSecretProtector::unprotectSecret(std::string_view protectedBlob) const {
    const std::string_view trimmed = trimAsciiWhitespace(protectedBlob);
    if (trimmed.size() <= kDpapiBlobPrefix.size() ||
        trimmed.substr(0, kDpapiBlobPrefix.size()) != kDpapiBlobPrefix) {
        return {};
    }

    const std::string_view base64 = trimmed.substr(kDpapiBlobPrefix.size());
    if (base64.empty() ||
        base64.size() > static_cast<std::size_t>((std::numeric_limits<DWORD>::max)())) {
        return {};
    }

    DWORD decodedLen = 0;
    if (!::CryptStringToBinaryA(base64.data(),
                                static_cast<DWORD>(base64.size()),
                                CRYPT_STRING_BASE64,
                                nullptr,
                                &decodedLen,
                                nullptr,
                                nullptr) ||
        decodedLen == 0) {
        return {};
    }

    std::vector<BYTE> encryptedBytes(static_cast<std::size_t>(decodedLen));
    if (!::CryptStringToBinaryA(base64.data(),
                                static_cast<DWORD>(base64.size()),
                                CRYPT_STRING_BASE64,
                                encryptedBytes.data(),
                                &decodedLen,
                                nullptr,
                                nullptr)) {
        return {};
    }

    DATA_BLOB inBlob{};
    inBlob.pbData = encryptedBytes.data();
    inBlob.cbData = decodedLen;

    DATA_BLOB entropyBlob = makeEntropyBlob();
    DATA_BLOB outBlob{};
    if (!::CryptUnprotectData(&inBlob,
                              nullptr,
                              &entropyBlob,
                              nullptr,
                              nullptr,
                              CRYPTPROTECT_UI_FORBIDDEN,
                              &outBlob)) {
        return {};
    }

    struct SensitiveLocalBlobGuard {
        DATA_BLOB* blob = nullptr;
        ~SensitiveLocalBlobGuard() {
            if (blob != nullptr && blob->pbData != nullptr) {
                if (blob->cbData > 0) {
                    ::SecureZeroMemory(blob->pbData, blob->cbData);
                }
                ::LocalFree(blob->pbData);
                blob->pbData = nullptr;
                blob->cbData = 0;
            }
        }
    } outGuard{&outBlob};

    if (outBlob.pbData == nullptr || outBlob.cbData == 0) {
        return {};
    }

    return std::string(reinterpret_cast<const char*>(outBlob.pbData),
                       static_cast<std::size_t>(outBlob.cbData));
}

} // namespace aidiediepaste::platform
