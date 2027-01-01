#include "stdafx.h"
#include "IGame_Level.h"
#include "IGame_Persistent.h"

#include "CustomHUD.h"
#include "Render.h"
#include "GameFont.h"
#include "Common/LevelStructure.hpp"
#include "camera/CameraRig.h"
#include "xr_object.h"
#include "Feel_Sound.h"
#include "xrCore/Tuning.h"

namespace
{
struct LevelSounds
{
    Ivector2 pause;
    Fvector2 distance, range, noticed;

    void Read(const Tuning::Section& in)
    {
        in(pause, "pause", 0, std::numeric_limits<int>::max());
        in(distance, "distance");
        in(range, "range");
        in(noticed, "noticed", 0.f, flt_max);
    }
};
const Tuning::Table<LevelSounds> g_level_sounds{"engine_level_sounds"};
} // namespace

IGame_Level* g_pGameLevel = nullptr;
IGame_Level* g_pWorld = nullptr;
extern bool g_bLoaded;

IGame_Level::IGame_Level(bool game)
    : m_game(game), ObjectSpace(&g_pGamePersistent->SpatialSpace)
{
    R_ASSERT2(!g_pWorld, "a world is made while another one is up");
    m_pCameras = xr_new<CameraRig>();
    if (game)
        g_pGameLevel = this;
    g_pWorld = this;
    pLevel = nullptr;
    bReady = false;
    // A world without a game plays its sounds in the application's scene: the menu's music is there already.
    Sound = game ? GEnv.Sound->create_scene() : g_pGamePersistent->m_pSound;
    DefaultSoundScene = Sound;
    GEnv.Render->ResourcesDumpMemoryUsage();
}

IGame_Level::~IGame_Level()
{
    if (strstr(Core.Params, "-nes_texture_storing"))
        GEnv.Render->ResourcesStoreNecessaryTextures();
    xr_delete(pLevel);
    if (m_file)
        FS.r_close(m_file);

    // Render-level unload
    GEnv.Render->level_Unload();
    xr_delete(m_pCameras);
    CameraRig::ResetPP();
    ///////////////////////////////////////////
    DefaultSoundScene = g_pGamePersistent->m_pSound;
    if (m_game)
        GEnv.Sound->destroy_scene(Sound);
    GEnv.Render->ResourcesDumpMemoryUsage();

    u32 m_base = 0, c_base = 0, m_lmaps = 0, c_lmaps = 0;
    if (GEnv.Render)
        GEnv.Render->ResourcesGetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);

    Msg("* [ render ]: textures[%d K]", (m_base + m_lmaps) / 1024);
    if (g_pWorld == this)
        g_pWorld = nullptr;
    g_pGamePersistent->pEnvironment->ForgetWorld();
}

void IGame_Level::net_Stop()
{
    Objects.Unload();
    IR_Release();

    bReady = false;
}

//-------------------------------------------------------------------------------------------
// extern CStatTimer tscreate;

namespace
{
void build_callback(Fvector* V, u32 Vcnt, CDB::TRI* T, u32 Tcnt, void* params)
{
    g_pWorld->Load_GameSpecific_CFORM(T, Tcnt);
}

void remapping_materials_callback(CDB::TRI* T, u32 Tcnt, xr_map<u16, shared_str>& gameMtls)
{
    g_pWorld->Load_GameSpecific_CFORM_SetMaterials(T, Tcnt, gameMtls);
}
} // namespace

void IGame_Level::PlanWorld(xray::load::Graph& load)
{
    using xray::load::Lane;
    load.add({.name = "the collision", .needs = {IGame_Persistent::LEVEL_KNOWN}, .lane = Lane::Beside, .work = [this] { LoadCollision(); }});
    load.add({.name = "the level's files", .work = [this] { OpenFiles(); }, .title = "st_opening_stream"});
    load.add({.name = "the walls between sounds", .needs = {"the collision"}, .work = [this] { HearThroughWalls(); }, .title = "st_loading_cform"});
    GEnv.Render->level_Load(load);
    load.add({.name = "the level's weather", .work = [this] { CloseFiles(); }});
}

void IGame_Level::OpenFiles()
{
    string_path temp;
    if (!FS.exist(temp, "$level$", "level.ltx"))
        xrDebug::Fatal(DEBUG_INFO, "Can't find level configuration file '%s'.", temp);
    pLevel = xr_new<CInifile>(temp);

    m_file = FS.r_open("$level$", "level");
    hdrLEVEL H;
    m_file->r_chunk_safe(fsL_HEADER, &H, sizeof(H));
    R_ASSERT2(XRCL_PRODUCTION_VERSION == H.XRLC_version, "Incompatible level version.");
}

// Beside the main line: files and arithmetic. The level's object may not know its name yet.
void IGame_Level::LoadCollision()
{
    ObjectSpace.Load(build_callback, remapping_materials_callback);
    Terrain->Load(g_pGamePersistent->Level_Name().c_str(), ObjectSpace);
}

void IGame_Level::HearThroughWalls()
{
    // The application's scene, which a world without a game plays in, outlives the level: it never takes its walls.
    if (!m_game)
        return;
    Sound->set_geometry_occ(ObjectSpace.GetStaticModel(), ObjectSpace.GetBoundingVolume());
    Sound->set_handler([](const ref_sound& S, float range)
    {
        if (g_pGameLevel && S && S->feedback)
            g_pGameLevel->SoundEvent_Register(S, range);
    });
}

void IGame_Level::CloseFiles()
{
    g_pGamePersistent->pEnvironment->LoadLevel(name());
    FS.r_close(m_file);
}

void IGame_Level::OnRender()
{

    // Level render, only when no client output required
    GEnv.Render->Calculate();
    GEnv.Render->Render();

}

void IGame_Level::OnFrame()
{
    SoundEvent_Dispatch();

    VERIFY(bReady);
    Objects.Update(CurrentViewEntity());
    Terrain->OnFrame();
}

void IGame_Level::OnViewed()
{
    pHUD->OnFrame();

    // Ambience
    if (Sounds_Random.size() && (Device.dwTimeGlobal > Sounds_Random_dwNextTime))
    {
        Sounds_Random_dwNextTime = Device.dwTimeGlobal + ::Random.randI(g_level_sounds->pause.x, g_level_sounds->pause.y);
        Fvector pos;
        pos.random_dir().normalize().mul(::Random.randF(g_level_sounds->distance.x, g_level_sounds->distance.y)).add(Device.vCameraPosition);
        const u32 id = Sounds_Random_takes.next(u32(Sounds_Random.size()));
        if (Sounds_Random_Enabled)
        {
            Sounds_Random[id].play_at_pos(nullptr, pos, 0);
            Sounds_Random[id].set_volume(1.f);
            Sounds_Random[id].set_range(g_level_sounds->range.x, g_level_sounds->range.y);
        }
    }
}

void IGame_Level::DumpStatistics(IGameFont& font, IPerformanceAlert* alert) { Objects.DumpStatistics(font, alert); }

void IGame_Level::SetEntity(IGameObject* O)
{
    if (pCurrentEntity)
        pCurrentEntity->On_LostEntity();

    if (O)
        O->On_SetEntity();

    pCurrentEntity = pCurrentViewEntity = O;
}

void IGame_Level::SoundEvent_Register(const ref_sound& S, float range)
{
    if (!g_bLoaded)
        return;
    if (!S)
        return;
    if (const IGameObject* owner = g_objects.find(S->g_object); owner && owner->getDestroy())
    {
        S->g_object = {};
        return;
    }
    if (!S->feedback)
        return;

    clamp(range, g_level_sounds->noticed.x, g_level_sounds->noticed.y);

    const CSound_params* p = S->feedback->get_params();
    Fvector snd_position = p->position;
    if (S->feedback->is_2D())
    {
        snd_position.add(GEnv.Sound->listener_position());
    }

    VERIFY(p && _valid(range));
    range = std::min(range, p->max_ai_distance);
    VERIFY(_valid(snd_position));
    VERIFY(_valid(p->max_ai_distance));
    VERIFY(_valid(p->volume));
    OnSoundMade(u32(S->g_type), snd_position, range, g_objects.find(S->g_object));

    // Query objects
    Fvector bb_size = {range, range, range};
    g_pGamePersistent->SpatialSpace.q_box(snd_ER, STYPE_REACTTOSOUND, snd_position, bb_size);

    // Iterate
    for (auto& it : snd_ER)
    {
        Feel::Sound* L = it->dcast_FeelSound();
        if (!L)
            continue;
        IGameObject* CO = it->dcast_GameObject();
        VERIFY(CO);
        if (CO->getDestroy())
            continue;

        // Energy and signal
        VERIFY(_valid(it->GetSpatialData().sphere.P));
        const float dist = snd_position.distance_to(it->GetSpatialData().sphere.P);
        if (dist > p->max_ai_distance)
            continue;
        VERIFY(_valid(dist));
        VERIFY2(!fis_zero(p->max_ai_distance), S->handle->file_name());
        float Power = (1.f - dist / p->max_ai_distance) * p->heard_volume();
        VERIFY(_valid(Power));
        if (Power > EPS_S)
        {
            const float occ = Sound->get_occlusion_to(it->GetSpatialData().sphere.P, snd_position);
            VERIFY(_valid(occ));
            Power *= occ;
            if (Power > EPS_S)
            {
                snd_Events.push_back({{L, CO}, S, Power});
            }
        }
    }
    snd_ER.clear();
}

void IGame_Level::SoundEvent_Dispatch()
{
    while (!snd_Events.empty())
    {
        // Out of the queue first: who hears a sound may make another one.
        const _esound_delegate D = std::move(snd_Events.back());
        snd_Events.pop_back();
        VERIFY(D.source);
        Feel::Sound* dest = D.dest;
        if (dest && D.source->feedback)
        {
            dest->feel_sound_new(g_objects.find(D.source->g_object), D.source->g_type, D.source->g_userdata,
                D.source->feedback->is_2D() ? Device.vCameraPosition : D.source->feedback->get_params()->position,
                D.power);
        }
    }
}
