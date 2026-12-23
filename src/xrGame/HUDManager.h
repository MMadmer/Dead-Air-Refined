#pragma once

#include "xrEngine/CustomHUD.h"
#include "HitMarker.h"
#include "ui/UIDamageIndicator.h"

class CHUDTarget;
class CGameUI;
namespace collide { struct rq_result; }

class CHUDManager final : public CCustomHUD
{
    Lock render_lock{}; // TODO: I believe this can be avoided, need to think more about it
    CGameUI* pUIGame{};
    CHitMarker HitMarker;
    CDamageIndicator m_damageIndicator;
    CHUDTarget* m_pHUDTarget;
    class CUIStatic* m_pda_rt_dbg{}; // 3D PDA: lazy fullscreen blit of $user$ui (pda3d_dbg 2)
    bool b_online{};

public:
    CHUDManager();
    ~CHUDManager() override;
    void OnEvent(EVENT E, u64 P1, u64 P2) override;

    void Render_First(u32 context_id) override;
    void Render_Last(u32 context_id) override;
    void Render_Shadow(u32 context_id) override;
    void Update_Actor_Shadow(bool enabled) override;
    void Render_Actor_Shadow(u32 context_id, const Fvector& source, bool carried_light) override;
    void Actor_Shadow_Casters(xr_vector<std::pair<IRenderVisual*, Fmatrix>>& out) override;
    void OnFrame() override;

    virtual void RenderUI();

    CGameUI* GetGameUI() { return pUIGame; }
    void UpdateGameUI();
    void HitMarked(const Fvector& dir);
    // a hit that took `lost` of the health came from the world direction `from`
    void DamageMarked(const Fvector& from, float lost) { m_damageIndicator.Add(from, lost); }
    bool AddGrenade_ForMark(CGrenade* grn);
    void Update_GrenadeView(Fvector& pos_actor);
    void net_Relcase(IGameObject* obj) override;

    //текущий предмет на который смотрит HUD
    collide::rq_result& GetCurrentRayQuery();

    //устанвка внешнего вида прицела в зависимости от текущей дисперсии
    void SetCrosshairDisp(float dispf, float disps = 0.f);
#ifdef DEBUG
    void SetFirstBulletCrosshairDisp(float fbdispf);
#endif
    void ShowCrosshair(bool show);

    void SetHitmarkType(LPCSTR tex_name);
    void SetGrenadeMarkType(LPCSTR tex_name);

    void OnUIReset() override;

    void Load() override;
    void OnDisconnected() override;
    void OnConnected() override;

    void RenderActiveItemUI() override;
    bool RenderActiveItemUIQuery() override;

    // 3D PDA: the UI->texture pass (see CCustomHUD for the contract).
    bool RenderPdaScreenUIQuery() override;
    bool RenderPdaScreenUI() override;

    // Lain: added
    void SetRenderable(bool renderable) { psHUD_Flags.set(HUD_DRAW_RT2, renderable); }
};

IC CHUDManager& HUD() { return *static_cast<CHUDManager*>(Level().pHUD); }
