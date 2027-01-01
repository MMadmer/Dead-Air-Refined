#include "StdAfx.h"
#include "item/Grenade.h"
#include "xrPhysics/PhysicsShell.h"
#include "object/Entity.h"
#include "item/Inventory.h"
#include "object/Level.h"
#include "base/xrMessages.h"
#include "xrEngine/xr_level_controller.h"
#include "alife/xrServer_Objects_ALife.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "base/Hit.h"
#include "item/HudItem.h"
#include "item/item_events.h"
#include "object/HudSound.h"
#include "item/inventory_item.h"
#include "item/inventory_item_object.h"
#include "item/InventoryOwner.h"
#include "object/IPlayer.h"
#include "object/item_brief.h"
#include "object/PhysicsShellHolder.h"
#include "base/inventory_space.h"
#include "alife/xrServer_Object_Base.h"
#include "object/entity_alive.h"
#include "xrCore/Tuning.h"

namespace
{
// What the section of a grenade does not say, by the names it has there, and how much later one of anybody but the player
// goes off.
struct GrenadeUsual
{
    u32 grenade_remove_time; // milliseconds
    float detonation_threshold_hit;
    u32 later_of_others; // milliseconds

    void Read(const Tuning::Section& in)
    {
        in(grenade_remove_time, "grenade_remove_time");
        in(detonation_threshold_hit, "detonation_threshold_hit");
        in(later_of_others, "later_of_others");
    }
};
const Tuning::Table<GrenadeUsual> g_grenade_usual{"engine_grenade"};
} // namespace

CGrenade::CGrenade()
{
    m_destroy_callback.clear();
    m_eSoundCheckout = ESoundTypes(SOUND_TYPE_WEAPON_RECHARGING);
}

CGrenade::~CGrenade() {}
void CGrenade::Load(LPCSTR section)
{
    inherited::Load(section);
    CExplosive::Load(section);

    m_sounds.LoadSound(section, "snd_checkout", "sndCheckout", false, HudSoundUse(m_eSoundCheckout, "handling"));
    m_sounds.LoadSound(section, "snd_draw", "sndShow", true, HudSoundUse(SOUND_TYPE_WEAPON_RECHARGING, "draw"));
    m_sounds.LoadSound(section, "snd_holster", "sndHide", true, HudSoundUse(SOUND_TYPE_WEAPON_RECHARGING, "holster"));

    //////////////////////////////////////
    //время убирания оружия с уровня
    if (pSettings->line_exist(section, "grenade_remove_time"))
        m_dwGrenadeRemoveTime = pSettings->r_u32(section, "grenade_remove_time");
    else
        m_dwGrenadeRemoveTime = g_grenade_usual->grenade_remove_time;
    m_grenade_detonation_threshold_hit = READ_IF_EXISTS(
        pSettings, r_float, section, "detonation_threshold_hit", g_grenade_usual->detonation_threshold_hit);
}

void CGrenade::Hit(SHit* pHDS)
{
    if (ALife::eHitTypeExplosion == pHDS->hit_type && m_grenade_detonation_threshold_hit < pHDS->damage() &&
        CExplosive::Initiator() == u16(-1))
    {
        CExplosive::SetCurrentParentID(pHDS->who ? pHDS->who->ID() : ID());
        Destroy();
    }
    inherited::Hit(pHDS);
}

bool CGrenade::net_Spawn(CSE_Abstract* DC)
{
    m_dwGrenadeIndependencyTime = 0;
    BOOL ret = inherited::net_Spawn(DC);
    Fvector box;
    BoundingBox().getsize(box);
    float max_size = _max(_max(box.x, box.y), box.z);
    box.set(max_size, max_size, max_size);
    CExplosive::SetExplosionSize(box);
    m_thrown = false;
    return ret;
}

void CGrenade::net_Destroy()
{
    inherited::net_Destroy();
    CExplosive::net_Destroy();
}

void CGrenade::OnH_B_Independent(bool just_before_destroy)
{
    inherited::OnH_B_Independent(just_before_destroy);

    // The grenade in flight is an object of its own; the spent one in the hand is destroyed at the end of the throw.
    // An owner who dies before that would drop it as a second grenade.
    if (!just_before_destroy && m_thrown)
    {
        m_thrown = false;
        DestroyObject();
    }
}
void CGrenade::OnH_A_Independent()
{
    m_dwGrenadeIndependencyTime = Level().timeServer();
    inherited::OnH_A_Independent();
}

void CGrenade::OnH_A_Chield()
{
    m_dwGrenadeIndependencyTime = 0;
    m_dwDestroyTime = 0xffffffff;
    inherited::OnH_A_Chield();
}

void CGrenade::State(u32 state, u32 old_state)
{
    switch (state)
    {
    case eThrowStart:
    {
        Fvector C;
        Center(C);
        PlaySound("sndCheckout", C);
    }
    break;
    case eThrowEnd:
    {
        if (m_thrown)
        {
            if (m_pPhysicsShell)
                m_pPhysicsShell->Deactivate();
            xr_delete(m_pPhysicsShell);
            m_dwDestroyTime = 0xffffffff;
            PutNextToSlot();
            Msg("Destroying local grenade[%d][%d]", ID(), Device.dwFrame);
            DestroyObject();
        };
    }
    break;
    };
    inherited::State(state, old_state);
}

bool CGrenade::DropGrenade()
{
    EMissileStates grenade_state = static_cast<EMissileStates>(GetState());
    if (((grenade_state == eThrowStart) || (grenade_state == eReady) || (grenade_state == eThrow)) && (!m_thrown))
    {
        Throw();
        return m_thrown;
    }
    return false;
}

void CGrenade::DiscardState()
{
    u32 state = GetState();
    if (state == eReady || state == eThrow)
        OnStateSwitch(eIdle, state);
}

void CGrenade::OnStateSwitch(u32 state, u32 old_state)
{
    inherited::OnStateSwitch(state, old_state);

    Fvector center;
    switch (state)
    {
    case eShowing:
        Center(center);
        PlaySound("sndShow", center);
        break;
    case eHiding:
        Center(center);
        PlaySound("sndHide", center);
        break;
    }
}

void CGrenade::SendHiddenItem()
{
    // The player does not put it away in the middle of a throw: it leaves his hand when the hand lets it go.
    if (m_pInventory->OwnerActor() && (GetState() == eReady || GetState() == eThrow))
        return;

    if (GetState() == eThrow)
        Throw();
    inherited::SendHiddenItem();
}

void CGrenade::Throw()
{
    if (m_thrown)
        return;

    if (!m_fake_missile)
        return;

    CGrenade* pGrenade = smart_cast<CGrenade*>(m_fake_missile.get());
    VERIFY(pGrenade);

    u32 destroyTime = m_dwDestroyTimeMax;
    if (!m_pInventory->OwnerActor())
        destroyTime += g_grenade_usual->later_of_others;

    if (pGrenade)
    {
        pGrenade->set_destroy_time(destroyTime);
        //установить ID того кто кинул гранату
        pGrenade->SetInitiator(H_Parent()->ID());
    }
    inherited::Throw();
    m_fake_missile->processing_activate(); //@sliph
    m_thrown = true;
    item_events::grenade_thrown(m_fake_missile.get(), H_Parent());
}

void CGrenade::Destroy()
{
    // Generate Expode event
    Fvector normal;

    if (m_destroy_callback && g_objects.holds(m_destroy_callback_of))
        m_destroy_callback(this);
    m_destroy_callback.clear();

    FindNormal(normal);
    CExplosive::GenExplodeEvent(Position(), normal);
}

bool CGrenade::Useful() const
{
    bool res = (/* !m_throw && */ m_dwDestroyTime == 0xffffffff && CExplosive::Useful() &&
        TestServerFlag(CSE_ALifeObject::flCanSave));

    return res;
}

void CGrenade::OnEvent(const GameEvent& event)
{
    inherited::OnEvent(event);
    CExplosive::OnEvent(event);
}

void CGrenade::PutNextToSlot()
{
    VERIFY(!getDestroy());
    //выкинуть гранату из инвентаря
    if (m_pInventory)
    {
        m_pInventory->Ruck(this);

        Level().Post({ GEG_PLAYER_ITEM2RUCK, H_Parent()->ID(), GameEvent::Object{ ID() } });
    }
    else
        Msg("! PutNextToSlot : m_pInventory = NULL [%d][%d]", ID(), Device.dwFrame);

    if (smart_cast<CInventoryOwner*>(H_Parent()) && m_pInventory)
    {
        CGrenade* pNext = smart_cast<CGrenade*>(m_pInventory->Same(this, true));
        if (!pNext)
        {
            if (const PIItem other = m_pInventory->GrenadeInRuck(BaseSlot(), this))
                pNext = other->cast_grenade();
        }

        VERIFY(pNext != this);

        if (!m_pInventory->OwnerActor() && pNext && m_pInventory->Slot(pNext->BaseSlot(), pNext))
        {
            const GameEvent::ItemToSlot to_slot{ pNext->ID(), pNext->BaseSlot() };
            Level().Post({ GEG_PLAYER_ITEM2SLOT, pNext->H_Parent()->ID(), to_slot });
            m_pInventory->SetActiveSlot(pNext->BaseSlot());
        }
        m_thrown = false;
    }
}

void CGrenade::OnAnimationEnd(u32 state)
{
    switch (state)
    {
    case eThrowEnd: SwitchState(eHidden); break;
    default: inherited::OnAnimationEnd(state);
    }
}

void CGrenade::UpdateCL()
{
    inherited::UpdateCL();
    CExplosive::UpdateCL();

}

bool CGrenade::Action(u16 cmd, u32 flags)
{
    if (inherited::Action(cmd, flags))
        return true;

    switch (cmd)
    {
    //переключение типа гранаты
    case kWPN_NEXT:
    {
        if (flags & CMD_START)
        {
            if (m_pInventory)
                m_pInventory->ActivateNextGrenadeDeffered();
        }
        return true;
    };
    }
    return false;
}

bool CGrenade::NeedToDestroyObject() const
{
    return false;
}

ALife::_TIME_ID CGrenade::TimePassedAfterIndependant() const
{
    if (!H_Parent() && m_dwGrenadeIndependencyTime != 0)
        return Level().timeServer() - m_dwGrenadeIndependencyTime;
    else
        return 0;
}

bool CGrenade::UsedAI_Locations()
{
    return inherited::UsedAI_Locations(); // m_dwDestroyTime == 0xffffffff;
}

void CGrenade::DeactivateItem()
{
    // Drop grenade if primed
    StopCurrentAnimWithoutCallback();
    if (!GetTmpPreDestroy() && (GetState() == eThrowStart || GetState() == eReady || GetState() == eThrow))
    {
        if (m_fake_missile)
        {
            CGrenade* pGrenade = smart_cast<CGrenade*>(m_fake_missile.get());
            if (pGrenade)
            {
                if (IPlayer* const player = m_pInventory->OwnerActor(); player && !player->body().g_Alive())
                {
                    m_constpower = false;
                    m_fThrowForce = 0;
                }
                Throw();
            };
        };
    };

    inherited::DeactivateItem();
}

ItemBrief CGrenade::Brief() const
{
    VERIFY(m_pInventory);
    ItemBrief brief;
    brief.icon = cNameSect();
    brief.rounds = m_pInventory->dwfGetSameItemCount(cNameSect(), true);
    return brief;
}
