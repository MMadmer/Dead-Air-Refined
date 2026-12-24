// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SettingsFile.h"
#include "DiskFiles.h"
#include "LocatorAPI.h"
#include "XMS/xms_core.h"

#include <filesystem>
#include <string_view>

namespace SettingsFile
{
namespace
{
constexpr pcstr kFirstLine = "; the settings of the game, written by the game: the first line";
constexpr pcstr kLastLine = "; the settings of the game, written by the game: the last line";

xr_string before(pcstr path) { return xr_string(path) + ".bak"; }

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
    if (IReader* now = file_there(path))
    {
        const bool same = now->length() == text.size() && !memcmp(now->begin(), text.pointer(), text.size());
        const bool good = whole(*now);
        FS.r_close(now);
        if (same)
            return true;
        if (good && !XMS::LayerOfPath(path))
        {
            std::error_code error;
            std::filesystem::permissions(Platform::native_path(DiskName(path)), std::filesystem::perms::owner_write, std::filesystem::perm_options::add, error);
            error = Platform::rename(DiskName(path), before(path).c_str(), true);
            if (error)
                Msg("! '%s' of before is not kept: %s", path, error.message().c_str());
        }
    }
    if (!FS.replace_file(path, text.pointer(), text.size(), false))
        return false;
    Platform::flush_behind(DiskName(path));
    return true;
}

IReader* open(pcstr path)
{
    IReader* file = file_there(path);
    if (file && whole(*file))
        return file;
    if (IReader* copy = file_there(before(path).c_str()))
    {
        if (whole(*copy))
        {
            Msg("! '%s' is %s: the settings of before it are taken", path, file ? "cut" : "not there");
            FS.r_close(file);
            return copy;
        }
        FS.r_close(copy);
    }
    return file;
}
} // namespace SettingsFile
