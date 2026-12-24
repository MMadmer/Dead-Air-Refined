// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

namespace BugReportConfig
{
// The server as this build knows it; the services document of the mod's repository (RemoteConfig, report_host
// and report_path) overrides both, so a server that moves keeps its reports coming.
inline constexpr char Host[] = "dead-air-refined-madmer.mia0.amvera.tech";
inline constexpr char SubmitPath[] = "/api/v1/reports";
inline constexpr u32 TitleMaximum = 200;
inline constexpr u32 DescriptionMaximum = 10000;

// The token's place is outside the repository's files (.gitignore), beside the window that sends the reports.
#if __has_include("xrGame/ui/BugReportSecrets.local.h")
#include "xrGame/ui/BugReportSecrets.local.h"
#else
inline xr_string UploadToken() { return {}; }
#endif
}
