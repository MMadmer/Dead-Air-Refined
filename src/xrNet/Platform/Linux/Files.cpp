// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrNet/Platform/Files.h"

std::FILE* NetFiles::OpenToRead(const std::filesystem::path& path) { return std::fopen(path.c_str(), "rb"); }
