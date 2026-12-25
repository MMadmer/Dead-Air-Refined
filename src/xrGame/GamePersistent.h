#ifndef GamePersistentH
#define GamePersistentH
#pragma once

#include "xrEngine/Feel_Touch.h"
#include "xrEngine/IGame_Persistent.h"

#include "xrEngine/Feel_Touch.h"
#include "xrEngine/IGame_Persistent.h"

#include "xrEngine/Feel_Touch.h"
#include "xrEngine/IGame_Persistent.h"

#include "xrEngine/Feel_Touch.h"
#include "xrEngine/IGame_Persistent.h"

#include "xrEngine/Feel_Touch.h"
#include "xrEngine/IGame_Persistent.h"

#include "xrEngine/IGame_Persistent.h"

class IGame_Level;

#include "xrEngine/IGame_Persistent.h"

class Task;
class CHudTuner;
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

    bool m_bPickableDOF{};

    CUISequencer* m_intro{};
    EVENT eQuickLoad;
    Fvector m_dof[4]; // 0-dest 1-current 2-from 3-original
    float m_scopeDofRadius{};
    float m_nearBlur{ 1.f }; // the share of the blur before the focus, 0 while a PDA is read in the hands

    Delegate<void()> m_intro_event;

    // hud tuner
    xr_unique_ptr<CHudTuner> m_hudTuner;

    void start_logo_intro();
    void update_logo_intro();

    void game_loaded();
    void update_game_loaded();

    void start_game_intro();
    void update_game_intro();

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

    // The hands stand still under the tool that places what they hold.
    [[nodiscard]] bool IsTuningHud() const;
};

IC CGamePersistent& GamePersistent() { return *((CGamePersistent*)g_pGamePersistent); }
#endif // GamePersistentH
