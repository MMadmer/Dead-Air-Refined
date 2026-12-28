#pragma once
#ifndef IGame_PersistentH
#define IGame_PersistentH

#include "gametype_chooser.h"

#include "xrCommon/xr_set.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/Threading/Lock.hpp"

#include "xrCore/xr_trims.h"

#include "xrCDB/ISpatial.h"

#include "pure.h"
#include "EngineAPI.h"
#include "IGame_ObjectPool.h"
#include "Load/LoadGraph.h"
#include "ShadersExternalData.h" //--#SM+#--

class IGame_Level;
class IGameObject;
class IRenderVisual;
class ILoadingScreen;
class IMainMenu;
class CPS_Instance;
class EffectStage;
//-----------------------------------------------------------------------------------------------------------
class IGame_Persistent :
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
    struct params
    {
        string256 m_game_or_spawn;
        string256 m_game_type;
        string256 m_alife;
        string256 m_new_or_load;
        EGameIDs m_e_game_type{};

        // In the order of the command line.
        static constexpr string256 params::* WORDS[]{
            &params::m_game_or_spawn, &params::m_game_type, &params::m_alife, &params::m_new_or_load};

        params() { reset(); }
        void reset()
        {
            for (const auto word : WORDS)
                xr_strcpy(this->*word, "");
        }
        void parse_cmd_line(pcstr cmd_line)
        {
            reset();
            const int n = _min(int(std::size(WORDS)), _GetItemCount(cmd_line, '/'));
            for (int i = 0; i < n; ++i)
            {
                string256& word = this->*WORDS[i];
                _GetItem(cmd_line, i, word, '/');
                xr_strlwr(word);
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

    // The effects' stage of a frame, after the simulation and the camera and before the picture: what the game asked of
    // them is done, they take their steps on all threads, and what is seen of them goes to the renderer.
    void UpdateParticles();
    bool HasEffects() const { return m_effects != nullptr; }
    EffectStage& Effects() const { return *m_effects; }

private:
    xr_vector<CPS_Instance*> ps_frame; // the systems of the stage that runs
    std::unique_ptr<EffectStage> m_effects; // between OnAppStart and OnAppEnd
    u32 m_effects_time{};                   // when they had their last stage
    EVENT eStart;
    EVENT eStartLoad;
    EVENT eDisconnect;

    u32 ll_dwReference{};
    int load_stage{};
    int max_load_stage{};
    CTimer phase_timer;

    bool loaded{};
    xray::load::Graph m_loading;
    // The loading screen: when it was drawn last (da_media_time), and the frames of it between the steps
    mutable u32 m_load_drawn{};
    mutable u32 m_load_pumps{};
    mutable u32 m_load_pump_ms{};

    void LoadPump() const;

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
    // The level's name as its folder has it, from the moment the level is set.
    [[nodiscard]] shared_str Level_Name() const;

public:
    virtual IGame_Level* CreateLevel() { return nullptr; }
    virtual void         DestroyLevel([[maybe_unused]] IGame_Level*& lvl) { VERIFY(!lvl); }

    virtual void PreStart(pcstr op);
    virtual void Start(pcstr op);
    virtual void Disconnect();
    // The level goes, whole or half loaded, with what still loads of it. False when there is none.
    bool LeaveLevel();

    // A window over the main menu, and the wheel of weapons, ask every frame they are up for the level under them blurred
    // (shaders\r3\da_menu_blur.h), by a share of it; a frame that did not ask leaves it sharp.
    void AskBackdropBlur(u32 frame, float share = 1.f)
    {
        m_backdropBlurFrame = frame;
        m_backdropBlur = share;
    }
    [[nodiscard]]
    float BackdropBlur(u32 frame) const { return m_backdropBlurFrame && frame - m_backdropBlurFrame <= 1 ? m_backdropBlur : 0.f; }

private:
    u32 m_backdropBlurFrame{};
    float m_backdropBlur{};

public:

    SpatialIndex SpatialSpace{ "Spatial objects" };

    IGame_ObjectPool ObjectPool;
    std::unique_ptr<IEnvironment> pEnvironment;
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
    virtual void OnFrame();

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
    // The steps of the level that is being loaded (docs/dead-air/ENGINE_ARCHITECTURE.md, "Loading a level"): an empty
    // table with its mark below, for whoever makes the level to fill; then the start, and the steps of the main line, of
    // which the frame loop does those up to the next rest. LoadRun does them all.
    [[nodiscard]] xray::load::Graph& LoadPlan();
    void LoadStart();
    void LoadAdvance();
    void LoadRun();
    [[nodiscard]] xray::load::Graph& Loading() { return m_loading; }
    // Level_Set reaches it: `$level$` is the level's folder, and it is known which modules change the level.
    static constexpr pcstr LEVEL_KNOWN = "the level is known";

    void LoadBegin();
    void LoadEnd();
    // The precache's frames are over: the player sees the level.
    void LoadShown();
    // The loading screen before the loading's first step: what comes next may take seconds.
    void LoadShow();
    void LoadTitle(pcstr ls_title = nullptr, bool change_tip = false, shared_str map_name = nullptr);
    void LoadStage(bool draw = true);
    void LoadDraw() const;

    void load_draw_internal() const;
    void ShowLoadingScreen(bool show) const;

    ICF u32 GameType() { return m_game_params.m_e_game_type; };
    virtual void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert);

    // Append interface extensions to preserve existing virtual slots.
    virtual float GetScopeDofRadius() { return 0.f; }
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
