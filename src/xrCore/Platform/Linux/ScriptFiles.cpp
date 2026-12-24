// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The files that io, os and loadfile of the scripts open: LuaJIT is compiled with these in place of the C library's
// (Externals/LuaJIT-proj/script_files.h). A script names a file as Windows does, in any letter case and in the game's text page.
#include "stdafx.h"
#include "xrCore/DiskFiles.h"
#include "Names.h"

#include "../Externals/LuaJIT-proj/script_files.h"

#include <cerrno>
#include <string>

#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
std::string on_disk(const char* const path) { return Platform::name_on_disk(pcstr(DiskName(path))); }

// A text file of Windows is read without the returns before its line ends.
std::FILE* without_returns(std::FILE* const file)
{
    std::string text;
    char part[16384];
    while (const size_t size = std::fread(part, 1, sizeof(part), file))
        text.append(part, size);
    size_t kept = 0;
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] != '\r' || i + 1 == text.size() || text[i + 1] != '\n')
            text[kept++] = text[i];
    }
    std::rewind(file);
    if (kept == text.size())
        return file;
    const int memory = memfd_create("script text", MFD_CLOEXEC);
    std::FILE* const plain = memory < 0 ? nullptr : fdopen(memory, "w+");
    if (!plain)
    {
        if (memory >= 0)
            close(memory);
        return file;
    }
    std::fwrite(text.data(), 1, kept, plain);
    std::rewind(plain);
    std::fclose(file);
    return plain;
}
} // namespace

std::FILE* script_fopen(const char* const path, const char* const mode)
{
    std::FILE* const file = Platform::open_file(DiskName(path), mode);
    return file && !xr_strcmp(mode, "r") ? without_returns(file) : file;
}

int script_remove(const char* const path) { return unlink(on_disk(path).c_str()); }

int script_rename(const char* const from, const char* const to)
{
    const std::string name = on_disk(to);
    struct stat info;
    if (!lstat(name.c_str(), &info))
    {
        errno = EEXIST; // (a file there is replaced by no script)
        return -1;
    }
    return ::rename(on_disk(from).c_str(), name.c_str());
}
