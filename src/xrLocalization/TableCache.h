// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The table of the strings as a file, so that a start does not read the texts again: the texts of the language with those
// of the others in the places of what it lacks, and the ids two modules define.
#pragma once

#include "Languages.h"
#include "StringTable.h"

namespace Localization::TableCache
{
// Of all the texts come from: the files of every language that is asked, their pages, `page` they are converted to, and the
// modules with their order.
u32 signature_of(const xr_vector<Language>& asked, CodePage page);
bool load(pcstr path, u32 signature, STRING_TABLE_MAP& strings, STRING_TABLE_CLASHES& clashes);
void save(pcstr path, u32 signature, const STRING_TABLE_MAP& strings, const STRING_TABLE_CLASHES& clashes);
} // namespace Localization::TableCache
