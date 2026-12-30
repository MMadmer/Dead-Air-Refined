#pragma once

#include "xrEngine/CustomHUD.h"
#include "object/Level.h"
#include "xrUICore/Paint/UICanvas.h"
#include "xrEngine/IGame_Level.h"

class CUIStatic;

class CGameUI;
namespace collide { struct rq_result; }

class CHUDManager final : public CCustomHUD
{
    CGameUI* pUIGame{};
    class CUIStatic* m_pda_rt_dbg{}; // 3D PDA: lazy fullscreen blit of $user$ui (pda3d_dbg 2)
    // The device in the player's hands: what its window drew, and what its screen was last drawn from.
    UISurface m_pda_surface;
    u32 m_pda_look{}, m_pda_moves{};
    Fvector2 m_pda_cursor{};
    bool m_pda_over{}; // a hint or an open list lay over the window

    bool b_online{};
    SceneParts m_body_parts, m_hands_parts; // of this frame
    bool m_hands_among_things{};

public:
    CHUDManager();
    ~CHUDManager() override;
    void OnEvent(EVENT E, u64 P1, u64 P2) override;

    void Tell_Scene(bool actor_shadow) override;
    std::span<const ScenePart> Body_Parts() const override { return m_body_parts.all(); }
    std::span<const ScenePart> Hands_Parts() const override { return m_hands_parts.all(); }
    bool Hands_Among_Things() const override { return m_hands_among_things; }
    std::span<const ScenePart> Actor_Shadow_Parts() const override;
    std::span<const ScenePart> Actor_Shadow_Parts(const Fvector& source, bool carried_light) const override;
    void OnFrame() override;

    virtual void RenderUI();

    CGameUI* GetGameUI() { return pUIGame; }
    void UpdateGameUI();

    // What the player's crosshair points at (InteractionFocus): of this frame once his camera is set.
    collide::rq_result GetCurrentRayQuery() const;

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
