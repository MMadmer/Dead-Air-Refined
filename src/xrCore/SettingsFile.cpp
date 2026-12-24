// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SettingsFile.h"
#include "DiskFiles.h"
#include "LocatorAPI.h"

#include <filesystem>
#include <string_view>

namespace SettingsFile
{
namespace
{
constexpr pcstr kFirstLine = "; the settings of the game, written by the game: the first line";
constexpr pcstr kLastLine = "; the settings of the game, written by the game: the last line";

xr_string before(pcstr path) { return xr_string(path) + ".bak"; }
xr_string written(pcstr path) { return xr_string(path) + ".new"; }

// (The file system remembers the name of a file that somebody has deleted since.)
IReader* file_there(pcstr path) { return FS.exist(path, FSType::External) ? FS.r_open(path) : nullptr; }
} // namespace

void begin(IWriter& text) { text.w_string(kFirstLine); }
void end(IWriter& text) { text.w_string(kLastLine); }

bool whole(const IReader& file)
{
    const std::string_view text(static_cast<pcstr>(file.begin()), file.length());
    // A file that lost its bytes to a power cut keeps its size and is full of zeroes.
    if (text.find_first_not_of(std::string_view("\0 \t\r\n", 5)) == std::string_view::npos)
        return false;
    return !text.starts_with(kFirstLine) || text.contains(kLastLine);
}

bool save(pcstr path, const CMemoryWriter& text)
{
    bool good = false;
    if (IReader* now = file_there(path))
    {
        const bool same = now->length() == text.size() && !memcmp(now->begin(), text.pointer(), text.size());
        good = whole(*now);
        FS.r_close(now);
        if (same)
            return true;
    }

    // The file of before gives its name away and is not copied: its bytes are on the disk, those of a copy would not be yet.
    // Between the two names there is no file, and what lies beside it tells open() that nobody deleted it.
    const xr_string next = written(path);
    if (good && FS.replace_file(next.c_str(), text.pointer(), text.size(), false))
    {
        std::error_code error;
        std::filesystem::permissions(Platform::native_path(DiskName(path)), std::filesystem::perms::owner_write, std::filesystem::perm_options::add, error);
        if (FS.file_rename(path, before(path).c_str()))
            FS.file_rename(next.c_str(), path);
    }
    // Where there was nothing to keep, or another program lets nobody rename the file. What is there already stays untouched.
    if (!FS.replace_file(path, text.pointer(), text.size(), false))
        return false;
    FS.file_delete(next.c_str());
    Platform::flush_behind(DiskName(path));
    return true;
}

IReader* open(pcstr path)
{
    IReader* file = file_there(path);
    if (file && whole(*file))
        return file;
    if (!file && !FS.exist(written(path).c_str(), FSType::External))
        return nullptr;
    for (const xr_string& other : {written(path), before(path)})
    {
        IReader* copy = file_there(other.c_str());
        if (!copy)
            continue;
        if (whole(*copy))
        {
            Msg("! '%s' is %s: '%s' is taken", path, file ? "cut" : "not there", other.c_str());
            FS.r_close(file);
            return copy;
        }
        FS.r_close(copy);
    }
    return file;
}
} // namespace SettingsFile
