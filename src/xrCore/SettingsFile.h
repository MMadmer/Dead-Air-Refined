// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/FS.h"

// The text file of the player's settings, kept through any ending of the game: the file before the last one stays as
// <name>.bak until the next is written. The text has a comment for its first line and one for its last: a file with the
// first and without the last was cut. A file without the first, of an older game or written by hand, is taken as it is.
namespace SettingsFile
{
void begin(IWriter& text);
void end(IWriter& text);

// Whether the text is there from its first line to its last.
[[nodiscard]] bool whole(const IReader& file);

// The calling thread does not wait for the disk. False when the file could not be written, with the reason in the log.
bool save(pcstr path, const CMemoryWriter& text);

// The file, or the one before it when the file is not there or not whole. Closed with FS.r_close().
[[nodiscard]] IReader* open(pcstr path);
} // namespace SettingsFile
