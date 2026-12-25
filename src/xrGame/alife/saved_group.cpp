// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "alife/saved_group.h"

#include "base/alife_space.h"
#include "alife/saved_world.h"
#include "xrAssets/Lane.h"

#include <array>
#include <chrono>

namespace SavedGroups
{
namespace
{
using Clock = std::chrono::steady_clock;
constexpr std::chrono::seconds kKept{10};

// What tells that the files are still the ones that were read.
struct Seen
{
    struct File
    {
        u64 size{u64(-1)};
        s64 modified{};
        bool operator==(const File&) const = default;
    };
    std::array<File, 4> files;
    u64 changes{};
    bool operator==(const Seen&) const = default;
};

std::array<std::string, 4> files_of(const std::string& world)
{
    const SaveFiles::Names names(world);
    return {names[SaveFiles::World], names[SaveFiles::Scripts], names.backup(SaveFiles::Scripts), names[SaveFiles::Extension]};
}

Seen look(const std::string& world)
{
    Seen seen{.changes = SaveFiles::changes()};
    const std::array files = files_of(world);
    for (size_t i = 0; i < files.size(); ++i)
        if (const auto info = Platform::file_info(files[i].c_str()))
            seen.files[i] = {info->size, info->modified};
    return seen;
}

void read_files(Group& group)
{
    xr_vector<u8> packed;
    {
        const SaveFiles::Still still;
        const std::array files = files_of(group.path);
        group.read = SaveFiles::read(files[0], packed);
        group.scripts.read = SaveFiles::read(files[1], group.scripts.bytes);
        group.last_scripts.read = SaveFiles::read(files[2], group.last_scripts.bytes);
        group.extension.read = SaveFiles::read(files[3], group.extension.bytes);
    }
    SavedWorld::Packed world;
    if (group.read != SaveFiles::Read::Done || !SavedWorld::open(packed, world))
        return;
    group.world = std::make_unique_for_overwrite<u8[]>(world.size);
    if (!SavedWorld::unpack(world, group.world.get()))
    {
        group.world.reset();
        return;
    }
    std::optional<std::string> spawn = SavedWorld::spawn_of({group.world.get(), world.size});
    if (!spawn)
    {
        group.world.reset();
        return;
    }
    group.spawn = std::move(*spawn);
    group.world_size = world.size;
    group.save_id = world.saveId;
    group.protected_end = world.protectedEnd;

    if (!group.extension.present())
        return;
    using SaveExtensionContainer::make_signature;
    group.belongs = SaveExtensionContainer::load(group.extension.bytes, make_signature(packed),
        group.scripts.present() ? make_signature(group.scripts.bytes) : SaveExtensionContainer::FileSignature{},
        group.container);
}

class GroupWork final : public Assets::Work
{
public:
    explicit GroupWork(std::shared_ptr<Group> group) : m_group(std::move(group)) {}
    void load() override { read_files(*m_group); }

private:
    std::shared_ptr<Group> m_group;
};

struct Prepared
{
    std::shared_ptr<Group> group;
    Seen seen;
    Assets::Ticket coming;
    Clock::time_point used;
};
Prepared s_prepared;

void forget()
{
    Assets::lane().drop(s_prepared.coming);
    s_prepared = {};
}

// Whether what is prepared is still to come, or was read to its end: a file that another program held is tried again.
bool stands(const Group& group)
{
    using SaveFiles::Read;
    return Assets::lane().pending(s_prepared.coming) ||
        (group.read == Read::Done && group.scripts.read != Read::Refused && group.last_scripts.read != Read::Refused &&
            group.extension.read != Read::Refused);
}
} // namespace

Obstacle obstacle(const Group& group)
{
    using SaveFiles::Read;
    if (group.read != Read::Done)
        return Obstacle::Unreadable;
    if (!group.world)
        return Obstacle::World;
    if (group.scripts.read == Read::Refused || group.last_scripts.read == Read::Refused)
        return Obstacle::Scripts;
    if (group.extension.read == Read::Refused || group.belongs == SaveExtensionContainer::LoadResult::Invalid)
        return Obstacle::Extension;
    return Obstacle::None;
}

std::string path_of(const pcstr save_name, const pcstr extension)
{
    string_path path;
    FS.update_path(path, "$game_saves$", (std::string(save_name) + extension).c_str());
    return path;
}

std::string find(const pcstr save_name)
{
    if (!save_name || !save_name[0])
        return {};
    for (const pcstr extension : {SAVE_EXTENSION, SAVE_EXTENSION_LEGACY})
        if (std::string path = path_of(save_name, extension); Platform::file_info(path.c_str()))
            return path;
    return {};
}

void prepare(const pcstr save_name)
{
    const std::string path = find(save_name);
    const Seen seen = path.empty() ? Seen{} : look(path);
    if (s_prepared.group && (s_prepared.group->path != path || s_prepared.seen != seen || !stands(*s_prepared.group)))
        forget();
    s_prepared.used = Clock::now();
    if (path.empty() || s_prepared.group)
        return;
    s_prepared.group = std::make_shared<Group>();
    s_prepared.group->path = path;
    s_prepared.seen = seen;
    s_prepared.coming = Assets::lane().add(std::make_unique<GroupWork>(s_prepared.group), {});
}

std::shared_ptr<const Group> get(const pcstr save_name)
{
    prepare(save_name);
    Assets::lane().finish_now(s_prepared.coming);
    // It was changed as it was read: once more.
    if (s_prepared.group && look(s_prepared.group->path) != s_prepared.seen)
    {
        prepare(save_name);
        Assets::lane().finish_now(s_prepared.coming);
    }
    return s_prepared.group;
}

std::shared_ptr<Group> take(const pcstr save_name)
{
    (void)get(save_name);
    return std::move(std::exchange(s_prepared, {}).group);
}

void rest()
{
    if (s_prepared.group && Clock::now() - s_prepared.used > kKept)
        forget();
}
} // namespace SavedGroups
