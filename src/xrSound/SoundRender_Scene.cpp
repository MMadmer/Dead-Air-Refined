#include "stdafx.h"

#include "Common/LevelStructure.hpp"
#include "xrCore/Threading/ScopeLock.hpp"

#include "SoundRender_Core.h"
#include "SoundRender_Scene.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Source.h"

#include "xrCore/Tuning.h"

namespace
{
// configs\engine\sound_walls.ltx
struct SoundSceneData
{
    float beside, zone_below;

    void Read(const Tuning::Section& in)
    {
        in(beside, "beside");
        in(zone_below, "zone_below");
    }
};
const Tuning::Table<SoundSceneData> g_sound_scene{"engine_sound_scene"};
} // namespace

CSoundRender_Scene::~CSoundRender_Scene()
{
    stop_emitters();

    set_geometry_occ(nullptr, {});
    set_geometry_som(nullptr);
    set_geometry_env(nullptr);

    // remove emitters
    for (auto& emit : s_emitters)
    {
        SoundRender->take_voice(*emit);
        xr_delete(emit);
    }
    s_emitters.clear();
}

void CSoundRender_Scene::stop_emitters() const
{
    for (const auto& emit : s_emitters)
        emit->end();
}

void CSoundRender_Scene::set_handler(sound_event* E) { sound_event_handler = E; }

void CSoundRender_Scene::set_geometry_occ(CDB::MODEL* M, const Fbox& /*aabb*/)
{
    ScopeLock world(&SoundRender->world_lock());
    ScopeLock lock(&SoundRender->update_lock());
    m_geometry.set_walls(M);
    SoundRender->level_changed();
}

void CSoundRender_Scene::set_geometry_som(IReader* I)
{
    ScopeLock world(&SoundRender->world_lock());
    m_geometry.set_veils(I);
}

void CSoundRender_Scene::set_obstacles(std::span<const SoundObstacle> obstacles, const Fvector& around, float reach)
{
    ScopeLock world(&SoundRender->world_lock());
    m_geometry.set_obstacles(obstacles, around, reach);
}

void CSoundRender_Scene::set_geometry_env(IReader* I)
{
    ScopeLock world(&SoundRender->world_lock());
    geom_ENV.reset();
    if (!I)
        return;
    const auto envLib = SoundRender->Parent.get_env_library();
    if (!envLib)
        return;

    // Associate names
    xr_vector<u16> ids;
    IReader* names = I->open_chunk(0);
    while (!names->eof())
    {
        string256 n;
        names->r_stringZ(n, sizeof(n));
        const int id = envLib->GetID(n);
        R_ASSERT(id >= 0);
        ids.push_back((u16)id);
    }
    names->close();

    // Load geometry
    IReader* geom_ch = I->open_chunk(1);

    u8* _data = (u8*)xr_malloc(geom_ch->length());

    memcpy(_data, geom_ch->pointer(), geom_ch->length());

    IReader* geom = xr_new<IReader>(_data, geom_ch->length(), 0);

    hdrCFORM H;
    geom->r(&H, sizeof(hdrCFORM));
    Fvector* verts = (Fvector*)geom->pointer();
    CDB::TRI* tris = (CDB::TRI*)(verts + H.vertcount);
    for (u32 it = 0; it < H.facecount; it++)
    {
        CDB::TRI* T = tris + it;
        const u16 id_front = (u16)((T->dummy & 0x0000ffff) >> 0); //	front face
        const u16 id_back = (u16)((T->dummy & 0xffff0000) >> 16); //	back face
        R_ASSERT(id_front < (u16)ids.size());
        R_ASSERT(id_back < (u16)ids.size());
        T->dummy = u32(ids[id_back] << 16) | u32(ids[id_front]);
    }
    geom_ENV = sound_mesh::build(verts, H.vertcount, tris, H.facecount);
    geom_ch->close();
    geom->close();
    xr_free(_data);
}

// Every way a sound starts comes through these three. With the streamer mode on, the sound engine decides before a
// source starts: a copyrighted sound does not start - the caller holds a sound that is not playing, as one that
// ended at once - or the replacement it names starts in its place, as the caller asked for it (SoundRender_Rights.cpp).
void CSoundRender_Scene::play(ref_sound& S, IGameObject* O, u32 flags, float delay)
{
    play_at(S, O, nullptr, flags, delay);
}

void CSoundRender_Scene::play_at_pos(ref_sound& S, IGameObject* O, const Fvector& pos, u32 flags, float delay)
{
    play_at(S, O, &pos, flags, delay);
}

void CSoundRender_Scene::play_at(ref_sound& S, IGameObject* O, const Fvector* pos, u32 flags, float delay)
{
    if (!SoundRender->bPresent || !S._handle())
        return;
    ScopeLock lock(&SoundRender->update_lock());
    // A sound that plays begins again at once, looped or not as it was; what it has sounded by now is heard to its end.
    auto* last = static_cast<CSoundRender_Emitter*>(S._feedback());
    if (last)
    {
        last->stop(false);
        flags = last->looped() ? flags | sm_Looped : flags & ~sm_Looped;
        delay = 0.f;
    }
    const CSound_source& named = *S->handle;
    if (psSoundStreamerMode && !SoundRender->streamer_admits(S))
        return;
    S->g_object = SoundRender->owner(O);
    CSoundRender_Emitter* emitter = i_play(S, named, flags, delay);
    if (last)
        emitter->follow_on(*last);

    emitter->settle(named.channels_num() == 2 || S->handle->channels_num() == 2, flags, pos);
    if (pos)
        emitter->set_position(*pos);
    emitter->set_ignore_time_factor(flags & sm_IgnoreTimeFactor);
}

void CSoundRender_Scene::play_no_feedback(ref_sound& S, IGameObject* O, u32 flags, float delay, Fvector* pos,
    float* vol, float* freq, Fvector2* range, float gain, const SoundPart& part)
{
    if (!SoundRender->bPresent || !S._handle())
        return;
    ScopeLock lock(&SoundRender->update_lock());
    const ref_sound orig = S;
    CSound_source* handle = orig->handle;
    if (psSoundStreamerMode)
    {
        handle = SoundRender->streamer_choice((CSoundRender_Source*)handle);
        if (!handle)
            return;
    }
    S._set(xr_new<CSound>(handle));
    S->s_type = orig->s_type;
    S->g_type = orig->g_type;
    S->rule = orig->rule;
    S->bus = orig->bus;
    S->g_object = SoundRender->owner(O);
    if (handle == orig->handle)
        S->tails = orig->tails;

    CSoundRender_Emitter* emitter = i_play(S, *orig->handle, flags, delay);
    emitter->p_source.base_volume *= gain;
    emitter->set_part(part);

    emitter->settle(orig->handle->channels_num() == 2 || handle->channels_num() == 2, flags, pos);
    if (pos)
        S._feedback()->set_position(*pos);
    if (freq)
        S._feedback()->set_frequency(*freq);
    if (range)
        S._feedback()->set_range((*range)[0], (*range)[1]);
    if (vol)
        S._feedback()->set_volume(*vol);
    S = orig;
}

CSoundRender_Emitter* CSoundRender_Scene::i_play(ref_sound& S, const CSound_source& named, u32 flags, float delay)
{
    VERIFY(!S->feedback);
    CSoundRender_Emitter* E = xr_new<CSoundRender_Emitter>(this, SoundRender->number_start());
    S->feedback = E;
    E->start(S, static_cast<const CSoundRender_Source&>(named), flags, delay);
    return s_emitters.emplace_back(E);
}

float CSoundRender_Scene::get_occlusion_to(const Fvector& hear_pt, const Fvector& snd_pt)
{
    Fvector way;
    way.random_dir().mul(g_sound_scene->beside).add(snd_pt).sub(hear_pt);
    const float length = way.magnitude();
    return length > EPS_L ? m_geometry.veiled(hear_pt, way.div(length), length) : 1.f;
}

const CSoundRender_Environment* CSoundRender_Scene::authored_environment(const Fvector& P) const
{
    constexpr Fvector down = { 0, -1, 0 };
    CDB::RAY_HIT hit;
    if (!geom_ENV || !sound_mesh::nearest(*geom_ENV, P, down, g_sound_scene->zone_below, nullptr, nullptr, hit))
        return nullptr;
    Fvector normal;
    normal.mknormal(hit.verts[0], hit.verts[1], hit.verts[2]);
    const u32 zones = sound_mesh::faces(*geom_ENV)[hit.id].dummy; // of its front and of its back
    return SoundRender->Parent.get_env_library()->Get(down.dotproduct(normal) < 0 ? zones & 0xffff : zones >> 16);
}
