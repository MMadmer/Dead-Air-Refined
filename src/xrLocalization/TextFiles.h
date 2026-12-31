// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The files of the texts: which there are in the folder of a language, in what order they are laid over each other and what
// they say, whatever encoding each of them is in.
#pragma once

#include "Languages.h"
#include "StringTable.h"

#include "xrCore/LocatorAPI_defs.h"

namespace Localization
{
struct TextFile
{
    xr_string name;         // in the folder
    u16 layer{};            // of the module that serves it; 0 for the game's
    STRING_TABLE_MAP texts; // by id, with the marks of keys in them
};

// Every *.xml of the folder.
FS_FileSet text_files(std::string_view folder);
// The engine's own strings are defaults: every file of the game stands over them.
bool is_engine_file(const FS_File& file);

// The files with a later one over an earlier one, the texts converted to `page`. Of a language that only stands in for
// another (`stands_in`) a file that cannot be read is passed by, and so is a text the page has no letters for.
xr_vector<TextFile> read_texts(const Language& of, CodePage page, bool stands_in);
} // namespace Localization
