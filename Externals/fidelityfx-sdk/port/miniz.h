// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the sources take of miniz, out of zlib.
#pragma once

#include <zlib.h>

using mz_uint8 = Bytef;
using mz_ulong = uLongf;
constexpr int MZ_OK = Z_OK;

inline int mz_uncompress(mz_uint8* target, mz_ulong* targetSize, const mz_uint8* source, const mz_ulong sourceSize)
{
    return uncompress(target, targetSize, source, sourceSize);
}
