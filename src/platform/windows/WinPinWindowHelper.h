#pragma once

#include "platform/IPinWindowHelper.h"

namespace aidiediepaste::platform {

class WinPinWindowHelper final : public IPinWindowHelper {
public:
    WinPinWindowHelper() = default;
    ~WinPinWindowHelper() override = default;

    void applyPinWindowStyles(std::uintptr_t nativeWinId) override;
};

} // namespace aidiediepaste::platform
