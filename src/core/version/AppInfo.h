#pragma once

#include "AppVersionGenerated.h"

#include <string_view>

namespace aidiediepaste::core {

inline constexpr std::string_view kAppName = "Aidiediepaste";
inline constexpr std::string_view kAppVersion = AIDIEDIEPASTE_VERSION_STRING;
inline constexpr std::string_view kAppLicense = "Apache-2.0";
inline constexpr std::string_view kQtCorrespondingSourceUrl =
    "https://download.qt.io/official_releases/qt/6.12/6.12.1/";
inline constexpr std::string_view kGitHubReleasesLatestApiUrl =
    "https://api.github.com/repos/happyJonychen/Aidiediepaste-win/releases/latest";
inline constexpr std::string_view kGitHubReleasesPageUrl =
    "https://github.com/happyJonychen/Aidiediepaste-win/releases";

} // namespace aidiediepaste::core
