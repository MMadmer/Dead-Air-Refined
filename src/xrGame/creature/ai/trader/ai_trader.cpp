////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_trader.cpp
//	Created 	: 13.05.2002
//  Modified 	: 13.05.2002
//	Author		: Jim
//	Description : AI Behaviour for monster "Trader"
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/ai/trader/ai_trader.h"
#include "creature/script_entity_action.h"
#include "item/Inventory.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "object/relation_registry.h"
#include "Common/object_broker.h"
#include "creature/sound_player.h"
#include "object/Level.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrEngine/game_object_space.h"
#include "creature/ai/trader/trader_animation.h"
#include "alife/ai_trace.h"
#include "base/clsid_game.h"
#include "base/combat/WeaponMount.h"
#include "object/Entity.h"
#include "base/game_event.h"
#include "item/inventory_item.h"
#include "object/PhysicsShellHolder.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "object/human_bones.h"

namespace
{
// configs\engine\trader.ltx
struct TraderData
{
    float looks_within;    // metres
    float turns_head;      // radians
    Ivector2 thinks_every; // ms
    float fov, range;

    void Read(const Tuning::Section& in)
    {
        in(looks_within, "looks_within");
        in(turns_head, "turns_head", 0.f);
        in(thinks_every, "thinks_every", 1, type_max<s32>);
        in(fov, "fov");
        in(range, "range");
        turns_head = deg2rad(turns_head);
    }
};
const Tuning::Table<TraderData> g_trader{"engine_trader"};
} // namespace

float CAI_Trader::ffGetFov() const { return g_trader->fov; }
float CAI_Trader::ffGetRange() const { return g_trader->range; }

CAI_Trader::CAI_Trader() { AnimMan = xr_new<CTraderAnimation>(this); }
CAI_Trader::~CAI_Trader()
{
    xr_delete(m_sound_player);
    xr_delete(AnimMan);
}

void CAI_Trader::Load(LPCSTR section)
{
    //	setEnabled						(FALSE);
    inherited::Load(section);

    SetfHealth(pSettings->r_float(section, "Health"));

    float max_weight = pSettings->r_float(section, "max_item_mass");
    inventory().SetMaxWeight(max_weight * 1000);
}

void CAI_Trader::reinit()
{
    CScriptEntity::reinit();
    CEntityAlive::reinit();
    CInventoryOwner::reinit();
    sound().reinit();
    animation().reinit();
}

void CAI_Trader::reload(LPCSTR section)
{
    CEntityAlive::reload(section);
    CInventoryOwner::reload(section);
    sound().reload(section);
}

bool CAI_Trader::bfAssignSound(CScriptEntityAction* tpEntityAction)
{
    if (!CScriptEntity::bfAssignSound(tpEntityAction))
    {
        return false;
    }

    return true;
}

//////////////////////////////////////////////////////////////////////////
// Look At Actor
//////////////////////////////////////////////////////////////////////////
void CAI_Trader::LookAtActor()
{
    Fmatrix turn = Fidentity;
    const IGameObject* actor = Level().CurrentEntity();
    if (actor && actor->Position().distance_to(Position()) <= g_trader->looks_within)
    {
        float yaw, pitch;
        Fvector().sub(actor->Position(), Position()).getHP(yaw, pitch);

        float h, p, b;
        XFORM().getHPB(h, p, b);
        const float aside = angle_normalize_signed(yaw - h);
        turn.setHPB(0.f, std::clamp(aside, -g_trader->turns_head, g_trader->turns_head), 0.f);
    }
    smart_cast<IKinematics*>(Visual())->SetLayer(m_head_turn, turn);
}

//////////////////////////////////////////////////////////////////////////

bool CAI_Trader::net_Spawn(CSE_Abstract* DC)
{
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeTrader* l_tpTrader = smart_cast<CSE_ALifeTrader*>(e);
    R_ASSERT(l_tpTrader);

    //проспавнить PDA у InventoryOwner
    if (!CInventoryOwner::net_Spawn(DC))
        return (FALSE);

    if (!inherited::net_Spawn(DC) || !CScriptEntity::net_Spawn(DC))
        return (FALSE);

    setVisible(TRUE);
    setEnabled(TRUE);

    set_money(l_tpTrader->m_dwMoney, false);

    IKinematics* model = smart_cast<IKinematics*>(Visual());
    m_head_turn = model->AddLayer({.bone = model->LL_BoneID(g_human_bones->head), .kind = poses::LayerKind::BoneTurn});

    shedule.t_min = g_trader->thinks_every.x;
    shedule.t_max = g_trader->thinks_every.y;

    return (TRUE);
}

void CAI_Trader::net_Export(NET_Packet& P)
{

}

void CAI_Trader::OnEvent(const GameEvent& event)
{
    inherited::OnEvent(event);
    CInventoryOwner::OnEvent(event);

    switch (event.type)
    {
    case GE_TRADE_BUY:
    case GE_OWNERSHIP_TAKE:
    {
        IGameObject* Obj = Level().Objects.net_Find(event.as<GameEvent::Object>().id);
        if (inventory().CanTakeItem(smart_cast<CInventoryItem*>(Obj)))
        {
            Obj->H_SetParent(this);
            inventory().Take(smart_cast<CGameObject*>(Obj), false, false);
        }
        else
        {
            Level().Post({ GE_OWNERSHIP_REJECT, ID(), GameEvent::Release{ Obj->ID() } });
        }
        break;
    }
    case GE_TRADE_SELL:
    case GE_OWNERSHIP_REJECT:
    {
        const auto& [id, just_before_destroy, position] = event.as<GameEvent::Release>();
        IGameObject* Obj = Level().Objects.net_Find(id);
        bool dont_create_shell = (event.type == GE_TRADE_SELL) || just_before_destroy;

        Obj->SetTmpPreDestroy(just_before_destroy);
        inventory().DropItem(smart_cast<CGameObject*>(Obj), just_before_destroy, dont_create_shell);
    }
    break;
    }
}

void CAI_Trader::feel_touch_new(IGameObject* O)
{
    if (!g_Alive())
        return;

    // Now, test for game specific logical objects to minimize traffic
    CInventoryItem* I = smart_cast<CInventoryItem*>(O);

    if (I && I->useful_for_NPC())
    {
        Msg("Taking item %s!", I->object().cName().c_str());
        Level().Post({ GE_OWNERSHIP_TAKE, ID(), GameEvent::Object{ I->object().ID() } });
    }
}

void CAI_Trader::DropItemSendMessage(IGameObject* O)
{
    if (!O || !O->H_Parent() || (this != O->H_Parent()))
        return;

    Msg("Dropping item!");
    // We doesn't have similar weapon - pick up it
    Level().Post({ GE_OWNERSHIP_REJECT, ID(), GameEvent::Release{ O->ID() } });
}

void CAI_Trader::shedule_Update(u32 dt)
{
    const AiTrace::Update update(ID(), AiTrace::Work::Schedule);
    inherited::shedule_Update(dt);
    UpdateInventoryOwner(dt);

    if (GetScriptControl())
        ProcessScripts();
    else
        Think();
}

void CAI_Trader::g_WeaponBones(int& L, int& R1, int& R2)
{
    IKinematics* V = smart_cast<IKinematics*>(Visual());
    R1 = V->LL_BoneID(g_human_bones->right_hand);
    R2 = V->LL_BoneID(g_human_bones->right_finger);
    L = V->LL_BoneID(g_human_bones->left_finger);
}

combat::Line CAI_Trader::line_of_fire(const Fvector&)
{
    combat::Line line;
    Center(line.position);
    return line;
}

void CAI_Trader::Think() {}
void CAI_Trader::Die(IGameObject* who) { inherited::Die(who); }
void CAI_Trader::net_Destroy()
{
    inherited::net_Destroy();
    CScriptEntity::net_Destroy();
}

void CAI_Trader::UpdateCL()
{
    const AiTrace::Update update(ID(), AiTrace::Work::Frame);
    inherited::UpdateCL();
    sound().update(Device.fTimeDelta);

    if (!GetScriptControl() && !bfScriptAnimation())
        animation().update_frame();
    LookAtActor();
}

bool CAI_Trader::UsedAI_Locations() { return (TRUE); }
////////////////////////////////////////////////////////////////////////////////////////////

bool CAI_Trader::can_attach(const CInventoryItem* inventory_item) const { return false; }
bool CAI_Trader::use_bolts() const { return false; }
void CAI_Trader::spawn_supplies()
{
    inherited::spawn_supplies();
    CInventoryOwner::spawn_supplies();
}

void CAI_Trader::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    CInventoryOwner::save(output_packet);
}
void CAI_Trader::load(IReader& input_packet)
{
    inherited::load(input_packet);
    CInventoryOwner::load(input_packet);
}

ALife::ERelationType CAI_Trader::tfGetRelationType(const CEntityAlive* tpEntityAlive) const
{
    const CInventoryOwner* pOtherIO = smart_cast<const CInventoryOwner*>(tpEntityAlive);

    ALife::ERelationType relation = ALife::eRelationTypeDummy;

    if (pOtherIO && !(const_cast<CEntityAlive*>(tpEntityAlive)->cast_base_monster()))
        relation = RELATION_REGISTRY().GetRelationType(static_cast<const CInventoryOwner*>(this), pOtherIO);

    if (ALife::eRelationTypeDummy != relation)
        return relation;
    else
        return inherited::tfGetRelationType(tpEntityAlive);
}

IFactoryObject* CAI_Trader::_construct()
{
    m_sound_player = xr_new<CSoundPlayer>(this);

    CEntityAlive::_construct();
    CInventoryOwner::_construct();
    CScriptEntity::_construct();

    return (this);
}

bool CAI_Trader::AllowItemToTrade(CInventoryItem const* item, const SInvItemPlace& place) const
{
    if (!g_Alive())
        return true;

    if (item->object().CLS_ID == CLSID_DEVICE_PDA)
        return false;

    return (CInventoryOwner::AllowItemToTrade(item, place));
}

bool CAI_Trader::say(const pcstr sound)
{
    animation().external_sound_start(sound);
    return true;
}
bool CAI_Trader::stop_saying()
{
    animation().external_sound_stop();
    return true;
}
