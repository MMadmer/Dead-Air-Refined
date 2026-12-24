#include "stdafx.h"

#include "Common/LevelStructure.hpp"
#include "xrCore/Threading/ScopeLock.hpp"

#include "SoundRender_Core.h"
#include "SoundRender_Scene.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Source.h"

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

    xr_delete(geom_ENV);
}

void CSoundRender_Scene::stop_emitters() const
{
    for (const auto& emit : s_emitters)
        emit->stop(false);
}

int CSoundRender_Scene::pause_emitters(bool pauseState)
{
    m_iPauseCounter += pauseState ? +1 : -1;
    VERIFY(m_iPauseCounter >= 0);

    for (const auto& emit : s_emitters)
        emit->pause(pauseState, pauseState ? m_iPauseCounter : m_iPauseCounter + 1);

    return m_iPauseCounter;
}

void CSoundRender_Scene::set_handler(sound_event* E) { sound_event_handler = E; }

void CSoundRender_Scene::set_geometry_occ(CDB::MODEL* M, const Fbox& /*aabb*/)
{
    ScopeLock lock(&SoundRender->update_lock());
    m_geometry.set_walls(M);
    SoundRender->level_changed();
}

void CSoundRender_Scene::set_geometry_som(IReader* I)
{
    ScopeLock lock(&SoundRender->update_lock());
    m_geometry.set_veils(I);
}

void CSoundRender_Scene::set_obstacles(std::span<const SoundObstacle> obstacles)
{
    ScopeLock lock(&SoundRender->update_lock());
    m_geometry.set_obstacles(obstacles);
}

void CSoundRender_Scene::set_geometry_env(IReader* I)
{
    xr_delete(geom_ENV);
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
    geom_ENV = xr_new<CDB::MODEL>();
    geom_ENV->build(verts, H.vertcount, tris, H.facecount);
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
    const auto flat_one = [flags](const CSound_source& source) {
        return flags & sm_2D || (source.channels_num() == 2 && !(flags & sm_Point));
    };
    bool flat = flat_one(*S._handle());
    if (psSoundStreamerMode && !SoundRender->streamer_admits(S, flat))
        return;
    S->g_object = O;
    if (S._feedback())
        ((CSoundRender_Emitter*)S._feedback())->rewind();
    else
        i_play(S, flags, delay);

    if (pos)
        S._feedback()->set_position(*pos);
    if (flat)
        S._feedback()->switch_to_2D();
    S._feedback()->set_ignore_time_factor(flags & sm_IgnoreTimeFactor);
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
    const bool flat = flags & sm_2D ||
        (!(flags & sm_Point) && (orig->handle->channels_num() == 2 || handle->channels_num() == 2));
    S._set(xr_new<CSound>(handle));
    S->s_type = orig->s_type;
    S->g_type = orig->g_type;
    S->bus = orig->bus != SoundMixTable::NONE ? orig->bus : ((CSoundRender_Source*)orig->handle)->bus();
    S->g_object = O;
    if (handle == orig->handle)
        S->tails = orig->tails;

    CSoundRender_Emitter* emitter = i_play(S, flags, delay);
    emitter->p_source.base_volume *= gain;
    emitter->set_part(part);

    if (flat)
        S._feedback()->switch_to_2D();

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

CSoundRender_Emitter* CSoundRender_Scene::i_play(ref_sound& S, u32 flags, float delay)
{
    VERIFY(!S->feedback);
    CSoundRender_Emitter* E = xr_new<CSoundRender_Emitter>(this, SoundRender->number_start());
    S->feedback = E;
    E->start(S, flags, delay);
    return s_emitters.emplace_back(E);
}

size_t CSoundRender_Scene::update()
{
    for (size_t i = 0; i < s_events.size(); ++i)
        sound_event_handler(s_events[i].first, s_events[i].second);
    const size_t told = s_events.size();
    s_events.clear();
    return told;
}

void CSoundRender_Scene::object_relcase(IGameObject* obj)
{
    if (obj)
    {
        for (const auto& emit : s_emitters)
        {
            if (emit)
                if (emit->owner_data)
                    if (obj == emit->owner_data->g_object)
                        emit->owner_data->g_object = nullptr;
        }
    }
}

float CSoundRender_Scene::get_occlusion_to(const Fvector& hear_pt, const Fvector& snd_pt, float dispersion)
{
    float occ_value = 1.f;

    if (const CDB::MODEL* veils = m_geometry.veils())
    {
        // Calculate RAY params
        Fvector pos, dir;
        pos.random_dir();
        pos.mul(dispersion);
        pos.add(snd_pt);
        dir.sub(pos, hear_pt);
        const float range = dir.magnitude();
        dir.div(range);

        geom_DB.ray_query(CDB::OPT_CULL, veils, hear_pt, dir, range);
        const auto r_cnt = geom_DB.r_count();
        CDB::RESULT* begin = geom_DB.r_begin();
        if (0 != r_cnt)
        {
            for (size_t k = 0; k < r_cnt; k++)
            {
                CDB::RESULT* R = begin + k;
                occ_value *= *reinterpret_cast<float*>(&R->dummy);
            }
        }
    }
    return occ_value;
}

void CSoundRender_Scene::set_user_env(CSound_environment* E)
{
    if (!E && !bUserEnvironment)
        return;

    if (E)
    {
        s_user_environment = *((CSoundRender_Environment*)E);
        bUserEnvironment = true;
    }
    else
    {
        bUserEnvironment = false;
    }
    SoundRender->env_apply();
}

CSound_environment* CSoundRender_Scene::get_environment(const Fvector& P)
{
    static CSoundRender_Environment identity;

    if (auto* env = authored_environment(P))
        return env;
    identity.set_identity();
    return &identity;
}

CSoundRender_Environment* CSoundRender_Scene::authored_environment(const Fvector& P)
{
    if (bUserEnvironment)
    {
        return &s_user_environment;
    }
    if (geom_ENV)
    {
        constexpr Fvector dir = { 0, -1, 0 };
        geom_DB.ray_query(CDB::OPT_ONLYNEAREST, geom_ENV, P, dir, 1000.f);
        if (geom_DB.r_count())
        {
            const auto envLib = SoundRender->Parent.get_env_library();

            const CDB::RESULT* r = geom_DB.r_begin();
            const CDB::TRI* T = geom_ENV->get_tris() + r->id;
            const Fvector* V = geom_ENV->get_verts();
            Fvector tri_norm;
            tri_norm.mknormal(V[T->verts[0]], V[T->verts[1]], V[T->verts[2]]);
            const float dot = dir.dotproduct(tri_norm);
            if (dot < 0)
            {
                const u16 id_front = (u16)((T->dummy & 0x0000ffff) >> 0); //	front face
                return envLib->Get(id_front);
            }
            const u16 id_back = (u16)((T->dummy & 0xffff0000) >> 16); //	back face
            return envLib->Get(id_back);
        }
    }
    return nullptr;
}
