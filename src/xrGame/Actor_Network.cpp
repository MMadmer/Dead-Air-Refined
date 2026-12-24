#include "pch_script.h"
#include "Actor.h"
#include "HUDManager.h"
#include "Actor_Flags.h"
#include "Inventory.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "xrServer.h"
#include "xrEngine/CustomHUD.h"
#include "CameraLook.h"
#include "CameraFirstEye.h"

#include "ActorEffector.h"

#include "xrPhysics/IPHWorld.h"
#include "xrPhysics/ActorCameraCollision.h"
#include "Level.h"
#include "xrEngine/xr_level_controller.h"
#include "game_cl_base.h"
#include "InfoPortion.h"
#include "alife_registry_wrappers.h"
#include "Include/xrRender/Kinematics.h"
#include "client_spawn_manager.h"
#include "Hit.h"
#include "PHDestroyable.h"
#include "CharacterPhysicsSupport.h"
#include "Grenade.h"
#include "WeaponMagazined.h"
#include "WeaponKnife.h"
#include "CustomOutfit.h"
#include "ActorBackpack.h"
#include "da_pda3d.h"

#include "actor_anim_defs.h"

#include "GameUI.h"
#include "ui/UIPdaWnd.h"
#include "ui/UITaskWnd.h"

#include "map_manager.h"
#include "ui/UIMainIngameWnd.h"
#include "ui/UIArtefactPanel.h"
#include "GamePersistent.h"
#include "game_object_space.h"
#include "GametaskManager.h"
#include "game_base_kill_type.h"
#include "holder_custom.h"
#include "actor_memory.h"
#include "actor_statistic_mgr.h"
#include "CharacterPhysicsSupport.h"
#include "xrEngine/xr_collide_form.h"
#ifdef DEBUG
#include "debug_renderer.h"
#include "xrPhysics/phvalide.h"
#endif

int g_start_game_vertex_id = 0;
Fvector g_start_position{};
CActor* g_actor = nullptr;

CActor* Actor()
{
    VERIFY(g_actor);
    return (g_actor);
};

//--------------------------------------------------------------------
void CActor::ConvState(u32 mstate_rl, string128* buf)
{
    xr_strcpy(*buf, "");
    if (isActorAccelerated(mstate_rl, IsZoomAimingMode()))
        xr_strcat(*buf, "Accel ");
    if (mstate_rl & mcCrouch)
        xr_strcat(*buf, "Crouch ");
    if (mstate_rl & mcFwd)
        xr_strcat(*buf, "Fwd ");
    if (mstate_rl & mcBack)
        xr_strcat(*buf, "Back ");
    if (mstate_rl & mcLStrafe)
        xr_strcat(*buf, "LStrafe ");
    if (mstate_rl & mcRStrafe)
        xr_strcat(*buf, "RStrafe ");
    if (mstate_rl & mcJump)
        xr_strcat(*buf, "Jump ");
    if (mstate_rl & mcFall)
        xr_strcat(*buf, "Fall ");
    if (mstate_rl & mcTurn)
        xr_strcat(*buf, "Turn ");
    if (mstate_rl & mcLanding)
        xr_strcat(*buf, "Landing ");
    if (mstate_rl & mcLLookout)
        xr_strcat(*buf, "LLookout ");
    if (mstate_rl & mcRLookout)
        xr_strcat(*buf, "RLookout ");
    if (m_bJumpKeyPressed)
        xr_strcat(*buf, "+Jumping ");
};
//--------------------------------------------------------------------
void CActor::net_Export(NET_Packet& P) // export to server
{
    // CSE_ALifeCreatureAbstract
    u8 flags = 0;
    P.w_float(GetfHealth());
    P.w_u32(Level().timeServer());
    P.w_u8(flags);
    Fvector p = Position();
    P.w_vec3(p); // Position());

    P.w_float /*w_angle8*/ (angle_normalize(r_model_yaw)); // Device.vCameraDirection.getH());//
    P.w_float /*w_angle8*/ (angle_normalize(unaffected_r_torso.yaw)); //(r_torso.yaw);
    P.w_float /*w_angle8*/ (angle_normalize(unaffected_r_torso.pitch)); //(r_torso.pitch);
    P.w_float /*w_angle8*/ (angle_normalize(unaffected_r_torso.roll)); //(r_torso.roll);
    P.w_u8(u8(g_Team()));
    P.w_u8(u8(g_Squad()));
    P.w_u8(u8(g_Group()));

    // CSE_ALifeCreatureActor

    u16 ms = (u16)(mstate_real & 0x0000ffff);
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
    m_holder_id = ALife::_OBJECT_ID(-1);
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

    VERIFY(!m_pActorEffector);

    m_pActorEffector = xr_new<CActorCameraManager>();

    // motions
    m_bAnimTorsoPlayed = false;
    m_current_legs_blend = nullptr;
    m_current_jump_blend = nullptr;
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

    ConsumeAdrenalineSaveState(DC->ID);

    CSE_ALifeTraderAbstract* pTA = smart_cast<CSE_ALifeTraderAbstract*>(e);
    set_money(pTA->m_dwMoney, false);

    // clear artefacts on belt
    m_ArtefactsOnBelt.clear();

    ROS()->force_mode(IRender_ObjectSpecific::TRACE_ALL);

    mstate_wishful = 0;
    mstate_wishful = E->mstate & (mcCrouch | mcAccel);
    mstate_old = mstate_real = mstate_wishful;
    set_state_box(mstate_real);
    m_pPhysics_support->in_NetSpawn(e);

    if (E->m_holderID != u16(-1))
    {
        character_physics_support()->movement()->DestroyCharacter();
    }
    if (m_bOutBorder)
        character_physics_support()->movement()->setOutBorder();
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

    m_bJumpKeyPressed = FALSE;
    NET_SavedAccel.set(0, 0, 0);

    setEnabled(E->s_flags.is(M_SPAWN_OBJECT_LOCAL));

    // In real time, before everybody else: scripts of others read what only the first update of the actor's binder makes.
    Engine.Sheduler.Register(this, TRUE);

    m_hit_slowmo = 0.f;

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
        mstate_wishful &= ~mcAnyMove;
        mstate_real &= ~mcAnyMove;
        IKinematicsAnimated* K = smart_cast<IKinematicsAnimated*>(Visual());
        K->PlayCycle("death_init");

        m_HeavyBreathSnd.stop();
    }

    using CALLBACK_TYPE = CClientSpawnManager::CALLBACK_TYPE;
    CALLBACK_TYPE callback;
    callback = MakeDelegate<&CActor::on_requested_spawn>(this);
    m_holder_id = E->m_holderID;
    if (E->m_holderID != ALife::_OBJECT_ID(-1))
        Level().client_spawn_manager().add(E->m_holderID, ID(), callback);
    // F
    //-------------------------------------------------------------

    Level().MapManager().AddMapLocation("actor_location", ID());
    Level().MapManager().AddMapLocation("actor_location_p", ID());

    m_statistic_manager = xr_new<CActorStatisticMgr>();

    spatial.type |= STYPE_REACTTOSOUND;
    psHUD_Flags.set(HUD_WEAPON_RT, TRUE);
    psHUD_Flags.set(HUD_WEAPON_RT2, TRUE);

    return true;
}

void CActor::net_Destroy()
{
    drop_shadow_caster();

    inherited::net_Destroy();

    if (m_holder_id != ALife::_OBJECT_ID(-1))
        Level().client_spawn_manager().remove(m_holder_id, ID());

    delete_data(m_statistic_manager);

    Level().MapManager().OnObjectDestroyNotify(ID());

#pragma todo("Dima to MadMax : do not comment inventory owner net_Destroy!!!")
    CInventoryOwner::net_Destroy();
    cam_UnsetLadder();
    character_physics_support()->movement()->DestroyCharacter();
    if (m_pPhysicsShell)
    {
        m_pPhysicsShell->Deactivate();
        xr_delete/*<CPhysicsShell>*/(m_pPhysicsShell);
    };
    m_pPhysics_support->in_NetDestroy();

    xr_delete(m_sndShockEffector);
    xr_delete(m_pActorEffector);
    pCamBobbing = nullptr;

    processing_deactivate();
    m_holder = nullptr;
    m_holderID = u16(-1);

    m_ArtefactsOnBelt.clear();
    if (Level().CurrentViewEntity() == this && CurrentGameUI()->UIMainIngameWnd->UIArtefactPanel)
        CurrentGameUI()->UIMainIngameWnd->UIArtefactPanel->InitIcons(m_ArtefactsOnBelt);

    SetDefaultVisualOutfit(nullptr);

    if (g_actor == this)
        g_actor = nullptr;

    Engine.Sheduler.Unregister(this);

    if (actor_camera_shell && actor_camera_shell->get_ElementByStoreOrder(0)->PhysicsRefObject() == this)
        destroy_physics_shell(actor_camera_shell);
}

void CActor::net_Relcase(IGameObject* O)
{
    VERIFY(O);
    CGameObject* GO = smart_cast<CGameObject*>(O);
    // Everything the crosshair rested on is one object seen under several types, and all of them go with it: the
    // Use key may be handled before the next frame looks again.
    if (GO && (m_pObjectWeLookingAt == GO || m_pUsableObject == GO))
    {
        m_pObjectWeLookingAt = nullptr;
        m_pUsableObject = nullptr;
        m_pPersonWeLookingAt = nullptr;
        m_pInvBoxWeLookingAt = nullptr;
    }
    CHolderCustom* HC = smart_cast<CHolderCustom*>(GO);
    if (HC && HC == m_pVehicleWeLookingAt)
    {
        m_pVehicleWeLookingAt = nullptr;
    }
    if (HC && HC == m_holder)
    {
        m_holder->detach_Actor();
        m_holder = nullptr;
        ForgetMovement();
    }
    inherited::net_Relcase(O);

    memory().remove_links(O);

    m_pPhysics_support->in_NetRelcase(O);

    HUD().net_Relcase(O);
}

// The bone name is fixed but the MODEL comes from mod data; a miss returns BI_NONE
// (0xFFFF), and LL_GetBoneInstance(0xFFFF) WRITES the callback pointer far past the
// bone array - heap corruption with a delayed crash elsewhere.
static CBoneInstance* actor_bone(IKinematics* V, pcstr bone_name)
{
    const u16 bone_id = V->LL_BoneID(bone_name);
    if (bone_id == BI_NONE || bone_id >= V->LL_BoneCount())
    {
        static u32 hits = 0;
        ++hits;
        if (hits <= 10 || (hits % 500) == 0)
            Msg("! Actor model: no bone '%s', callback not assigned (case %u)", bone_name, hits);
        return nullptr;
    }
    return &V->LL_GetBoneInstance(bone_id);
}

void CActor::SetCallbacks()
{
    IKinematics* V = smart_cast<IKinematics*>(Visual());
    VERIFY(V);
    if (!V)
        return;

    if (CBoneInstance* bone = actor_bone(V, "bip01_spine"))
        bone->set_callback(bctCustom, Spin0Callback, this);
    if (CBoneInstance* bone = actor_bone(V, "bip01_spine1"))
        bone->set_callback(bctCustom, Spin1Callback, this);
    if (CBoneInstance* bone = actor_bone(V, "bip01_spine2"))
        bone->set_callback(bctCustom, ShoulderCallback, this);
    if (CBoneInstance* bone = actor_bone(V, "bip01_head"))
        bone->set_callback(bctCustom, HeadCallback, this);
}
void CActor::ResetCallbacks()
{
    IKinematics* V = smart_cast<IKinematics*>(Visual());
    VERIFY(V);
    if (!V)
        return;

    if (CBoneInstance* bone = actor_bone(V, "bip01_spine"))
        bone->reset_callback();
    if (CBoneInstance* bone = actor_bone(V, "bip01_spine1"))
        bone->reset_callback();
    if (CBoneInstance* bone = actor_bone(V, "bip01_spine2"))
        bone->reset_callback();
    if (CBoneInstance* bone = actor_bone(V, "bip01_head"))
        bone->reset_callback();
}

void CActor::OnChangeVisual()
{
    // The caster mirrors this skeleton bone by bone, so a new model invalidates every link.
    drop_shadow_caster();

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
        SetCallbacks();
        m_anims->Create(V);
        m_vehicle_anims->Create(V);
        CDamageManager::reload(cNameSect().c_str(), "damage", pSettings);
        //-------------------------------------------------------------------------------
        m_head = smart_cast<IKinematics*>(Visual())->LL_BoneID("bip01_head");
        m_eye_left = smart_cast<IKinematics*>(Visual())->LL_BoneID("eye_left");
        m_eye_right = smart_cast<IKinematics*>(Visual())->LL_BoneID("eye_right");
        m_r_hand = smart_cast<IKinematics*>(Visual())->LL_BoneID(pSettings->r_string(cNameSect().c_str(), "weapon_bone0"));
        m_l_finger1 = smart_cast<IKinematics*>(Visual())->LL_BoneID(pSettings->r_string(cNameSect().c_str(), "weapon_bone1"));
        m_r_finger2 = smart_cast<IKinematics*>(Visual())->LL_BoneID(pSettings->r_string(cNameSect().c_str(), "weapon_bone2"));
        //-------------------------------------------------------------------------------
        m_neck = smart_cast<IKinematics*>(Visual())->LL_BoneID("bip01_neck");
        m_l_clavicle = smart_cast<IKinematics*>(Visual())->LL_BoneID("bip01_l_clavicle");
        m_r_clavicle = smart_cast<IKinematics*>(Visual())->LL_BoneID("bip01_r_clavicle");
        m_spine2 = smart_cast<IKinematics*>(Visual())->LL_BoneID("bip01_spine2");
        m_spine1 = smart_cast<IKinematics*>(Visual())->LL_BoneID("bip01_spine1");
        m_spine = smart_cast<IKinematics*>(Visual())->LL_BoneID("bip01_spine");
        //-------------------------------------------------------------------------------
        reattach_items();
        //-------------------------------------------------------------------------------
        m_pPhysics_support->in_ChangeVisual();
        //-------------------------------------------------------------------------------
        SetCallbacks();
        //-------------------------------------------------------------------------------
        m_current_head.invalidate();
        m_current_legs.invalidate();
        m_current_torso.invalidate();
        m_current_legs_blend = nullptr;
        m_current_torso_blend = nullptr;
        m_current_jump_blend = nullptr;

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

    g_SetAnimation(mstate_real);
    Visual()->dcast_PKinematics()->CalculateBones_Invalidate();
    Visual()->dcast_PKinematics()->CalculateBones(TRUE);
};

extern float g_cl_lvInterp;

int actInterpType = 0;
void CActor::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    CInventoryOwner::save(output_packet);
    output_packet.w_u8(u8(m_bOutBorder));
    CUITaskWnd* task_wnd = HUD().GetGameUI()->GetPdaMenu().pUITaskWnd;
    output_packet.w_u8(task_wnd && task_wnd->IsTreasuresEnabled() ? 1 : 0);
    output_packet.w_u8(task_wnd && task_wnd->IsQuestNpcsEnabled() ? 1 : 0);
    output_packet.w_u8(task_wnd && task_wnd->IsSecondaryTasksEnabled() ? 1 : 0);
    output_packet.w_u8(task_wnd && task_wnd->IsPrimaryObjectsEnabled() ? 1 : 0);

    output_packet.w_stringZ(g_quick_use_slots[0]);
    output_packet.w_stringZ(g_quick_use_slots[1]);
    output_packet.w_stringZ(g_quick_use_slots[2]);
    output_packet.w_stringZ(g_quick_use_slots[3]);
}

void CActor::load(IReader& input_packet)
{
    inherited::load(input_packet);
    CInventoryOwner::load(input_packet);
    m_bOutBorder = !!(input_packet.r_u8());

    const bool treasures = !!input_packet.r_u8();
    const bool questNpcs = !!input_packet.r_u8();
    const bool secondaryTasks = !!input_packet.r_u8();
    const bool primaryObjects = !!input_packet.r_u8();

    CUITaskWnd* task_wnd = HUD().GetGameUI()->GetPdaMenu().pUITaskWnd;
    if (task_wnd)
    {
        task_wnd->TreasuresEnabled(treasures);
        task_wnd->QuestNpcsEnabled(questNpcs);
        task_wnd->SecondaryTasksEnabled(secondaryTasks);
        task_wnd->PrimaryObjectsEnabled(primaryObjects);
    }

    input_packet.r_stringZ(g_quick_use_slots[0], sizeof(g_quick_use_slots[0]));
    input_packet.r_stringZ(g_quick_use_slots[1], sizeof(g_quick_use_slots[1]));
    input_packet.r_stringZ(g_quick_use_slots[2], sizeof(g_quick_use_slots[2]));
    input_packet.r_stringZ(g_quick_use_slots[3], sizeof(g_quick_use_slots[3]));
}

#ifdef DEBUG

extern Flags32 dbg_net_Draw_Flags;
void dbg_draw_piramid(Fvector pos, Fvector dir, float size, float xdir, u32 color)
{
    Fvector p0, p1, p2, p3, p4;
    p0.set(size, size, 0.0f);
    p1.set(-size, size, 0.0f);
    p2.set(-size, -size, 0.0f);
    p3.set(size, -size, 0.0f);
    p4.set(0, 0, size * 4);

    bool Double = false;
    Fmatrix t;
    t.identity();
    if (_valid(dir) && dir.square_magnitude() > 0.01f)
    {
        t.k.normalize(dir);
        Fvector::generate_orthonormal_basis(t.k, t.j, t.i);
    }
    else
    {
        t.rotateY(xdir);
        Double = true;
    }
    t.c.set(pos);

    if (!Double)
    {
        GEnv.DRender->dbg_DrawTRI(t, p0, p1, p4, color);
        GEnv.DRender->dbg_DrawTRI(t, p1, p2, p4, color);
        GEnv.DRender->dbg_DrawTRI(t, p2, p3, p4, color);
        GEnv.DRender->dbg_DrawTRI(t, p3, p0, p4, color);
    }
    else
    {

        Level().debug_renderer().draw_line(t, p0, p1, color);
        Level().debug_renderer().draw_line(t, p1, p2, color);
        Level().debug_renderer().draw_line(t, p2, p3, color);
        Level().debug_renderer().draw_line(t, p3, p0, color);

        Level().debug_renderer().draw_line(t, p0, p4, color);
        Level().debug_renderer().draw_line(t, p1, p4, color);
        Level().debug_renderer().draw_line(t, p2, p4, color);
        Level().debug_renderer().draw_line(t, p3, p4, color);
    };
};

void CActor::OnRender_Network()
{
    GEnv.DRender->OnFrameEnd();

    //-----------------------------------------------------------------------------------------------------
    float size = 0.2f;

    //	dbg_draw_piramid(Position(), m_PhysicMovementControl->GetVelocity(), size/2, -r_model_yaw, color_rgba(255, 255,
    // 255, 255));
    //-----------------------------------------------------------------------------------------------------
    if (g_Alive())
    {
        if (dbg_net_Draw_Flags.test(dbg_draw_autopickupbox))
        {
            Fvector bc;
            bc.add(Position(), m_AutoPickUp_AABB_Offset);
            Fvector bd = m_AutoPickUp_AABB;

            Level().debug_renderer().draw_aabb(bc, bd.x, bd.y, bd.z, color_rgba(0, 255, 0, 255));
        };

        IKinematics* V = smart_cast<IKinematics*>(Visual());
        if (dbg_net_Draw_Flags.test(dbg_draw_actor_alive) && V)
        {
            if (this != Level().CurrentViewEntity() || cam_active != eacFirstEye)
            {
                CCF_Skeleton* Skeleton = smart_cast<CCF_Skeleton*>(CForm);
                if (Skeleton)
                {
                    Skeleton->_dbg_refresh();

                    const CCF_Skeleton::ElementVec& Elements = Skeleton->_GetElements();
                    for (CCF_Skeleton::ElementVec::const_iterator I = Elements.begin(); I != Elements.end(); ++I)
                    {
                        if (!I->valid())
                            continue;
                        switch (I->type)
                        {
                        case SBoneShape::stBox:
                        {
                            Fmatrix M;
                            M.invert(I->b_IM);
                            Fvector h_size = I->b_hsize;
                            Level().debug_renderer().draw_obb(M, h_size, color_rgba(0, 255, 0, 255));
                        }
                        break;
                        case SBoneShape::stCylinder:
                        {
                            Fmatrix M;
                            M.c.set(I->c_cylinder.m_center);
                            M.k.set(I->c_cylinder.m_direction);
                            Fvector h_size;
                            h_size.set(I->c_cylinder.m_radius, I->c_cylinder.m_radius, I->c_cylinder.m_height * 0.5f);
                            Fvector::generate_orthonormal_basis(M.k, M.j, M.i);
                            Level().debug_renderer().draw_obb(M, h_size, color_rgba(0, 127, 255, 255));
                        }
                        break;
                        case SBoneShape::stSphere:
                        {
                            Fmatrix l_ball;
                            l_ball.scale(I->s_sphere.R, I->s_sphere.R, I->s_sphere.R);
                            l_ball.translate_add(I->s_sphere.P);
                            Level().debug_renderer().draw_ellipse(l_ball, color_rgba(0, 255, 0, 255));
                        }
                        break;
                        };
                    };
                }
            };
        };

        if (!(dbg_net_Draw_Flags.is_any(dbg_draw_actor_dead)))
            return;

        dbg_draw_piramid(Position(), character_physics_support()->movement()->GetVelocity(), size, -r_model_yaw,
            color_rgba(128, 255, 128, 255));
    }
    else
    {
        if (!(dbg_net_Draw_Flags.is_any(dbg_draw_actor_dead)))
            return;

        IKinematics* V = smart_cast<IKinematics*>(Visual());
        if (dbg_net_Draw_Flags.test(dbg_draw_actor_alive) && V)
        {
            u16 BoneCount = V->LL_BoneCount();
            for (u16 i = 0; i < BoneCount; i++)
            {
                Fobb BoneOBB = V->LL_GetBox(i);
                Fmatrix BoneMatrix;
                BoneOBB.xform_get(BoneMatrix);
                Fmatrix BoneMatrixRes;
                BoneMatrixRes.mul(V->LL_GetTransform(i), BoneMatrix);
                BoneMatrix.mul(XFORM(), BoneMatrixRes);
                Level().debug_renderer().draw_obb(BoneMatrix, BoneOBB.m_halfsize, color_rgba(0, 255, 0, 255));
            };
        };

        if (PHGetSyncItemsNumber() > 2)
        {
            const u16 NumBones = PHGetSyncItemsNumber();
            for (u16 i = 0; i < NumBones; i++)
            {
                SPHNetState state;
                PHGetSyncItem(i)->get_State(state);

                Fmatrix M = Fidentity;
                M.rotation(state.quaternion);
                M.translate_add(state.position);
                Level().debug_renderer().draw_obb(M, Fvector{ 0.2f, 0.1f, 0.1f }, color_rgba(0, 255, 0, 255));
            }
        }
    }
};

#endif

void CActor::net_Save(NET_Packet& P)
{
#ifdef DEBUG
    u32 pos;
    Msg("Actor net_Save");

    pos = P.w_tell();
    inherited::net_Save(P);
    Msg("inherited::net_Save() : %d", P.w_tell() - pos);

    pos = P.w_tell();
    m_pPhysics_support->in_NetSave(P);
    P.w_u16(m_holderID);
    Msg("m_pPhysics_support->in_NetSave() : %d", P.w_tell() - pos);
#else
    inherited::net_Save(P);
    m_pPhysics_support->in_NetSave(P);
    P.w_u16(m_holderID);
#endif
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
