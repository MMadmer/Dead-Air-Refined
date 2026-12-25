// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrNet/Platform/Files.h"

#include <share.h>

std::FILE* NetFiles::OpenToRead(const std::filesystem::path& path) { return _wfsopen(path.c_str(), L"rbS", _SH_DENYWR); }
