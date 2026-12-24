// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The making of a patch between two builds of a program: the other side of xrContentSync/ImagePatch.h.

#include "xrContentSync/ImagePatch.h"

namespace ImageDiff
{
// False when the files are no two builds of a program, or when the patch does not build the new file.
bool Make(ImagePatch::Bytes before, ImagePatch::Bytes after, ImagePatch::Streams& streams, std::string& error);
} // namespace ImageDiff
