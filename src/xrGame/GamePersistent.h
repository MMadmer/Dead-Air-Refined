#ifndef GamePersistentH
#define GamePersistentH
#pragma once

#include "xrEngine/IGame_Persistent.h"
#include "player_hud_tune.h"

class Task;
class CMainMenu;
class CUICursor;
class CParticlesObject;
class CUISequencer;
class UICore;

class CGamePersistent : public IGame_Persistent
{
protected:
    using inherited = IGame_Persistent;

private:
    // ambient particles
    CParticlesObject* ambient_particles{};
    xr_flat_map<size_t, u32> ambient_sound_next_time; // max snd channels
    u32 ambient_effect_next_time{};
    u32 ambient_effect_stop_time{};

    float ambient_effect_wind_start{};
    float ambient_effect_wind_in_time{};
    float ambient_effect_wind_end{};
    float ambient_effect_wind_out_time{};
    bool ambient_effect_wind_on{};

    bool m_bPickableDOF{};

    CUISequencer* m_intro{};
    EVENT eQuickLoad;
    Fvector m_dof[4]; // 0-dest 1-current 2-from 3-original
    float m_scopeDofRadius{};
    float m_nearBlur{ 1.f }; // the share of the blur before the focus, 0 while a PDA is read in the hands

    Delegate<void()> m_intro_event;

    // hud tuner
    CHudTuner m_hudTuner;

    void start_logo_intro();
    void update_logo_intro();

    void game_loaded();
    void update_game_loaded();

    void start_game_intro();
    void update_game_intro();

#ifdef DEBUG
    u32 m_frame_counter{};
    u32 m_last_stats_frame{ u32(-2) };
#endif

    void WeathersUpdate();
    void UpdateDof();

public:
    IReader* pDemoFile{};
    u32 uTime2Change{};
    EVENT eDemoStart{};

    CGamePersistent();
    ~CGamePersistent() override;

    IGame_Level* CreateLevel() override;
    void         DestroyLevel(IGame_Level*& lvl) override;

    void PreStart(LPCSTR op) override;
    void Start(LPCSTR op) override;
    void Disconnect() override;

    void OnAppActivate() override;
    void OnAppDeactivate() override;

    void OnAppStart() override;
    void OnAppEnd() override;
    void OnGameStart() override;
    void OnGameEnd() override;

    void OnFrame() override;
    // What sounds and blurs around the player, after the thinking; with a level of the game alone.
    void UpdateAmbience();
    void OnEvent(EVENT E, u64 P1, u64 P2) override;

    void UpdateGameType() override;

    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert) override;

    bool OnRenderPPUI_query() override;
    void OnRenderPPUI_main() override;
    void OnRenderPPUI_PP() override;


    void SetPickableEffectorDOF(bool bSet);
    void SetEffectorDOF(const Fvector& needed_dof);
    void RestoreEffectorDOF();

    void GetCurrentDof(Fvector3& dof) override;
    void SetBaseDof(const Fvector3& dof) override;
    float GetScopeDofRadius() override;
    void SetScopeDofRadius(float radius);
    void OnSectorChanged(IRender_Sector::sector_id_t sector) override;
    void OnAssetsChanged() override;
    void OnObjectsRelcaseBatch(const xr_vector<IGameObject*>& objects) override;
    void OnObjectsRelcaseBatchComplete() override;

    // By reference: returning a copy ran the whole tool through its copy constructor and
    // destructor on every query - two xr_map copies each, from a dozen call sites per frame,
    // with the temporary's ~ide_tool reaching into the editor's tool registry.
    CHudTuner& GetHudTuner() { return m_hudTuner; }
};

IC CGamePersistent& GamePersistent() { return *((CGamePersistent*)g_pGamePersistent); }
#endif // GamePersistentH
