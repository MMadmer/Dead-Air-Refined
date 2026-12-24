// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The drive (`c:`, or nothing) and the folder of `path` with its last separator. Both are empty when a string_path does not
// hold the folder.
inline void xr_split_folder(pcstr path, string_path& drive, string_path& folder)
{
    const std::string_view whole = path;
    const size_t start = whole.size() > 1 && whole[1] == ':' ? 2 : 0, last = whole.find_last_of("\\/");
    const size_t length = last == std::string_view::npos ? 0 : last + 1 - start;
    const bool fits = length < sizeof(folder);
    drive[fits ? whole.copy(drive, start) : 0] = 0;
    folder[fits ? whole.copy(folder, length, start) : 0] = 0;
}

// The folder of a path with its last separator.
inline xr_string xr_path_folder(pcstr path)
{
    string_path drive, folder;
    xr_split_folder(path, drive, folder);
    return xr_string(drive) + folder;
}

// The path with `extension` (its dot included, or empty) in place of its own.
inline xr_string xr_path_with_extension(pcstr path, pcstr extension)
{
    pcstr own = strext(path);
    return (own ? xr_string(path, own) : xr_string(path)) + extension;
}
