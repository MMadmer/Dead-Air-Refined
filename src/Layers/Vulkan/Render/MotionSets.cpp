// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The motions of the models by their files (MotionSets.h).
#include "stdafx.h"
#include "MotionSets.h"

#include "xrAssets/Lane.h"
#include "xrAssets/Store.h"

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

// The keys of the sets that went, which are shared by their content.
class KeysGo final : public Assets::Work
{
    void load() override { g_pSharedMemoryContainer->clean(); }
};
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

void sweep(u32 now_ms, size_t room, u32 keep_ms)
{
    if (sets().sweep(now_ms, room, keep_ms))
        Assets::lane().add(std::make_unique<KeysGo>(), {Assets::Priority::Prefetch});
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
