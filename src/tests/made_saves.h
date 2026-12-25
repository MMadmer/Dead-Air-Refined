// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The files of a save, of a world made here (made_world.h).
#pragma once

#include "check.h"
#include "made_world.h"

#include "xrGame/base/save_extension_chunk_ids.h"
#include "xrGame/base/save_extension_container.h"
#include "xrGame/alife/saved_world.h"

#include <span>

namespace tests
{
inline xr_vector<u8> pack_world(const std::span<const u8> world)
{
    const SavedWorld::File file = SavedWorld::pack(world);
    CHECK(SavedWorld::holds(file, world));
    const std::span<const u8> bytes = file;
    return {bytes.begin(), bytes.end()};
}

// The third file of a save, which belongs to the other two.
inline xr_vector<u8> make_extension(const u64 id, const std::span<const u8> world, const xr_vector<u8>* const scripts,
    const SaveExtensionContainer::ChunkList& chunks)
{
    SavedWorld::Packed packed;
    CHECK(SavedWorld::open(world, packed));
    SaveExtensionContainer::Binding binding;
    binding.saveId = id;
    binding.sourceSize = u32(packed.size);
    binding.compressedSize = u32(packed.stream.size());
    binding.scop = SaveExtensionContainer::make_signature(world);
    if (scripts)
        binding.scoc = SaveExtensionContainer::make_signature(*scripts);
    xr_vector<u8> file;
    CHECK(SaveExtensionContainer::build(binding, chunks, file));
    return file;
}
} // namespace tests
