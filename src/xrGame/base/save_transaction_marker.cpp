// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "base/save_transaction_marker.h"

#include "base/save_bytes.h"
#include "xrCore/DiskFiles.h"

namespace SaveTransactionMarker
{
namespace
{
constexpr u32 magic = 0x314E5854;
constexpr u32 version = 1;
constexpr u32 supportedFlags = customDataExpected | previousMainPresent |
    previousCustomPresent | previousSidecarPresent | legacyCustomCapture | filesMoved;
constexpr size_t markerSize = 4 * sizeof(u32) + sizeof(u64);
constexpr size_t checksumOffset = 3 * sizeof(u32) + sizeof(u64);

ReadResult parse(std::span<const u8> contents, State& state)
{
    state = {};
    SaveBytes::Reader reader(contents);
    u32 storedMagic = 0;
    u32 storedVersion = 0;
    u32 storedChecksum = 0;
    State stored;
    reader.read(storedMagic, storedVersion, stored.saveId, stored.flags, storedChecksum);
    if (!reader.good() || !reader.finished() || storedMagic != magic || storedVersion != version || !stored.saveId ||
        (stored.flags & ~supportedFlags) ||
        crc32(contents.data(), static_cast<u32>(checksumOffset)) != storedChecksum)
        return ReadResult::Invalid;
    state = stored;
    return ReadResult::Valid;
}
}

void build(const State& state, xr_vector<u8>& result)
{
    result.clear();
    result.reserve(markerSize);
    SaveBytes::Writer writer(result);
    writer.write(magic);
    writer.write(version);
    writer.write(state.saveId);
    writer.write(state.flags & supportedFlags);
    writer.write(crc32(result.data(), static_cast<u32>(checksumOffset)));
}

ReadResult read(pcstr path, State& state)
{
    state = {};
    xr_vector<u8> contents;
    switch (ReadDiskFile(path, contents, markerSize))
    {
    case DiskRead::Done: return parse(contents, state);
    case DiskRead::TooLarge: return ReadResult::Invalid;
    case DiskRead::Missing: break;
    }
    // (A file that is there and cannot be opened is said to be missing.)
    return Platform::file_info(path) ? ReadResult::Error : ReadResult::Missing;
}
}
