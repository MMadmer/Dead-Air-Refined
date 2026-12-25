#pragma once

#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "base/alife_space.h"
#include "xrCore/xrDebug.h"
#include "alife/xrServer.h"
#include "base/message_queue.h"
#include "object/game_cl_base.h"
#include "object/GlobalFeelTouch.hpp"
#include "alife/IPlayedLevel.h"

class XmsLevelDress;
struct GameEvent;

class CHUDManager;
class CParticlesObject;
class CSE_Abstract;
class CSpaceRestrictionManager;
class CSeniorityHierarchyHolder;
class CClientSpawnManager;
class CGameObject;
class CPHCommander;
class CLevelDebug;
class LevelGraphDebugRender;
class CLevelSoundManager;
class CGameTaskManager;
class Spawner;

#ifdef DEBUG
class CDebugRenderer;
#endif

extern float g_fov;

class CBulletManager;
class CMapManager;
class MapSpotsFile;

class CLevel : public IGame_Level, public IPlayedLevel
{
public:
    struct AIStatistics
    {
        CStatTimer Think; // thinking
        CStatTimer Range; // query: range
        CStatTimer Path; // query: path
        CStatTimer Node; // query: node
        CStatTimer Vis; // visibility detection - total
        CStatTimer VisQuery; // visibility detection - portal traversal and frustum culling
        CStatTimer VisRayTests; // visibility detection - ray casting
        CStatTimer LuaGC; // LuaJIT Garbage collector

        AIStatistics() { FrameStart(); }
        void FrameStart()
        {
            Think.FrameStart();
            Range.FrameStart();
            Path.FrameStart();
            Node.FrameStart();
            Vis.FrameStart();
            VisQuery.FrameStart();
            VisRayTests.FrameStart();
            LuaGC.FrameStart();
        }

        void FrameEnd()
        {
            Think.FrameEnd();
            Range.FrameEnd();
            Path.FrameEnd();
            Node.FrameEnd();
            Vis.FrameEnd();
            VisQuery.FrameEnd();
            VisRayTests.FrameEnd();
            LuaGC.FrameEnd();
        }
    };
    AIStatistics AIStats;

protected:
    using inherited = IGame_Level;
    CLevelSoundManager* m_level_sound_manager = nullptr;
    CSpaceRestrictionManager* m_space_restriction_manager = nullptr;
    CSeniorityHierarchyHolder* m_seniority_hierarchy_holder = nullptr;
    CClientSpawnManager* m_client_spawn_manager = nullptr;
#ifdef DEBUG
    LevelGraphDebugRender* levelGraphDebugRender = nullptr;
    CDebugRenderer* m_debug_renderer = nullptr;
#endif
    CPHCommander* m_ph_commander = nullptr;
    CPHCommander* m_ph_commander_scripts = nullptr;

    EVENT eDemoPlay;
    EVENT eEntitySpawn;

private:
    struct ClientStatistics
    {
        CStatTimer States;
        CStatTimer ClientRecv;
        CStatTimer BulletManagerCommit;

        ClientStatistics() { FrameStart(); }
        void FrameStart()
        {
            States.FrameStart();
            ClientRecv.FrameStart();
            BulletManagerCommit.FrameStart();
        }

        void FrameEnd()
        {
            States.FrameEnd();
            ClientRecv.FrameEnd();
            BulletManagerCommit.FrameEnd();
        }
    };
    ClientStatistics stats;

    MessageQueue m_messages; // what the server says, from any thread, heard once a frame
    MessageQueue m_held; // what creatures said while they acted at the same time
    void ApplyHeld(); // to the entities of the server, on the primary thread
    Spawner* m_spawner{};
    u32 m_states_time{};
    u32 m_states_due{}; // objects x milliseconds, less than one object of a period
    u16 m_states_last{}; // the id of whose state was heard last

    shared_str m_name;
    shared_str m_caServerOptions;
    shared_str m_caClientOptions;
    bool m_start_failed{};
    bool m_configured{}; // the player has the world

public:
#ifdef DEBUG
    CLevelDebug* m_level_debug = nullptr;
#endif
    // Static particles
    using POVec = xr_vector<CParticlesObject*>;
    POVec m_StaticParticles;
    // What the modules dress the level with (levels\<level>\overlay.things): effects, lights, models.
    class XmsLevelDress* m_ModuleDress{};
    game_cl_GameState* game = nullptr;
    xrServer* Server = nullptr;
    GlobalFeelTouch m_feel_deny;

private:
    // preload sounds registry
    using SoundRegistryMap = xr_map<shared_str, ref_sound>;
    SoundRegistryMap sound_registry;

public:
    void PrefetchSound(const char* name);
    void SetAmbientVolume(float volume);

private:
    void MakeObject(CSE_Abstract& entity);

    // An object's state goes to its entity; the packet is only the memory it is written in.
    void StateToServer(IGameObject& object, NET_Packet& P);
    void StatesOfFrameToServer();

    // The steps of a start (net_Start). One that fails gives the others up: FinishStart takes the level down.
    void StartServer();
    void StartWorld();
    void FindLevel();
    void AnnounceModels();
    void LoadObjects();
    void LoadPhysics();
    void LoadTextures();
    void LoadThings();
    void JoinWorld();
    void FinishStart();
    void FailStart();
    void Restart(const LevelRestart& restart);

public:
    // sounds
    xr_vector<ref_sound*> static_Sounds;

    // Starting/Loading
    bool net_Start(const char* op_server, const char* op_client) override;
    void net_Stop() override;
    void net_Update() override;
    void Load_GameSpecific_CFORM(CDB::TRI* T, u32 count) override;
    void Load_GameSpecific_CFORM_SetMaterials(CDB::TRI* tris, u32 count, xr_map<u16, shared_str>& gameMtls) override;
    // The game materials of a level's collision, for any world loaded: the game's level and the one under a menu.
    static void RemapCFORMMaterials(CDB::TRI* tris, u32 count);
    static void SetCFORMMaterials(CDB::TRI* tris, u32 count, xr_map<u16, shared_str>& gameMtls);

    // Events
    void OnEvent(EVENT E, u64 P1, u64 P2) override;
    void OnFrame() override;
    void OnViewed() override;
    void OnTerrainChanged(const Fbox& box) override;
    void OnRender() override;
    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert) override;
    void cl_Process_Event(const GameEvent& event);
    // Makes the object of an entity that was announced, after its holder's. Nothing, when the entity is gone or was
    // announced again.
    void cl_Process_Spawn(const SpawnNotice& spawn);

    // Input
    void IR_OnKeyboardPress(int key) override;
    void IR_OnKeyboardRelease(int key) override;
    void IR_OnKeyboardHold(int key) override;

    void IR_OnTextInput(pcstr text) override;

    void IR_OnMousePress(int btn) override;
    void IR_OnMouseRelease(int btn) override;
    void IR_OnMouseHold(int btn) override;
    void IR_OnMouseMove(float dx, float dy) override;
    void IR_OnMouseWheel(float x, float y) override;

    void IR_OnControllerPress(int key, const ControllerAxisState& state) override;
    void IR_OnControllerRelease(int key, const ControllerAxisState& state) override;
    void IR_OnControllerHold(int key, const ControllerAxisState& state) override;

    void IR_OnControllerAttitudeChange(Fvector change) override;
    void IR_OnControllerTouch(Fvector2 move) override;
    void IR_OnControllerLost() override;

    void IR_OnActivate() override;
    void IR_OnDeactivate() override;

    // What happens to an object: the server's side of it changes at once, the object hears of it with the next messages.
    // What creatures that act at the same time say waits until all of them are done, and is said in their order.
    void Post(const GameEvent& event);
    // A packet to the server: a spawn, the state of the level's objects, whatever a script says.
    void Send(NET_Packet& P);
    // The server's answers: an event, an object to make, a restart.
    void Hear(const GameEvent& event) override;
    void Hear(const SpawnNotice& spawn) override;
    void Hear(const LevelRestart& restart) override;
    void ChangeLevel(u16 game_vertex, u32 level_vertex, const Fvector& position, const Fvector& angles);
private:
    Fvector2 m_script_mouse{}; // moved and not told of to the scripts, which hear of whole steps

public:
    [[nodiscard]] u32 timeServer() const { return u32(Device.GetTimerGlobal()->GetElapsed_ms()); }

    void ClientReceive();
    // For a save or the way to another level: what the creatures have said and the states of all objects at once,
    void StatesToServer();
    // and then what a save keeps of the objects.
    void ClientSave();
    u32 Objects_net_Save(NET_Packet* _Packet, u32 start, u32 count);
    void g_cl_Spawn(LPCSTR name, u8 rp, u16 flags, Fvector pos); // only ask server

    IC CSpaceRestrictionManager& space_restriction_manager();
    IC CSeniorityHierarchyHolder& seniority_holder();
    IC CClientSpawnManager& client_spawn_manager();
#ifdef DEBUG
    IC CDebugRenderer& debug_renderer();
#endif
    // At the end of a frame: the memory of the scripts, as lua_gc_method says.
    void script_gc();
    IC CPHCommander& ph_commander();
    IC CPHCommander& ph_commander_scripts();

    CLevel();
    virtual ~CLevel();
    shared_str name() const override { return m_name; }

    // gets the time from the game simulation
    ALife::_TIME_ID GetStartGameTime();
    ALife::_TIME_ID GetGameTime() override;

    // возвращает время для энвайронмента в милисекундах относительно начала игры
    ALife::_TIME_ID GetEnvironmentGameTime() const override;
    static_assert(std::is_same_v<ALife::_TIME_ID, u64>,
        "Please, change return type of GetEnvironmentGameTime in IGame_Level and CGameLevel accordingly");

    // игровое время в отформатированном виде
    void GetGameDateTime(u32& year, u32& month, u32& day, u32& hours, u32& mins, u32& secs, u32& milisecs);

    float GetGameTimeFactor();
    void SetGameTimeFactor(const float fTimeFactor);
    void SetGameTimeFactor(ALife::_TIME_ID GameTime, const float fTimeFactor);

    float GetEnvironmentTimeFactor() const override;
    void SetEnvironmentTimeFactor(const float fTimeFactor) override;
    void SetEnvironmentGameTimeFactor(u64 const& GameTime, float const& fTimeFactor) override;

    // gets current daytime [0..23]
    u8 GetDayTime();
    u32 GetGameDayTimeMS();
    float GetGameDayTimeSec();
    float GetEnvironmentGameDayTimeSec() const override;

protected:
    CMapManager* m_map_manager = nullptr;
    MapSpotsFile* m_map_spots = nullptr;
    CGameTaskManager* m_game_task_manager = nullptr;

public:
    CMapManager& MapManager() const { return *m_map_manager; }
    // What the marks of the maps look like.
    MapSpotsFile& MapSpots() const { return *m_map_spots; }
    CGameTaskManager& GameTaskManager() const { return *m_game_task_manager; }
    void OnAlifeSimulatorLoaded();
    void OnAlifeSimulatorUnLoaded() override;
    void ForgetMarksOf(u16 object_id) override;
#ifdef DEBUG
    [[nodiscard]] bool ShowsUnexpected(u16 object_id) override;
#endif

protected:
    CBulletManager* m_pBulletManager;

public:
    IC CBulletManager& BulletManager() { return *m_pBulletManager; }
    CSE_Abstract* spawn_item(
        LPCSTR section, const Fvector& position, u32 level_vertex_id, u16 parent_id, bool return_item = false);

    void remove_objects();
#ifdef DEBUG
    LevelGraphDebugRender* GetLevelGraphDebugRender() const { return levelGraphDebugRender; }
#endif

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

// XXX nitrocaster: should not cast to inherited
IC CLevel& Level() { return *(CLevel*)g_pGameLevel; }
IC game_cl_GameState& Game() { return *Level().game; }

#ifdef DEBUG
IC CLevelDebug& DBG() { return *(CLevelDebug*)Level().m_level_debug; }
#endif

IC CSpaceRestrictionManager& CLevel::space_restriction_manager()
{
    VERIFY(m_space_restriction_manager);
    return *m_space_restriction_manager;
}

IC CSeniorityHierarchyHolder& CLevel::seniority_holder()
{
    VERIFY(m_seniority_hierarchy_holder);
    return *m_seniority_hierarchy_holder;
}

IC CClientSpawnManager& CLevel::client_spawn_manager()
{
    VERIFY(m_client_spawn_manager);
    return *m_client_spawn_manager;
}

#ifdef DEBUG
IC CDebugRenderer& CLevel::debug_renderer()
{
    VERIFY(m_debug_renderer);
    return *m_debug_renderer;
}
#endif

IC CPHCommander& CLevel::ph_commander()
{
    VERIFY(m_ph_commander);
    return *m_ph_commander;
}

IC CPHCommander& CLevel::ph_commander_scripts()
{
    VERIFY(m_ph_commander_scripts);
    return *m_ph_commander_scripts;
}
