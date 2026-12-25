// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <cstdio>
#include <filesystem>

// What this module asks of the system's files beside the standard library.
namespace NetFiles
{
// Opens a file to be read from its beginning to its end, where the system can with nobody writing to it meanwhile. Null: it
// does not open.
[[nodiscard]] std::FILE* OpenToRead(const std::filesystem::path& path);
} // namespace NetFiles
