#pragma once
#ifndef igame_level_h_defined
#define igame_level_h_defined

#include "IInputReceiver.h"
#include "xr_object_list.h"
#include "xrCDB/xr_area.h"
#include "xrSound/Sound.h"
#include "xrCore/AnyButLast.h"
#include "xrCore/FixedVector.h"
#include "EngineAPI.h"
#include "EventAPI.h"
#include "pure.h"

// refs
class CameraRig;
class CCursor;
class CCustomHUD;
class ISpatial;
class IReader;
namespace Feel
{
class Sound;
}
namespace xray::load
{
class Graph;
}

//-----------------------------------------------------------------------------------------------------------
class IGame_Level : public IInputReceiver,
                               public IEventReceiver
{
    bool m_game;
    bool m_updates{};
    bool m_drawn{};
    IReader* m_file{};

    void OpenFiles();
    void LoadCollision();
    void HearThroughWalls();
    void CloseFiles();

protected:
    // Network interface
    ObjectRef<IGameObject> pCurrentEntity;
    ObjectRef<IGameObject> pCurrentViewEntity;

    // Static sounds
    xr_vector<ref_sound> Sounds_Random;
    AnyButLast Sounds_Random_takes;
    u32 Sounds_Random_dwNextTime;
    bool Sounds_Random_Enabled;
    CameraRig* m_pCameras;

    // temporary
    xr_vector<ISpatial*> snd_ER;

public:
    ISoundScene* Sound{};

    CObjectList Objects;
    CObjectSpace ObjectSpace;
    // The voxel terrain, if the level has one; made after the space whose static model it stands beside.
    std::unique_ptr<IVoxelTerrain> Terrain{xray::weather::CreateVoxelTerrain()};
    // What the player sees, his own eyes and hands included.
    CameraRig& Cameras() { return *m_pCameras; }
    bool bReady;

    CInifile* pLevel;
    CCustomHUD* pHUD{};

public: // deferred sound events
    struct _esound_delegate
    {
        ObjectRef<Feel::Sound> dest;
        ref_sound source;
        float power;
    };
    xr_vector<_esound_delegate> snd_Events;

public:
    // Main, global functions
    // `game`: the level of a game, g_pGameLevel. A level that is no game's - the one a main menu stands on - is the
    // world the renderer draws and nothing else: no sound scene, no objects, no input of its own.
    IGame_Level(bool game = true);
    ~IGame_Level() override;

    virtual shared_str name() const = 0;

    virtual bool net_Start(const char* op_server, const char* op_client) = 0;
    virtual void net_Stop();
    virtual void net_Update() = 0;

    // Adds what a world is without a game to a loading: the level's collision, its terrain, its picture and its weather's
    // modifiers. A step before these sets the level (IGame_Persistent::Level_Set).
    void PlanWorld(xray::load::Graph& load);
    // The level's own file, for the steps of PlanWorld.
    [[nodiscard]] IReader& File() const { return *m_file; }
    virtual void Load_GameSpecific_CFORM(CDB::TRI* T, u32 count) = 0;
    virtual void Load_GameSpecific_CFORM_SetMaterials(CDB::TRI* tris, u32 count, xr_map<u16, shared_str>& gameMtls) = 0;

    // The world's part of the frame: its objects, all but the one the player looks through and what that one carries.
    virtual void OnFrame();
    // What a game's level does once the view of the frame is made: the HUD, and all that follows the eye or the shots.
    virtual void OnViewed();
    // The voxel terrain changed within `box` (an edit of the running game, a save's): the collision is the new one already.
    virtual void OnTerrainChanged(const Fbox&) {}
    // Creatures within `range` of the place may hear a sound of this type (ESoundTypes): it has begun, or goes on. `owner`
    // is who makes it; none: the world, or somebody who is no more.
    virtual void OnSoundMade(u32 /*type*/, const Fvector& /*place*/, float /*range*/, const IGameObject* /*owner*/) {}
    virtual void OnRender();
    virtual void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert);

    // Whether the frame updates the world and draws it: a loaded one is and does, the main menu holds it still and
    // takes its place on the screen.
    [[nodiscard]] bool Updates() const { return m_updates; }
    [[nodiscard]] bool Drawn() const { return m_drawn; }
    void SetUpdates(const bool updates) { m_updates = updates; }
    void SetDrawn(const bool drawn) { m_drawn = drawn; }


    // Main interface
    IGameObject* CurrentEntity() const { return pCurrentEntity; }
    IGameObject* CurrentViewEntity() const { return pCurrentViewEntity; }
    void SetEntity(IGameObject* O); // { pCurrentEntity=pCurrentViewEntity=O; }

    void SoundEvent_Register(const ref_sound& S, float range);
    void SoundEvent_Dispatch();

    // Loader interface
    // ref_shader LL_CreateShader (int S, int T, int M, int C);
    void LL_CheckTextures();

    [[nodiscard]]
    virtual u64   GetEnvironmentGameTime() const = 0;

    [[nodiscard]]
    virtual float GetEnvironmentTimeFactor() const = 0;
    virtual void  SetEnvironmentTimeFactor(float fTimeFactor) = 0;

    virtual void  SetEnvironmentGameTimeFactor(u64 const& GameTime, float const& fTimeFactor) = 0;

    [[nodiscard]]
    virtual float GetEnvironmentGameDayTimeSec() const = 0;
};

//-----------------------------------------------------------------------------------------------------------
extern IGame_Level* g_pGameLevel;
// The level whose world the renderer holds: the game's level, or the level a main menu screen stands on, never
// both. What draws or asks the world - its collision, its terrain, its name, its clock for the weather - reads
// this one; what is about the game - its objects, the player, the HUD - reads g_pGameLevel.
extern IGame_Level* g_pWorld;

#endif
