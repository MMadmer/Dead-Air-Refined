#include "pch_script.h"
#include "player/Actor.h"
#include "level/Actor_Flags.h"
#include "item/Inventory.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "xrEngine/CustomHUD.h"

#include "item/ActorEffector.h"

#include "xrPhysics/IPHWorld.h"
#include "object/Level.h"
#include "xrEngine/xr_level_controller.h"
#include "alife/alife_registry_wrappers.h"
#include "Include/xrRender/Kinematics.h"
#include "object/client_spawn_manager.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/struck_body.h"
#include "item/CustomOutfit.h"
#include "item/ActorBackpack.h"
#include "player/da_pda3d.h"

#include "base/actor_anim_defs.h"

#include "level/map_manager.h"
#include "xrEngine/game_object_space.h"
#include "object/seats/Seat.h"
#include "player/actor_statistic_mgr.h"
#include "xrEngine/xr_collide_form.h"
#include "base/actor_defs.h"
#include "alife/alife_registry_wrapper.h"
#include "item/attachment_owner.h"
#include "object/damage_manager.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "object/PHMovementControl.h"
#include "object/PhysicsShellHolder.h"
#include "player/Adrenaline.h"
#include "player/LessonsTold.h"
#include "player/named_boosters.h"
#include "item/HandsDirector.h"
#include "item/HandsHold.h"
#include "player/PdaInHands.h"
#include "player/QuickSlots.h"
#include "player/PlayerMovement.h"
#include "object/seats/SeatDef.h"
#include "object/seats/SeatOccupant.h"
#include "player/PlayerData.h"
#include "player/step_manager.h"
#include "xrEngine/IGame_Level.h"
#include "base/alife_space.h"
#include "base/inventory_space.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"

CActor* g_actor = nullptr;

CActor* Actor()
{
    VERIFY(g_actor);
    return (g_actor);
};

//--------------------------------------------------------------------
void CActor::net_Export(NET_Packet& P) // export to server
{
    // CSE_ALifeCreatureAbstract
    u8 flags = 0;
    P.w_float(GetfHealth());
    P.w_u32(Level().timeServer());
    P.w_u8(flags);
    // Nobody comes back into the world on top of a fence: who is over one is where he has begun.
    const Fvector p = m_act.kind == ParkourAct::Kind::Obstacle ? m_act.from.c : Position();
    P.w_vec3(p);

    P.w_float /*w_angle8*/ (angle_normalize(r_model_yaw)); // Device.vCameraDirection.getH());//
    P.w_float /*w_angle8*/ (angle_normalize(unaffected_r_torso.yaw)); //(r_torso.yaw);
    P.w_float /*w_angle8*/ (angle_normalize(unaffected_r_torso.pitch)); //(r_torso.pitch);
    P.w_float /*w_angle8*/ (angle_normalize(unaffected_r_torso.roll)); //(r_torso.roll);
    P.w_u8(u8(g_Team()));
    P.w_u8(u8(g_Squad()));
    P.w_u8(u8(g_Group()));

    // CSE_ALifeCreatureActor

    u16 ms = (u16)(MovingState() & 0x0000ffff);
    P.w_u16(u16(ms));
    P.w_sdir(NET_SavedAccel);
    Fvector v = character_physics_support()->movement()->GetVelocity();
    P.w_sdir(v); // m_PhysicMovementControl.GetVelocity());
    //	P.w_float_q16		(fArmor,-500,1000);
    P.w_float(g_Radiation());

    P.w_u8(u8(inventory().GetActiveSlot()));
    P.w_u16(0); // bones of a ragdoll: the server keeps none
}

bool CActor::net_Spawn(CSE_Abstract* DC)
{
    m_saved_vehicle = ALife::_OBJECT_ID(-1);
    m_feel_touch_characters = 0;
    m_snd_noise = 0.0f;
    m_sndShockEffector = nullptr;
    if (m_pPhysicsShell)
    {
        m_pPhysicsShell->Deactivate();
        xr_delete(m_pPhysicsShell);
    };
    // force actor to be local on server client
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeCreatureActor* E = smart_cast<CSE_ALifeCreatureActor*>(e);
    E->s_flags.set(M_SPAWN_OBJECT_LOCAL, TRUE);

    if (TRUE == E->s_flags.test(M_SPAWN_OBJECT_LOCAL) && TRUE == E->s_flags.is(M_SPAWN_OBJECT_ASPLAYER))
    {
        g_actor = this;
        // A fresh actor life (savegame load, level change, respawn): drop every 3D PDA
        // session flag - the remembered hands, the interference ramp, the boot window.
        // Nothing from the previous life may leak into this one.
        da_pda3d::reset();
        // The scene input gate belongs to a scene, and a scene does not survive this. It is a
        // plain global with the lifetime of the PROCESS - nothing in the engine ever cleared it -
        // so a script scene that was cut short before its own release left the player able to
        // walk and look and do nothing else, and reloading the save did not help because the
        // save never held it. Whatever set it is long gone by here.
        extern bool g_da_block_all_except_movement;
        g_da_block_all_except_movement = false;
    }

    // motions
    m_bAnimTorsoPlayed = false;
    m_current_legs_blend = {};
    m_current_legs.invalidate();
    m_current_torso.invalidate();
    m_current_head.invalidate();
    //-------------------------------------
    // инициализация реестров, используемых актером
    encyclopedia_registry->registry().init(ID());
    game_news_registry->registry().init(ID());

    if (!CInventoryOwner::net_Spawn(DC))
        return false;
    if (!inherited::net_Spawn(DC))
        return false;

    m_adrenaline.take_from_save(*this, DC->ID);
    m_lessons = std::make_unique<LessonsTold>(ID(), cNameSect().c_str());
    m_quick_slots = std::make_unique<QuickSlots>(ID(), cNameSect().c_str());
    m_named_boosters = std::make_unique<NamedBoosters>(conditions(), ID(), cNameSect().c_str());

    CSE_ALifeTraderAbstract* pTA = smart_cast<CSE_ALifeTraderAbstract*>(e);
    set_money(pTA->m_dwMoney, false);

    ROS()->force_mode(IRender_ObjectSpecific::TRACE_ALL);

    const bool slow = E->mstate & mcAccel;
    const Stance stance = !(E->mstate & mcCrouch) ? Stance::Upright : slow ? Stance::Low : Stance::Crouched;
    m_movement.Reset(stance, slow, psActorFlags.test(AF_CROUCH_TOGGLE));
    FindShakingSteps();
    character_physics_support()->movement()->ActivateBox(u32(stance), true);
    m_pPhysics_support->in_NetSpawn(e);

    r_torso_tgt_roll = 0;

    r_model_yaw = E->o_torso.yaw;
    r_torso.yaw = E->o_torso.yaw;
    r_torso.pitch = E->o_torso.pitch;
    r_torso.roll = 0.0f; // E->o_Angle.z;

    unaffected_r_torso.yaw = r_torso.yaw;
    unaffected_r_torso.pitch = r_torso.pitch;
    unaffected_r_torso.roll = r_torso.roll;

    if (psActorFlags.test(AF_PSP))
        cam_Set(eacLookAt);
    else
        cam_Set(eacFirstEye);

    cam_Active()->Set(-E->o_torso.yaw, E->o_torso.pitch, 0); // E->o_Angle.z);

    NET_SavedAccel.set(0, 0, 0);

    setEnabled(E->s_flags.is(M_SPAWN_OBJECT_LOCAL));

    // In real time, before everybody else: scripts of others read what only the first update of the actor's binder makes.
    Engine.Sheduler.Register(this, TRUE);

    OnChangeVisual();
    //----------------------------------
    m_bAllowDeathRemove = false;

    processing_activate();

    SetDefaultVisualOutfit(cNameVisual());

    smart_cast<IKinematics*>(Visual())->CalculateBones();

    //--------------------------------------------------------------
    inventory().SetPrevActiveSlot(NO_ACTIVE_SLOT);

    //-------------------------------------
    //-------------------------------------
    if (!g_Alive())
    {
        IKinematicsAnimated* K = smart_cast<IKinematicsAnimated*>(Visual());
        K->PlayCycle(g_struck_body->lies_motion.c_str());

        m_HeavyBreathSnd.stop();
    }

    m_saved_vehicle = E->m_holderID;
    if (m_saved_vehicle != ALife::_OBJECT_ID(-1))
        Level().client_spawn_manager().add(m_saved_vehicle, ID(), MakeDelegate<&CActor::SitOnSaved>(this));
    // F
    //-------------------------------------------------------------

    Level().MapManager().AddMapLocation(g_player_map->himself, ID());
    Level().MapManager().AddMapLocation(g_player_map->pointer, ID());

    m_statistic_manager = xr_new<CActorStatisticMgr>();

    spatial.type |= STYPE_REACTTOSOUND;
    psHUD_Flags.set(HUD_WEAPON_RT, TRUE);
    psHUD_Flags.set(HUD_WEAPON_RT2, TRUE);

    return true;
}

void CActor::net_Destroy()
{
    drop_shadow_caster();
    if (m_movement.Rolls())
        EndFallRoll();
    // The level goes with him: nobody is let go of any more.
    m_act.prey = u16(-1);
    DropAct();

    m_lessons.reset();
    m_quick_slots.reset();
    m_named_boosters.reset();
    inherited::net_Destroy();

    if (m_saved_vehicle != ALife::_OBJECT_ID(-1))
        Level().client_spawn_manager().remove(m_saved_vehicle, ID());

    delete_data(m_statistic_manager);

    Level().MapManager().RemoveMapLocationByObjectID(ID());

    CInventoryOwner::net_Destroy();
    cam_UnsetLadder();
    m_pda.Forget();
    // The words of the scripts go with him, like what he held himself.
    if (hands::Director* const director = player_hands())
        director->yield_all(hands::Owner::Script);
    character_physics_support()->movement()->DestroyCharacter();
    if (m_pPhysicsShell)
    {
        m_pPhysicsShell->Deactivate();
        xr_delete/*<CPhysicsShell>*/(m_pPhysicsShell);
    };
    m_pPhysics_support->in_NetDestroy();

    xr_delete(m_sndShockEffector);
    Cameras().drop_effects();

    processing_deactivate();

    SetDefaultVisualOutfit(nullptr);

    if (g_actor == this)
        g_actor = nullptr;

    Engine.Sheduler.Unregister(this);
}

void CActor::OnChangeVisual()
{
    // The caster mirrors this skeleton bone by bone, so a new model invalidates every link.
    drop_shadow_caster();
    // The layers of a pose went with the old model; the next frame of it lays them on the new one.
    m_posed_body.Leave(nullptr, character_ik_controller());

    {
        CPhysicsShell* tmp_shell = PPhysicsShell();
        PPhysicsShell() = nullptr;
        inherited::OnChangeVisual();
        PPhysicsShell() = tmp_shell;
        tmp_shell = nullptr;
    }

    IKinematicsAnimated* V = smart_cast<IKinematicsAnimated*>(Visual());
    if (V)
    {
        CStepManager::reload(cNameSect().c_str());
        DeclareLookTurns(LookTurns::Torso);
        m_anims->Create(V);
        CDamageManager::reload(cNameSect().c_str(), "damage", pSettings);
        //-------------------------------------------------------------------------------
        m_head = smart_cast<IKinematics*>(Visual())->LL_BoneID(g_player_bones->head);
        m_eye_left = smart_cast<IKinematics*>(Visual())->LL_BoneID(g_player_bones->eye_left);
        m_eye_right = smart_cast<IKinematics*>(Visual())->LL_BoneID(g_player_bones->eye_right);
        m_r_hand = smart_cast<IKinematics*>(Visual())->LL_BoneID(pSettings->r_string(cNameSect().c_str(), "weapon_bone0"));
        m_l_finger1 = smart_cast<IKinematics*>(Visual())->LL_BoneID(pSettings->r_string(cNameSect().c_str(), "weapon_bone1"));
        m_r_finger2 = smart_cast<IKinematics*>(Visual())->LL_BoneID(pSettings->r_string(cNameSect().c_str(), "weapon_bone2"));
        //-------------------------------------------------------------------------------
        m_neck = smart_cast<IKinematics*>(Visual())->LL_BoneID(g_player_bones->neck);
        m_l_clavicle = smart_cast<IKinematics*>(Visual())->LL_BoneID(g_player_bones->clavicle_left);
        m_r_clavicle = smart_cast<IKinematics*>(Visual())->LL_BoneID(g_player_bones->clavicle_right);
        m_spine2 = smart_cast<IKinematics*>(Visual())->LL_BoneID(g_player_bones->spine2);
        m_spine1 = smart_cast<IKinematics*>(Visual())->LL_BoneID(g_player_bones->spine1);
        m_spine = smart_cast<IKinematics*>(Visual())->LL_BoneID(g_player_bones->spine);
        //-------------------------------------------------------------------------------
        reattach_items();
        //-------------------------------------------------------------------------------
        m_pPhysics_support->in_ChangeVisual();
        //-------------------------------------------------------------------------------
        DeclareLookTurns(LookTurns::Torso);
        //-------------------------------------------------------------------------------
        m_current_head.invalidate();
        m_current_legs.invalidate();
        m_current_torso.invalidate();
        m_current_legs_blend = {};
        m_current_torso_blend = {};
        m_legs_wait = {};
        m_torso_in_step = false;
        m_gaits_asked = false;

        if (Seat* const seat = sitting().seat())
        {
            DeclareLookTurns(seat->def().placed ? LookTurns::Head : LookTurns::Torso);
            seat_pose_changed(*seat);
        }
    }
};

void CActor::ChangeVisual(shared_str NewVisual)
{
    if (!NewVisual.size())
        return;
    if (cNameVisual().size())
    {
        if (cNameVisual() == NewVisual)
            return;
    }

    cNameVisual_set(NewVisual);

    g_SetAnimation(MovingState());
    Visual()->dcast_PKinematics()->CalculateBones_Invalidate();
    Visual()->dcast_PKinematics()->CalculateBones(TRUE);
};

extern float g_cl_lvInterp;

int actInterpType = 0;
void CActor::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    CInventoryOwner::save(output_packet);
    output_packet.w_u8(u8(std::clamp(m_pPhysics_support->movement()->BordersCrossed(), 0, 255)));
    const KindsOfMarks& marks = Level().MapManager().ShownKinds();
    output_packet.w_u8(marks.treasures);
    output_packet.w_u8(marks.quest_people);
    output_packet.w_u8(marks.secondary_tasks);
    output_packet.w_u8(marks.primary_objects);

    output_packet.w_stringZ(g_quick_use_slots[0]);
    output_packet.w_stringZ(g_quick_use_slots[1]);
    output_packet.w_stringZ(g_quick_use_slots[2]);
    output_packet.w_stringZ(g_quick_use_slots[3]);
}

void CActor::load(IReader& input_packet)
{
    inherited::load(input_packet);
    CInventoryOwner::load(input_packet);
    // (Older saves have 1 for any number of them.)
    m_pPhysics_support->movement()->SetBordersCrossed(input_packet.r_u8());
    m_told_out_border = m_pPhysics_support->movement()->isOutBorder();

    KindsOfMarks marks;
    marks.treasures = !!input_packet.r_u8();
    marks.quest_people = !!input_packet.r_u8();
    marks.secondary_tasks = !!input_packet.r_u8();
    marks.primary_objects = !!input_packet.r_u8();
    Level().MapManager().RestoreKinds(marks);

    input_packet.r_stringZ(g_quick_use_slots[0], sizeof(g_quick_use_slots[0]));
    input_packet.r_stringZ(g_quick_use_slots[1], sizeof(g_quick_use_slots[1]));
    input_packet.r_stringZ(g_quick_use_slots[2], sizeof(g_quick_use_slots[2]));
    input_packet.r_stringZ(g_quick_use_slots[3], sizeof(g_quick_use_slots[3]));
}

void CActor::net_Save(NET_Packet& P)
{
    inherited::net_Save(P);
    m_pPhysics_support->in_NetSave(P);
    P.w_u16(SavedVehicle());
}

bool CActor::net_SaveRelevant() { return true; }

bool CActor::InventoryAllowSprint()
{
    PIItem pActiveItem = inventory().ActiveItem();
    if (pActiveItem && !pActiveItem->IsSprintAllowed())
        return false;

    CCustomOutfit* pOutfitItem = GetOutfit();
    if (pOutfitItem && !pOutfitItem->IsSprintAllowed())
        return false;

    CBackpack* backpack = GetBackpack();
    if (backpack && !backpack->IsSprintAllowed())
        return false;

    return true;
};

bool CActor::BonePassBullet(int boneID)
{
    return inherited::BonePassBullet(boneID);
}

void CActor::On_B_NotCurrentEntity()
{
    Msg("CActor::On_B_NotCurrentEntity");
    inventory().Items_SetCurrentEntityHud(false);
};
