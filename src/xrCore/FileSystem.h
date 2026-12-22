// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The drive and the folder of `path`, as _splitpath finds them. _splitpath itself gives both
// empty once the folder is longer than _MAX_DIR (256) - every path below a deep fs root -, so the
// call that takes the buffers' sizes is made instead: a folder as long as a string_path holds.
inline void xr_split_folder(pcstr path, string_path& drive, string_path& folder)
{
    if (_splitpath_s(path, drive, sizeof drive, folder, sizeof folder, nullptr, 0, nullptr, 0))
        drive[0] = folder[0] = 0;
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
