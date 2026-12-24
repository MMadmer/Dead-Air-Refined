// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// How a line is cut into items and a path into its parts, as the released engine cut them: configs and scripts depend on every
// corner of it.

#include "xrCore/xrCore.h"
#include "xrCore/FileSystem.h"

#include "check.h"

#include <format>

// The lists of the configs, the masks of the file lists, the parts of a path.
TEST(strings, items_and_paths_are_cut_as_released)
{
    std::string text;
    for (const char* list : {"", "one", "one,two", " one , two ,, three ", ",lead", "tail,", "a b, c d"})
    {
        const int count = _GetItemCount(list);
        text += std::format("[{}] {}:", list, count);
        for (int i = 0; i < count; ++i)
        {
            string256 item;
            text += std::format(" <{}>", _GetItem(list, i, item));
        }
        xr_vector<xr_string> all;
        _SequenceToList(all, list);
        for (const xr_string& item : all)
            text += std::format(" ({})", item);
        text += "\n";
    }
    for (const char* mask : {"*", "*.ltx", "a*", "?.ltx", "*a*b*", "", "a.ltx"})
    {
        for (const char* name : {"a.ltx", "ab.ltx", "a.script", "", "b"})
            text += PatternMatch(name, mask) ? '1' : '0';
        text += std::format(" {}\n", mask);
    }
    for (const char* path : {"c:\\a\\b.c\\name.ext", "name", "folder\\", "a\\b", "\\\\server\\share\\x.y", "a.b.c", ""})
    {
        string_path drive, folder;
        xr_split_folder(path, drive, folder);
        text += std::format("{}| {}| {}| {}| {}\n", path, drive, folder, xr_path_folder(path), xr_path_with_extension(path, ".new"));
    }
    string256 mixed = "ABC xyz \xC0\xDF\xE0\xFF 09_/\\";
    xr_strlwr(mixed);
    for (const char* c = mixed; *c; ++c)
        text += std::format("{:02x}", u8(*c));
    text += "\n";
    tests::golden("strings/items.txt", text);
}
