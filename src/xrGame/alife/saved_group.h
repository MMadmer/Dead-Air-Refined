// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The files of a save, read whole at one moment: its world unpacked, the scripts' part and the extension. A loader reads
// them as soon as a load is foreseen, and whoever checks the save and whoever loads it get the same bytes. All of it is
// the game thread's.
#pragma once

#include "base/save_extension_container.h"
#include "alife/save_files.h"

#include <memory>
#include <string>

namespace SavedGroups
{
struct Group
{
    struct File
    {
        SaveFiles::Read read{SaveFiles::Read::Missing};
        xr_vector<u8> bytes;

        [[nodiscard]] bool present() const { return read == SaveFiles::Read::Done; }
    };

    std::string path; // of the world's file
    SaveFiles::Read read{SaveFiles::Read::Missing}; // that file
    std::unique_ptr<u8[]> world; // none when the file does not hold one
    size_t world_size{};
    std::string spawn; // the spawn file it is of
    u64 save_id{}; // 0 when the file does not say it
    bool protected_end{};

    File scripts, last_scripts, extension;
    // What the extension holds, and whether it belongs to the other two.
    SaveExtensionContainer::LoadResult belongs{SaveExtensionContainer::LoadResult::Missing};
    SaveExtensionContainer::Container container;
};

// What a save cannot be loaded for. A companion that is there and cannot be read, or whose bytes are damaged, would be lost
// with the next save; one of another save is only left out.
enum class Obstacle
{
    None,
    Unreadable,
    World,
    Scripts,
    Extension,
};
[[nodiscard]] Obstacle obstacle(const Group& group);

// A file of the folder of the saves.
[[nodiscard]] std::string path_of(pcstr save_name, pcstr extension);
// The file of a save's world: of this game, else of the older one; empty when there is none.
[[nodiscard]] std::string find(pcstr save_name);

// Has a loader begin to read a save that is likely to be loaded.
void prepare(pcstr save_name);
// The save as it is on the disk; null: there is none. `get` keeps it for the load that follows, `take` leaves it to the
// caller.
[[nodiscard]] std::shared_ptr<const Group> get(pcstr save_name);
[[nodiscard]] std::shared_ptr<Group> take(pcstr save_name);
// Every frame: what no load came for goes after some seconds.
void rest();
} // namespace SavedGroups
