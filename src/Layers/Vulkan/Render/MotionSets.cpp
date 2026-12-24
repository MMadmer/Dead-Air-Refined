// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The motions of the models by their files (MotionSets.h).
#include "stdafx.h"
#include "MotionSets.h"

#include "xrAssets/Store.h"
#include "xrCore/FMesh.hpp"

namespace xray::render::motion_sets
{
namespace
{
struct MotionTraits
{
    static std::atomic<u32>& users(motions_value& set) { return set.m_users; }
    static size_t bytes(const motions_value& set) { return set.m_bytes; }
    static void destroy(motions_value* set) { xr_delete(set); }
};

// Never destroyed: the pool of models empties it, and the strings it names its sets with end before the program does.
Assets::Store<motions_value, MotionTraits>& sets()
{
    static auto* const store = xr_new<Assets::Store<motions_value, MotionTraits>>();
    return *store;
}

motions_value* read(const shared_str& name, IReader& data, const vecBones& bones)
{
    auto* set = xr_new<motions_value>();
    if (!set->load(name.c_str(), data, bones))
        xr_delete(set);
    return set;
}
} // namespace

shared_motions of_file(const shared_str& name, pcstr file, const vecBones& bones)
{
    return shared_motions(sets().take(name, [&]() -> motions_value* {
        IReader* data = FS.r_open(file);
        if (!data)
            return nullptr;
        motions_value* const set = read(name, *data, bones);
        FS.r_close(data);
        return set;
    }));
}

shared_motions of_model(const shared_str& name, IReader& model, const vecBones& bones)
{
    return shared_motions(sets().take(name, [&] { return read(name, model, bones); }));
}

bool here(const shared_str& name) { return bool(shared_motions(sets().find(name))); }

bool each_named(IReader& model, const std::function<void(pcstr name)>& visit)
{
    // A file, or all the files of a folder.
    string_path named;
    const auto visit_named = [&] {
        if (!strstr(named, "\\*.omf"))
        {
            xr_strcat(named, ".omf");
            visit(named);
            return;
        }
        FS_FileSet files;
        FS.file_list(files, "$game_meshes$", FS_ListFiles, named);
        FS.file_list(files, "$level$", FS_ListFiles, named);
        for (const FS_File& file : files)
            visit(file.name.c_str());
    };
    if (model.find_chunk(OGF_S_MOTION_REFS))
    {
        string_path items;
        model.r_stringZ(items, sizeof(items));
        const int count = _GetItemCount(items);
        for (int i = 0; i < count; ++i)
        {
            _GetItem(items, i, named);
            visit_named();
        }
        return true;
    }
    if (!model.find_chunk(OGF_S_MOTION_REFS2))
        return false;
    const u32 count = model.r_u32();
    for (u32 i = 0; i < count && model.elapsed() > 0; ++i)
    {
        model.r_stringZ(named, sizeof(named));
        visit_named();
    }
    return true;
}

void sweep(u32 now_ms, size_t room, u32 keep_ms)
{
    sets().sweep(now_ms, room, keep_ms);
}

void clear()
{
    sets().drop_unused([](const shared_str&, const motions_value&) { return true; });
}

size_t bytes() { return sets().bytes(); }

void dump()
{
    u32 count = 0, unused = 0;
    sets().for_each([&](const shared_str& name, const motions_value& set) {
        const u32 users = set.m_users.load(std::memory_order_relaxed);
        Msg("#%3u: [%3u/%5zu Kb] - %s", count++, users, set.m_bytes / 1024, name.c_str());
        unused += !users;
    });
    Msg("--- motions: %u files, %u of them unused, %zu Kb", count, unused, bytes() / 1024);
}
} // namespace xray::render::motion_sets
