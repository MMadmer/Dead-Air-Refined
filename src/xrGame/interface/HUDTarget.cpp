#include "StdAfx.h"
#include "interface/HUDTarget.h"
#include "interface/HUDManager.h"

#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/CustomHUD.h"
#include "xrEngine/GameFont.h"
#include "object/Entity.h"
#include "object/Level.h"
#include "xrEngine/IGame_Persistent.h"

#include "xrUICore/ui_base.h"
#include "item/InventoryOwner.h"
#include "object/relation_registry.h"
#include "object/character_info.h"

#include "object/entity_alive.h"

#include "item/inventory_item.h"

#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/parts/unseen.h"
#include "base/factions.h"
#include "object/GameObject.h"
#include "xrEngine/IGame_Level.h"
#include "base/alife_space.h"
#include "base/inventory_space.h"
#include "xrUICore/FontManager/FontManager.h"

namespace detail::hud_target
{
static constexpr auto C_DEFAULT = color_rgba(0xff, 0xff, 0xff, 0x80);

static constexpr auto SHOW_INFO_SPEED = 0.5f;
static constexpr auto HIDE_INFO_SPEED = 10.f;

static constexpr u32 C_ON_ENEMY   = color_rgba(0xff, 0, 0, 0x80);
static constexpr u32 C_ON_NEUTRAL = color_rgba(0xff, 0xff, 0x80, 0x80);
static constexpr u32 C_ON_FRIEND  = color_rgba(0, 0xff, 0, 0x80);
}

CHUDTarget::CHUDTarget()
{
    fuzzyShowInfo = 0.f;
    Load();
    m_bShowCrosshair = false;
}

CHUDTarget::~CHUDTarget() {}
void CHUDTarget::Load() { HUDCrosshair.Load(); }
void CHUDTarget::ShowCrosshair(bool b) { m_bShowCrosshair = b; }

extern std::atomic<bool> g_bRendering;
void CHUDTarget::Render()
{
    using namespace ::detail::hud_target;

    BOOL b_do_rendering = (psHUD_Flags.is(HUD_CROSSHAIR | HUD_CROSSHAIR_RT | HUD_CROSSHAIR_RT2));

    if (!b_do_rendering)
        return;

    VERIFY(g_bRendering);

    IGameObject* O = Level().CurrentEntity();
    if (!O)
        return;
    CEntity* E = smart_cast<CEntity*>(O);
    if (!E)
        return;

    const collide::rq_result seen = HUD().GetCurrentRayQuery();
    // Render cursor
    u32 C = C_DEFAULT;

    CGameFont* F = UI().Font().pFontGraffiti19Russian;
    F->SetAligment(CGameFont::alCenter);
    F->OutSetI(0.f, 0.05f);

    if (psHUD_Flags.test(HUD_CROSSHAIR_DIST))
        F->OutSkip();

    if (psHUD_Flags.test(HUD_INFO))
    {
        IGameObject* const pointed = seen.O;
        const CEntityAlive* pointedEntity = smart_cast<CEntityAlive*>(pointed);
        const bool isGhost = pointedEntity && pointedEntity->IsGhost();
        const CBaseMonster* const creature = pointed ? pointed->cast_base_monster() : nullptr;

        if (pointed && (pointed->getVisible() || (creature && creature->part<Unseen>())) && !isGhost)
        {
            CEntityAlive* E = smart_cast<CEntityAlive*>(pointed);
            CEntityAlive* pCurEnt = smart_cast<CEntityAlive*>(Level().CurrentEntity());
            PIItem l_pI = smart_cast<PIItem>(pointed);

            CInventoryOwner* our_inv_owner = smart_cast<CInventoryOwner*>(pCurEnt);

            if (E && E->g_Alive() && E->cast_base_monster() && !E->IsGhost())
            {
                C = C_ON_ENEMY;
            }
            else if (E && E->g_Alive() && !E->cast_base_monster() && !E->IsGhost())
            {
                CInventoryOwner* others_inv_owner = smart_cast<CInventoryOwner*>(E);

                if (our_inv_owner && others_inv_owner)
                {
                    switch (RELATION_REGISTRY().GetRelationType(others_inv_owner, our_inv_owner))
                    {
                    case ALife::eRelationTypeEnemy: C = C_ON_ENEMY; break;
                    case ALife::eRelationTypeNeutral: C = C_ON_NEUTRAL; break;
                    case ALife::eRelationTypeFriend: C = C_ON_FRIEND; break;
                    default: break;
                    }

                    if (fuzzyShowInfo > 0.5f)
                    {
                        F->SetColor(subst_alpha(C, u8(iFloor(255.f * (fuzzyShowInfo - 0.5f) * 2.f))));
                        F->OutNext("%s", StringTable().translate(others_inv_owner->Name()).c_str());
                        F->OutNext("%s", StringTable().translate(others_inv_owner->CharacterInfo().Community().id()).c_str());
                    }
                }

                fuzzyShowInfo += SHOW_INFO_SPEED * Device.fTimeDelta;
            }
            else if (l_pI && our_inv_owner && seen.range < 2.0f * 2.0f)
            {
                if (fuzzyShowInfo > 0.5f && l_pI->NameItem())
                {
                    F->SetColor(subst_alpha(C, u8(iFloor(255.f * (fuzzyShowInfo - 0.5f) * 2.f))));
                    F->OutNext("%s", l_pI->NameItem());
                }
                fuzzyShowInfo += SHOW_INFO_SPEED * Device.fTimeDelta;
            };
        }
        else
        {
            fuzzyShowInfo -= HIDE_INFO_SPEED * Device.fTimeDelta;
        }
        clamp(fuzzyShowInfo, 0.f, 1.f);
    }

    if (psHUD_Flags.test(HUD_CROSSHAIR_DIST))
    {
        F->OutSetI(0.f, 0.05f);
        F->SetColor(C);
        F->OutNext("%4.1f", seen.range);
    }

    if (m_bShowCrosshair)
    {
        //отрендерить прицел
        HUDCrosshair.cross_color = C;
        HUDCrosshair.OnRender();
    }
}
