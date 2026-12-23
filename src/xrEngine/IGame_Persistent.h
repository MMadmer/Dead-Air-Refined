#pragma once
#ifndef IGame_PersistentH
#define IGame_PersistentH

#include "xrServerEntities/gametype_chooser.h"

#include "xrCommon/xr_set.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/Threading/Lock.hpp"

#include <functional>
#include <thread>

#include "xrCore/xr_trims.h"

#include "xrCDB/ISpatial.h"

#include "pure.h"
#include "Environment.h"
#include "EngineAPI.h"
#include "IGame_ObjectPool.h"
#include "ShadersExternalData.h" //--#SM+#--

class IGame_Level;
class IGameObject;
class IRenderVisual;
class ILoadingScreen;
class IMainMenu;
class CPS_Instance;
//-----------------------------------------------------------------------------------------------------------
class IGame_Persistent :
    public pureFrame,
    public pureAppActivate,
    public pureAppDeactivate,
    public IEventReceiver
{
public:
    struct ParticleStatistics
    {
        u32 Starting;
        u32 Active;
        u32 Destroying;

        ParticleStatistics() { FrameStart(); }
        void FrameStart()
        {
            Starting = 0;
            Active = 0;
            Destroying = 0;
        }

        void FrameEnd() {}
    };
    union params
    {
        struct
        {
            string256 m_game_or_spawn;
            string256 m_game_type;
            string256 m_alife;
            string256 m_new_or_load;
            EGameIDs m_e_game_type;
        };
        string256 m_params[4];
        params() { reset(); }
        void reset()
        {
            for (int i = 0; i < 4; ++i)
                xr_strcpy(m_params[i], "");
        }
        void parse_cmd_line(pcstr cmd_line)
        {
            reset();
            int n = _min(4, _GetItemCount(cmd_line, '/'));
            for (int i = 0; i < n; ++i)
            {
                _GetItem(cmd_line, i, m_params[i], '/');
                xr_strlwr(m_params[i]);
            }
        }
    };
    params m_game_params;

public:
    // CPS_Instance ctors/dtors run on task workers too (Lua finalizers via script_gc), while
    // OnFrame/destroy_particles walk these on the main thread - every access goes under this
    // recursive lock (recursion happens: the destroy loop deletes instances whose dtor re-enters).
    Lock ps_lock;
    xr_vector<CPS_Instance*> ps_active; // in no order; an instance knows its place
    xr_vector<CPS_Instance*> ps_destroy;
    xr_vector<CPS_Instance*> ps_needtoplay;

public:
    // The one sanctioned way to schedule a particle system for playback - takes ps_lock so game
    // code never races the worker-side destructor cleanup of the same vector.
    void ps_schedule_play(CPS_Instance* psi)
    {
        ScopeLock scope{ &ps_lock };
        ps_needtoplay.push_back(psi);
    }

    void destroy_particles(const bool& all_particles);

    // The particles' stage of a frame, after the simulation and the camera and before the picture: every particle
    // system takes its steps, on all threads, one system to a thread.
    void UpdateParticles();

private:
    xr_vector<CPS_Instance*> ps_frame; // the systems of the stage that runs
    EVENT eStart;
    EVENT eStartLoad;
    EVENT eDisconnect;

    u32 ll_dwReference{};
    int load_stage{};
    int max_load_stage{};
    CTimer phase_timer;

    bool loaded{};
    // LoadPump: when the loading screen was drawn last (da_media_time), and the thread that loads
    mutable u32 m_load_drawn{};
    mutable u32 m_load_pumps{};
    mutable u32 m_load_pump_ms{};
    std::thread::id m_load_thread;

    // Levels
    struct sLevelInfo
    {
        char* folder;
        char* name;
    };

    xr_vector<sLevelInfo> Levels;
    bool levelsScanned{};
    u32 Level_Current{ u32(-1) };

    void Level_Append(pcstr lname);

public:
    bool IsLoaded() const { return loaded; }
    void Level_Scan();
    int Level_ID(pcstr name, pcstr ver, bool bSet);
    void Level_Set(u32 id);

public:
    virtual IGame_Level* CreateLevel() { return nullptr; }
    virtual void         DestroyLevel(IGame_Level*& lvl) { VERIFY(!lvl); }

    virtual void PreStart(pcstr op);
    virtual void Start(pcstr op);
    virtual void Disconnect();

    // A window over the main menu asks, every frame it is up, for the level under it blurred
    // (shaders\r3\da_menu_blur.h); a frame that did not ask leaves it sharp.
    void AskBackdropBlur(u32 frame) { m_backdropBlurFrame = frame; }
    [[nodiscard]]
    bool BackdropBlurAsked(u32 frame) const { return m_backdropBlurFrame && frame - m_backdropBlurFrame <= 1; }

private:
    u32 m_backdropBlurFrame{};

public:

    ISpatial_DB SpatialSpace      { "Spatial obj"  };
    ISpatial_DB SpatialSpacePhysic{ "Spatial phys" };

    IGame_ObjectPool ObjectPool;
    CEnvironment* pEnvironment;
    CEnvironment& Environment() { return *pEnvironment; };
    void Prefetch();
    ILoadingScreen* m_pLoadingScreen{};
    ISoundScene* m_pSound{};
    IMainMenu* m_pMainMenu{};

    bool IsMainMenuActive() const;
    bool MainMenuActiveOrLevelNotExist() const;

    ParticleStatistics stats;

    ShadersExternalData* m_pGShaderConstants; //--#SM+#--

    const ParticleStatistics& GetStats() { return stats; }
    virtual bool OnRenderPPUI_query() { return false; }; // should return true if we want to have second function called
    virtual void OnRenderPPUI_main(){};
    virtual void OnRenderPPUI_PP(){};

    void OnEvent(EVENT E, u64 P1, u64 P2) override;

    virtual void OnAppStart();
    virtual void OnAppEnd();
    void OnAppActivate() override;
    void OnAppDeactivate() override;
    void OnFrame() override;

    // вызывается только когда изменяется тип игры
    virtual void OnGameStart();
    virtual void OnGameEnd();

    virtual void UpdateGameType(){};
    virtual void GetCurrentDof(Fvector3& dof) { dof.set(-1.4f, 0.0f, 250.f); };
    virtual void SetBaseDof(const Fvector3& /*dof*/) {};
    virtual void OnSectorChanged(IRender_Sector::sector_id_t /*sector*/) {};
    virtual void OnAssetsChanged();

    IGame_Persistent();
    virtual ~IGame_Persistent();

    // Loading
    void LoadBegin();
    void LoadEnd();
    // The loading screen before the loading's first step: what comes next may take seconds.
    void LoadShow();
    void LoadTitle(pcstr ls_title = nullptr, bool change_tip = false, shared_str map_name = nullptr);
    void LoadStage(bool draw = true);
    void LoadDraw() const;
    // A long step of the loading draws the loading screen between its parts, at most 30 times a
    // second, so what moves on it (a video, a GIF, a shader, the bar) keeps moving. Only the loading
    // thread, only between parts that leave nothing half done.
    void LoadPump() const;
    // A long step of the loading that touches neither the device nor the scripts runs on a thread of its
    // own while the loading thread keeps the loading screen drawn; outside a loading it runs right here.
    void LoadInBackground(const std::function<void()>& work) const;

    void load_draw_internal() const;
    void ShowLoadingScreen(bool show) const;

    ICF u32 GameType() { return m_game_params.m_e_game_type; };
    virtual void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert);

    // Append interface extensions to preserve existing virtual slots.
    virtual float GetScopeDofRadius() { return 0.f; }
    virtual void OnObjectsRelcaseBatch(const xr_vector<IGameObject*>& /*objects*/) {}
    virtual void OnObjectsRelcaseBatchComplete() {}
};

class IMainMenu
{
public:
    virtual ~IMainMenu(){};
    virtual void Activate(bool bActive) = 0;
    virtual bool IsActive() const = 0;
    virtual bool CanSkipSceneRendering() = 0;
    virtual void DestroyInternal(bool bForce) = 0;
    // The menu stands on a world the renderer draws under it (g_pWorld), not on a picture.
    virtual bool ShowsWorld() const { return false; }
};

extern IGame_Persistent* g_pGamePersistent;
#endif // IGame_PersistentH
