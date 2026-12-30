#include "StdAfx.h"

#include "object/CharacterPhysicsSupport.h"
#include "object/PHMovementControl.h"
#include "creature/CustomMonster.h"

#include "Include/xrRender/KinematicsAnimated.h"

#include "xrPhysics/PhysicsShell.h"
#include "xrPhysics/IActivationShape.h"

#include "xrPhysics/IPhysicsGeometry.h"
#include "xrPhysics/IPHCapture.h"

#include "xrPhysics/IPHWorld.h"

#include "object/IKLimbsController.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "object/imotion_position.h"
#include "object/imotion_velocity.h"
#include "object/animation_movement_controller.h"
#include "alife/xrServer_Object_Base.h"
#include "object/interactive_animation.h"
#include "creature/stalker_animation_manager.h"
#include "item/InventoryOwner.h"
#include "item/Inventory.h"
#include "creature/stalker_movement_manager_smart_cover.h"

// const float default_hinge_friction = 5.f;//gray_wolf comment

#include "xrEngine/device.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/gore.h"
#include "object/interactive_motion.h"
#include "item/inventory_item.h"
#include "object/ParticlesPlayer.h"
#include "object/physics_shell_animated.h"
#include "object/seats/SeatOccupant.h"
#include "creature/stalker_animation_pair.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/stalker_movement_params.h"
#include "xrPhysics/PHSynchronize.h"
#include "base/inventory_space.h"

#define USE_SMART_HITS

IC bool is_imotion(interactive_motion* im) { return im && im->is_enabled(); }

CCharacterPhysicsSupport::~CCharacterPhysicsSupport()
{
    set_collision_hit_callback(nullptr);
    if (m_flags.test(fl_skeleton_in_shell))
    {
        if (m_physics_skeleton)
            m_physics_skeleton->Deactivate();
        xr_delete(m_physics_skeleton); //! b_skeleton_in_shell
    }
    xr_delete(m_PhysicMovementControl);
    VERIFY(!m_interactive_motion);
    bone_fix_clear();
}

CCharacterPhysicsSupport::CCharacterPhysicsSupport(EType atype, CEntityAlive* aentity)
    : m_eType(atype), m_EntityAlife(*aentity), mXFORM(aentity->XFORM()), m_pPhysicsShell(aentity->PPhysicsShell()),
      m_PhysicMovementControl(xr_new<CPHMovementControl>(aentity)), m_ph_sound_player(aentity)
{
    m_flags.assign(0);
    m_flags.set(fl_death_anim_on, FALSE);
    m_flags.set(fl_skeleton_in_shell, FALSE);
    m_flags.set(fl_use_hit_anims, TRUE);
    m_pPhysicsShell = nullptr;
    switch (atype)
    {
    case etActor:
        m_PhysicMovementControl->AllocateCharacterObject(CPHMovementControl::actor);
        m_PhysicMovementControl->SetRestrictionType(rtActor);
        break;
    case etStalker:
        m_PhysicMovementControl->AllocateCharacterObject(CPHMovementControl::ai);
        m_PhysicMovementControl->SetRestrictionType(rtStalker);
        m_PhysicMovementControl->SetActorMovable(false);
        break;
    case etBitting:
        m_PhysicMovementControl->AllocateCharacterObject(CPHMovementControl::ai);

        m_PhysicMovementControl->SetRestrictionType(rtMonsterMedium);
    }
};

void CCharacterPhysicsSupport::SetRemoved()
{
    m_eState = esRemoved;
    m_dying.stop();
    if (m_flags.test(fl_skeleton_in_shell))
    {
        if (!m_pPhysicsShell)
            return;

        if (m_pPhysicsShell->isEnabled())
            m_EntityAlife.processing_deactivate();

        m_pPhysicsShell->Deactivate();
        xr_delete(m_pPhysicsShell);
    }
    else
    {
        if (m_physics_skeleton)
            m_physics_skeleton->Deactivate();
        xr_delete(m_physics_skeleton);
        m_EntityAlife.processing_deactivate();
    }
}

void CCharacterPhysicsSupport::in_Load(LPCSTR section)
{
    m_character_shell_control.Load(section);
    m_flags.set(fl_specific_bonce_demager, TRUE);
    if (pSettings->line_exist(section, "bonce_damage_factor"))
        m_BonceDamageFactor = pSettings->r_float(section, "bonce_damage_factor_for_objects");
    else
        m_BonceDamageFactor = pSettings->r_float("collision_damage", "bonce_damage_factor_for_objects");
    CPHDestroyable::Load(section);
}

void CCharacterPhysicsSupport::run_interactive(const BlendRef& B)
{
    VERIFY(!m_interactive_animation);
    m_interactive_animation = xr_new<interactive_animation>(&m_EntityAlife, B);
}

void CCharacterPhysicsSupport::update_interactive_anims()
{
    if (Type() != etStalker)
        return;
    VERIFY(m_EntityAlife.cast_stalker());
    CAI_Stalker* stalker = m_EntityAlife.cast_stalker();
    const BlendRef b = stalker->animation().global().blend();
    if (b && !m_interactive_animation && stalker->animation().global().callback_on_collision())
        run_interactive(b);
    if (m_interactive_animation && !m_interactive_animation->update(m_EntityAlife.XFORM()))
        xr_delete(m_interactive_animation);
}

void CCharacterPhysicsSupport::in_NetSpawn(CSE_Abstract* e)
{
    m_sv_hit = SHit();
    CPHDestroyable::Init(); // this zerows colbacks !!;
    IRenderVisual* pVisual = m_EntityAlife.Visual();
    IKinematicsAnimated* ka = smart_cast<IKinematicsAnimated*>(pVisual);
    IKinematics* pK = smart_cast<IKinematics*>(pVisual);
    VERIFY(&e->spawn_ini());
    m_death_anims.setup(ka, e->s_name.c_str(), pSettings);
    if (!m_EntityAlife.g_Alive())
    {
        if (m_eType == etStalker)
        {
            ka->PlayCycle("waunded_1_idle_0");
        }
        else
            ka->PlayCycle("death_init");
    }
    else if (!m_EntityAlife.animation_movement_controlled())
        ka->PlayCycle("death_init"); ///непонятно зачем это вообще надо запускать
    ///этот хак нужен, потому что некоторым монстрам
    ///анимация после спона, может быть вообще не назначена
    pK->CalculateBones_Invalidate();
    pK->CalculateBones(TRUE);

    if (m_eType != etActor)
        m_gore = xr_make_unique<gore::Body>(m_EntityAlife, true);
    CPHSkeleton::Spawn(e);
    movement()->EnableCharacter();
    movement()->SetPosition(m_EntityAlife.Position());
    movement()->SetVelocity(0, 0, 0);
    if (m_eType != etActor)
    {
        m_flags.set(fl_specific_bonce_demager, TRUE);
        m_BonceDamageFactor = 1.f;
    }
    if (Type() == etStalker)
    {
        m_hit_animations.SetupHitMotions(*smart_cast<IKinematicsAnimated*>(m_EntityAlife.Visual()));
    }
    anim_mov_state.init();

    anim_mov_state.active = m_EntityAlife.animation_movement_controlled();
    CInifile* ini = m_EntityAlife.spawn_ini();
    if (ini && ini->section_exist("physics") && ini->line_exist("physics", "controller_can_be_moved_by_player"))
        m_PhysicMovementControl->SetActorMovable(!!ini->r_bool("physics", "controller_can_be_moved_by_player"));
}

bool CCharacterPhysicsSupport::CollisionCorrectObjPos()
{
    return CollisionCorrectObjPos(m_EntityAlife.Position(), true);
}

void CCharacterPhysicsSupport::CreateCharacterSafe()
{
    if (m_PhysicMovementControl->CharacterExist())
        return;
    CollisionCorrectObjPos(m_EntityAlife.Position(), true);
    CreateCharacter();
}

void CCharacterPhysicsSupport::CreateCharacter()
{
    m_PhysicMovementControl->CreateCharacter();
    m_PhysicMovementControl->SetPhysicsRefObject(&m_EntityAlife);
    m_PhysicMovementControl->SetPosition(m_EntityAlife.Position());
}

bool HACK_TERRIBLE_DONOT_COLLIDE_ON_SPAWN(CEntityAlive& ea)
{
    if (pSettings->line_exist(ea.cNameSect().c_str(), "hack_terrible_donot_collide_on_spawn") &&
        pSettings->r_bool(ea.cNameSect().c_str(), "hack_terrible_donot_collide_on_spawn"))
        return true;
    return false;
}

void CCharacterPhysicsSupport::SpawnInitPhysics(CSE_Abstract* /*e*/)
{
    if (m_EntityAlife.g_Alive())
    {
        if (m_EntityAlife.Visual() && m_EntityAlife.Visual()->dcast_PKinematicsAnimated())
            CreateIKController();
        VERIFY(pSettings);

        SpawnCharacterCreate();
    }
    else
    {
        ActivateShell(nullptr);
    }
}
void CCharacterPhysicsSupport::SpawnCharacterCreate()
{
    if (HACK_TERRIBLE_DONOT_COLLIDE_ON_SPAWN(m_EntityAlife)) //||  m_EntityAlife.animation_movement_controlled( )
        return;
    // One that finds its own way may have been saved on a wall or in the air, and a box that stands upright does not
    // fit there.
    if (const CCustomMonster* const creature = m_EntityAlife.cast_custom_monster();
        creature && creature->drive().finds_own_way())
        CreateCharacter();
    else
        CreateCharacterSafe();
}

bool CCharacterPhysicsSupport::off_ground() const
{
    const CCustomMonster* const creature = m_EntityAlife.cast_custom_monster();
    return creature && creature->drive().finds_own_way() && creature->drive().frame().support != SupportKind::Ground;
}

bool CCharacterPhysicsSupport::gives_way() const
{
    if (m_eType == etActor || m_pPhysicsShell || !m_flags.test(fl_use_hit_anims) || !m_EntityAlife.g_Alive() ||
        m_EntityAlife.animation_movement_controlled() || m_EntityAlife.sitting())
        return false;
    CAI_Stalker* const holder = m_EntityAlife.cast_stalker();
    return !holder || !holder->wounded();
}

void CCharacterPhysicsSupport::look_at_death(const SHit* hit)
{
    if (IKinematicsAnimated* const model = smart_cast<IKinematicsAnimated*>(m_EntityAlife.Visual()))
        m_dying.look(*model, hit);
}

void CCharacterPhysicsSupport::destroy_imotion() { destroy(m_interactive_motion); }
void CCharacterPhysicsSupport::in_NetDestroy()
{
    m_dying.stop();
    if (IKinematics* const model = smart_cast<IKinematics*>(m_EntityAlife.Visual()))
        m_hit_springs.stop(*model);
    destroy(m_interactive_motion);
    m_PhysicMovementControl->DestroyCharacter();

    if (m_physics_skeleton)
    {
        m_physics_skeleton->Deactivate();
        xr_delete(m_physics_skeleton);
    }
    if (m_pPhysicsShell)
    {
        m_pPhysicsShell->Deactivate();
        xr_delete(m_pPhysicsShell);
    }

    m_flags.set(fl_skeleton_in_shell, FALSE);
    CPHSkeleton::RespawnInit();
    CPHDestroyable::RespawnInit();
    m_eState = esAlive;

    xr_delete(m_interactive_animation);
    destroy_animation_collision();
    DestroyIKController();
}

void CCharacterPhysicsSupport::in_NetSave(NET_Packet& P) { CPHSkeleton::SaveNetState(P); }
void CCharacterPhysicsSupport::in_shedule_Update(u32 DT)
{
    /// VERIFY( 0 );

    CPHDestroyable::SheduleUpdate(DT);
    movement()->in_shedule_Update(DT);
}

BOOL b_death_anim_velocity = TRUE;
const float cmp_angle = M_PI / 10.f;
const float cmp_ldisp = 0.1f;
IC bool cmp(const Fmatrix& f0, const Fmatrix& f1)
{
    Fmatrix if0;
    if0.invert(f0);
    Fmatrix cm;
    cm.mul_43(if0, f1);

    Fvector ax;
    float ang;
    Fquaternion q;
    q.set(cm);
    q.get_axis_angle(ax, ang);

    return ang < cmp_angle && cm.c.square_magnitude() < cmp_ldisp * cmp_ldisp;
}

void CCharacterPhysicsSupport::KillHit(SHit& H)
{
    VERIFY(m_EntityAlife.Visual());
    VERIFY(m_EntityAlife.Visual()->dcast_PKinematics());

    m_character_shell_control.TestForWounded(m_EntityAlife.XFORM(), m_EntityAlife.Visual()->dcast_PKinematics());
    Fmatrix prev_pose;
    prev_pose.set(mXFORM);

    Fvector start;
    start.set(m_EntityAlife.Position());
    Fvector velocity;
    Fvector death_position;

    look_at_death(&H);
    CreateShell(H.who, death_position, velocity);

    //	if(Type() == etStalker && xr_strcmp(dbg_stalker_death_anim, "none") != 0)
    float hit_angle = 0;
    MotionID m = m_death_anims.motion(m_EntityAlife, H, hit_angle);

    CAI_Stalker* const holder = m_EntityAlife.cast_stalker();
    if ((holder && (holder->wounded() || holder->held() || holder->movement().current_params().cover())) || off_ground())
        m = MotionID();

    if (m.valid()) //&& cmp( prev_pose, mXFORM )
    {
        destroy(m_interactive_motion);
        if (false && b_death_anim_velocity)
            m_interactive_motion = xr_new<imotion_velocity>();
        else
            m_interactive_motion = xr_new<imotion_position>();
        m_interactive_motion->setup(m, m_pPhysicsShell, hit_angle);
    }
    else
        DestroyIKController();

    if (is_imotion(m_interactive_motion))
        m_interactive_motion->play();

    m_character_shell_control.set_fatal_impulse(H);

    if (!is_imotion(m_interactive_motion))
    {
        EndActivateFreeShell(H.who, start, death_position, velocity);
        m_flags.set(fl_block_hit, TRUE);
    }
}
const u32 hit_valide_time = 1000;
void CCharacterPhysicsSupport::in_Hit(SHit& H, bool is_killing)
{
    m_sv_hit = H;
    m_sv_hit_by = H.who;
    m_hit_valide_time = Device.dwTimeGlobal + hit_valide_time;
    if (esRemoved == m_eState)
        return;
    if (m_flags.test(fl_block_hit))
    {
        VERIFY2(!m_EntityAlife.g_Alive(),
            make_string("entity [%s][%d] is dead", m_EntityAlife.Name(), m_EntityAlife.ID()).c_str());
        if (Device.dwTimeGlobal - m_EntityAlife.GetLevelDeathTime() >= 2000)
            m_flags.set(fl_block_hit, FALSE);
        else
            return;
    }

    // A body that comes apart limb by limb is not replaced by bones.
    if (m_EntityAlife.g_Alive() && is_killing && H.type() == ALife::eHitTypeExplosion && H.damage() > 70.f &&
        !(m_gore && m_gore->comes_apart()))
        CPHDestroyable::Destroy();

    if ((!m_EntityAlife.g_Alive() || is_killing))
        m_character_shell_control.set_kill_hit(H);

    if (!m_pPhysicsShell && is_killing)
        KillHit(H);

    const bool leans = !is_killing && gives_way();
    if (leans)
    {
        CInventoryOwner* const owner = m_EntityAlife.cast_inventory_owner();
        m_hit_springs.strike(m_EntityAlife, H, owner && owner->inventory().ActiveItem());
    }
    if (m_flags.test(fl_use_hit_anims) && Type() != etBitting &&
        !m_flags.test(fl_death_anim_on)) //&& Type() == etStalker
    {
        // Where the springs move the body the clips of a light blow are but a hint beside them.
        constexpr float heavy_blow = 50.f, hint = 0.3f; // N s
        const float share = leans ? std::clamp(H.phys_impulse() / heavy_blow, hint, 1.f) : 1.f;
        m_hit_animations.PlayHitMotion(H.direction(), H.bone_space_position(), H.bone(), m_EntityAlife, share);
    }

    if (!(m_pPhysicsShell && m_pPhysicsShell->isActive()))
    {
        if (!is_killing && m_EntityAlife.g_Alive())
            m_PhysicMovementControl->ApplyHit(H.direction(), H.phys_impulse(), H.type());
    }
    else
    {
        const float impulse = m_gore ? m_gore->kick(*m_pPhysicsShell, H) : H.phys_impulse();
        m_pPhysicsShell->applyHit(H.bone_space_position(), H.direction(), impulse, H.bone(), H.type());
    }
}

IC void CCharacterPhysicsSupport::UpdateDeathAnims()
{
    VERIFY(m_pPhysicsShell->isFullActive());

    if (!m_flags.test(fl_death_anim_on) &&
        !is_imotion(
            m_interactive_motion)) //! m_flags.test(fl_use_death_motion)//!b_death_anim_on&&m_pPhysicsShell->isFullActive()
    {
        DestroyIKController();
        smart_cast<IKinematicsAnimated*>(m_EntityAlife.Visual())->PlayCycle("death_init");
        m_flags.set(fl_death_anim_on, TRUE);
    }
}

void CCharacterPhysicsSupport::FallOn()
{
    look_at_death(&m_sv_hit);
    m_dying.hold(*m_pPhysicsShell);
}

void CCharacterPhysicsSupport::Strain(const SHit& hit)
{
    if (m_gore)
        m_gore->strike(hit);
}

bool CCharacterPhysicsSupport::LetsWeaponGo(const u16 bone)
{
    const IKinematics& model = *smart_cast<IKinematics*>(m_EntityAlife.Visual());
    int left = -1, right = -1, finger = -1;
    m_EntityAlife.g_WeaponBones(left, right, finger);
    if (!m_weapon_attach_bone || right < 0 || !gore::branch(model, bone).test(u16(right)))
        return false;
    if (CInventoryOwner* const owner = m_EntityAlife.cast_inventory_owner())
        if (const PIItem weapon = owner->inventory().ActiveItem())
            weapon->SetDropManual(TRUE);
    return true;
}

void CCharacterPhysicsSupport::ComeApart()
{
    if (!m_gore)
        return;
    if (m_gore->gives())
    {
        // A motion of death moves whole bodies only.
        if (is_imotion(m_interactive_motion))
        {
            m_interactive_motion->give_up();
            FallOn();
        }
        else if (m_gore->tear(*m_pPhysicsShell, [this](const u16 bone) { return LetsWeaponGo(bone); }))
            PHSplit();
    }
    m_gore->bleed();
}

gore::Stabs* CCharacterPhysicsSupport::stabs() { return m_gore ? &m_gore->stabs() : nullptr; }

void CCharacterPhysicsSupport::in_UpdateCL()
{
    if (m_eState == esRemoved)
    {
        return;
    }
    update_animation_collision();
    if (m_gore)
        m_gore->stabs().update();
    if (m_pPhysicsShell)
    {
        VERIFY(m_pPhysicsShell->isFullActive());
        m_pPhysicsShell->SetRagDoll(); //Теперь шела относиться к классу объектов cbClassRagDoll

        ComeApart();

        if (!is_imotion(m_interactive_motion)) //! m_flags.test(fl_use_death_motion)
            m_pPhysicsShell->InterpolateGlobalTransform(&mXFORM);
        else
        {
            m_interactive_motion->update();
            if (!is_imotion(m_interactive_motion))
                FallOn();
        }

        UpdateDeathAnims();

        m_dying.update(*m_pPhysicsShell);
        m_character_shell_control.Stiffen(*m_pPhysicsShell);
        return;
    }
    if (IKinematics* const model = smart_cast<IKinematics*>(m_EntityAlife.Visual()))
        m_hit_springs.update(*model, Device.fTimeDelta);
    if (ik_controller())
    {
        update_interactive_anims();

        // Nobody sees the feet of a creature farther than ph_ik_dist metres. The actor's are near whatever the
        // camera does. Who sits in a seat stands on nothing.
        extern float g_ph_ik_dist;
        const bool near_enough = m_eType == etActor || g_ph_ik_dist <= 0.f ||
            Device.vCameraPosition.distance_to_sqr(m_EntityAlife.Position()) <= g_ph_ik_dist * g_ph_ik_dist;
        ik_controller()->Update(near_enough && !m_EntityAlife.sitting());
    }
}

void CCharacterPhysicsSupport::CreateSkeleton(CPhysicsShell*& pShell)
{
    R_ASSERT2(!pShell, "pShell already initialized!!");
    if (!m_EntityAlife.Visual())
        return;
    pShell = P_create_Shell();

    IKinematics* k = smart_cast<IKinematics*>(m_EntityAlife.Visual());

    phys_shell_verify_object_model(m_EntityAlife);
    pShell->preBuild_FromKinematics(k);

    pShell->mXFORM.set(mXFORM);

    pShell->SmoothElementsInertia(0.3f);
    pShell->set_PhysicsRefObject(&m_EntityAlife);
    SAllDDOParams disable_params;
    disable_params.Load(smart_cast<IKinematics*>(m_EntityAlife.Visual())->LL_UserData());
    pShell->set_DisableParams(disable_params);

    pShell->Build();
}

bool CCharacterPhysicsSupport::DoCharacterShellCollide()
{
    if (m_eType == etStalker)
    {
        CAI_Stalker* OBJ = smart_cast<CAI_Stalker*>(&m_EntityAlife);
        VERIFY(OBJ);
        return !OBJ->wounded();
    }
    return true;
}

bool CCharacterPhysicsSupport::CollisionCorrectObjPos(const Fvector& start_from, bool character_create /*=false*/)
{
    Fvector shift;
    shift.set(0, 0, 0);
    Fbox box;
    if (character_create)
        box.set(movement()->Box());
    else
    {
        if (m_pPhysicsShell)
        {
            VERIFY(m_pPhysicsShell->isFullActive());
            Fvector sz, c;
            get_box(m_pPhysicsShell, mXFORM, sz, c);
            box.setb(Fvector().sub(c, m_EntityAlife.Position()), Fvector(sz).mul(0.5f));
        }
        else
            box.set(m_EntityAlife.BoundingBox());
    }

    Fvector vbox;
    Fvector activation_pos;
    box.get_CD(activation_pos, vbox);
    shift.add(activation_pos);
    vbox.mul(2.f);
    activation_pos.add(shift, m_EntityAlife.Position());
    bool not_collide_characters = !DoCharacterShellCollide() && !character_create;
    bool set_rotation = !character_create;

    Fvector activation_res;
    const bool ret = ActivateShapeCharacterPhysicsSupport(
        m_EntityAlife, vbox, activation_pos, mXFORM, not_collide_characters, set_rotation, activation_res);
    m_EntityAlife.Position().sub(activation_res, shift);
    return ret;
}

void CCharacterPhysicsSupport::set_movement_position(const Fvector& pos)
{
    VERIFY(movement());

    CollisionCorrectObjPos(pos, true);

    movement()->SetPosition(m_EntityAlife.Position());
}
void CCharacterPhysicsSupport::ForceTransform(const Fmatrix& m)
{
    if (!m_EntityAlife.g_Alive())
        return;
    VERIFY(_valid(m));
    m_EntityAlife.XFORM().set(m);
    if (movement()->CharacterExist())
        movement()->EnableCharacter();
    set_movement_position(m.c);
    movement()->SetVelocity(0, 0, 0);
}
static const u32 physics_shell_animated_destroy_delay = 3000;
void CCharacterPhysicsSupport::destroy_animation_collision()
{
    xr_delete(m_physics_shell_animated);
    m_physics_shell_animated_time_destroy = u32(-1);
}
void CCharacterPhysicsSupport::create_animation_collision()
{
    m_physics_shell_animated_time_destroy = Device.dwTimeGlobal + physics_shell_animated_destroy_delay;
    if (m_physics_shell_animated)
        return;
    m_physics_shell_animated = xr_new<physics_shell_animated>(&m_EntityAlife, true);
}

void CCharacterPhysicsSupport::update_animation_collision()
{
    if (animation_collision())
    {
        animation_collision()->update(mXFORM);
        if (Device.dwTimeGlobal > m_physics_shell_animated_time_destroy)
            destroy_animation_collision();
    }
}
void CCharacterPhysicsSupport::ActivateShell(IGameObject* who)
{
    R_ASSERT(_valid(m_EntityAlife.Position()));
    Fvector start;
    start.set(m_EntityAlife.Position());
    Fvector velocity;
    Fvector death_position;
    CreateShell(who, death_position, velocity);
    EndActivateFreeShell(who, start, death_position, velocity);
    VERIFY(m_pPhysicsShell);
    m_pPhysicsShell->Enable();
    if (!m_dying.looked())
        m_pPhysicsShell->set_LinearVel(Fvector().set(0, -1, 0));
}
bool CCharacterPhysicsSupport::has_shell_collision_place(const CPhysicsShellHolder* obj) const
{
    return obj && m_active_item_obj == obj;
}
void CCharacterPhysicsSupport::on_child_shell_activate(CPhysicsShellHolder* obj)
{
    if (!has_shell_collision_place(obj))
        return;

    VERIFY(obj->PPhysicsShell());

    RemoveActiveWeaponCollision();
}

void CCharacterPhysicsSupport::RemoveActiveWeaponCollision()
{
    VERIFY(m_pPhysicsShell);
    VERIFY(m_weapon_attach_bone);
    VERIFY(!m_weapon_geometry.empty());
    Fmatrix m0;
    m_weapon_geometry.front()->get_xform(m0);
    CPhysicsElement* root = m_active_item_obj->PPhysicsShell()->get_ElementByStoreOrder(0);
    Fmatrix m1;
    root->geometry(0)->get_xform(m1);

    Fmatrix me;
    root->GetGlobalTransformDynamic(&me);

    Fmatrix m1_to_e = Fmatrix().mul_43(Fmatrix().invert(m1), me);

    Fmatrix m0e = Fmatrix().mul_43(m0, m1_to_e);
    root->SetTransform(m0e);

    m_weapon_attach_bone->drop_geometry(m_weapon_geometry);

    Fvector a_vel, l_vel;
    const Fvector mc = root->mass_Center();
    m_weapon_attach_bone->GetPointVel(l_vel, mc);
    m_weapon_attach_bone->get_AngularVel(a_vel);

    root->set_AngularVel(a_vel);
    root->set_LinearVel(l_vel);

    m_weapon_attach_bone = nullptr;
    m_active_item_obj = nullptr;

    bone_fix_clear();
}
void CCharacterPhysicsSupport::bone_fix_clear()
{
    if (IKinematics* K = smart_cast<IKinematics*>(m_EntityAlife.Visual()))
    {
        for (weapon_bone_fix& fix : m_weapon_bone_fixes)
            K->RemoveLayer(fix.layer);
    }
    m_weapon_bone_fixes.clear();
}

void CCharacterPhysicsSupport::bone_chain_disable(u16 bone, u16 r_bone, IKinematics& K)
{
    VERIFY(&K);
    u16 bid = bone;

    while (bid != r_bone && bid != K.LL_GetBoneRoot())
    {
        const u16 parent = K.LL_GetData(bid).GetParentID();
        if (std::ranges::find(m_weapon_bone_fixes, bid, &weapon_bone_fix::bone) == m_weapon_bone_fixes.end())
        {
            Fmatrix in_parent;
            in_parent.mul_43(Fmatrix().invert(K.LL_GetTransform(parent)), K.LL_GetTransform(bid));
            m_weapon_bone_fixes.push_back(
                {bid, K.AddLayer({.bone = bid, .kind = poses::LayerKind::ParentPlace, .value = in_parent})});
        }
        bid = parent;
    }
}

void CCharacterPhysicsSupport::AddActiveWeaponCollision()
{
    if (m_eType != etStalker)
        return;
    VERIFY(!m_weapon_attach_bone);
    VERIFY(!m_active_item_obj);
    VERIFY(m_weapon_geometry.empty());
    VERIFY(m_weapon_bone_fixes.empty());

    CInventoryOwner* inv_owner = smart_cast<CInventoryOwner*>(&m_EntityAlife);
    VERIFY(inv_owner);
    PIItem active_weapon_item = inv_owner->inventory().ActiveItem();
    if (!active_weapon_item)
        return;
    int bl = -1, br = -1, br2 = -1;
    m_EntityAlife.g_WeaponBones(bl, br, br2);
    if (br == -1)
        return;

    active_weapon_item->UpdateXForm();

    CPhysicsShell* weapon_shell = P_build_Shell(&active_weapon_item->object(), true, (BONE_P_MAP*)nullptr, true);

    VERIFY(m_pPhysicsShell);
    CPhysicsElement* weapon_attach_bone = m_pPhysicsShell->get_PhysicsParrentElement((u16)br);

    bone_chain_disable((u16)br, weapon_attach_bone->m_SelfID, *m_pPhysicsShell->PKinematics());
    if (bl != br && bl != -1)
    {
        CPhysicsElement* p = m_pPhysicsShell->get_PhysicsParrentElement((u16)bl);
        VERIFY(p);
        bone_chain_disable((u16)bl, p->m_SelfID, *m_pPhysicsShell->PKinematics());
    }
    if (br2 != bl && br2 != br && br2 != -1)
    {
        [[maybe_unused]] auto p = m_pPhysicsShell->get_PhysicsParrentElement((u16)br2);
        VERIFY(p);
        bone_chain_disable((u16)br2, weapon_attach_bone->m_SelfID, *m_pPhysicsShell->PKinematics());
    }

    weapon_attach_bone->take_geometry(*weapon_shell->get_ElementByStoreOrder(0), m_weapon_geometry);
    m_weapon_attach_bone = weapon_attach_bone;
    m_active_item_obj = &(active_weapon_item->object());

    destroy_physics_shell(weapon_shell);
}

void CCharacterPhysicsSupport::CreateShell(IGameObject* who, Fvector& dp, Fvector& velocity)
{
    xr_delete(m_interactive_animation);
    destroy_animation_collision();
    IKinematics* K = smart_cast<IKinematics*>(m_EntityAlife.Visual());
    // animation movement controller issues
    bool anim_mov_ctrl = m_EntityAlife.animation_movement_controlled();
    // The root does not move by the long motion it is in until the shell stands. A death motion moves it after that.
    const poses::Layer still_root{.bone = K->LL_GetBoneRoot(), .kind = poses::LayerKind::ModelPlace};
    poses::LayerId held_root{};
    Fmatrix start_xform;
    start_xform.identity();
    if (anim_mov_ctrl)
    {
        m_EntityAlife.animation_movement()->ObjStartXform(start_xform);

        m_EntityAlife.destroy_anim_mov_ctrl();
        held_root = K->AddLayer(still_root);
    }
    //
    u16 anim_root = K->LL_GetBoneRoot();
    u16 physics_root = anim_root;

    if (m_eType != etBitting)
    {
        physics_root = K->LL_BoneID("bip01_pelvis");
        K->LL_SetBoneRoot(physics_root);
    }
    //
    if (!m_physics_skeleton)
        CreateSkeleton(m_physics_skeleton);

    if (m_eType == etActor && m_eState == esRemoved)
    {
        K->RemoveLayer(held_root);
        return;
    }

    //////////////////////this needs to evaluate object box//////////////////////////////////////////////////////
    if (m_eType != etBitting)
        K->LL_SetBoneRoot(anim_root);

    for (u16 I = 0; I < K->LL_BoneCount(); ++I)
        K->LL_GetBoneInstance(I).unlink_body();
    K->CalculateBones_Invalidate();
    K->CalculateBones(TRUE);
    if (m_eType != etBitting)
        K->LL_SetBoneRoot(physics_root);
    ////////////////////////////////////////////////////////////////////////////

    if (m_pPhysicsShell)
    {
        K->ClearLayers();
        return;
    }

    // One that a motion carries goes by it, which the poses of the motion tell.
    if (anim_mov_ctrl)
        velocity.set(0.f, 0.f, 0.f);
    else
        m_PhysicMovementControl->GetCharacterVelocity(velocity);

    if (!m_PhysicMovementControl->CharacterExist())
        dp.set(m_EntityAlife.Position());
    else
        m_PhysicMovementControl->GetDeathPosition(dp);
    m_PhysicMovementControl->DestroyCharacter();

    // shell create
    R_ASSERT2(m_physics_skeleton, "No skeleton created!!");
    m_pPhysicsShell = m_physics_skeleton;
    m_physics_skeleton = nullptr;
    m_character_shell_control.BodyFalls();
    m_pPhysicsShell->set_Kinematics(K);
    m_pPhysicsShell->RunSimulation();
    m_pPhysicsShell->mXFORM.set(mXFORM);
    m_pPhysicsShell->SetCallbacks();

    if (!DoCharacterShellCollide())
        m_pPhysicsShell->DisableCharacterCollision();

    if (m_eType != etBitting)
        K->LL_SetBoneRoot(anim_root);

    K->CalculateBones_Invalidate();
    K->CalculateBones(TRUE);

    if (m_eType != etBitting)
        K->LL_SetBoneRoot(physics_root);

    m_flags.set(fl_death_anim_on, FALSE);
    m_eState = esDead;
    m_flags.set(fl_skeleton_in_shell, TRUE);

    // The bodies stand in the pose the creature was seen in; what turned its bones has no say any more.
    m_hit_springs.stop(*K);
    K->ClearLayers();
    if (anim_mov_ctrl)
        held_root = K->AddLayer(still_root);

    m_pPhysicsShell->SetIgnoreSmall();
    AddActiveWeaponCollision();
    K->RemoveLayer(held_root);
}
void CCharacterPhysicsSupport::EndActivateFreeShell(
    IGameObject* who, const Fvector& inital_entity_position, const Fvector& dp, const Fvector& velocity)
{
    VERIFY(m_pPhysicsShell);
    VERIFY(m_eState == esDead);

    // Who is held dies where he is held: there was room for him, and who holds him stands within his box.
    const CAI_Stalker* const man = m_EntityAlife.cast_stalker();
    if (!off_ground() && !(man && man->held()))
        CollisionCorrectObjPos(dp);
    m_pPhysicsShell->SetGlTransformDynamic(mXFORM);

    // fly back after correction
    FlyTo(Fvector().sub(inital_entity_position, m_EntityAlife.Position()));

    Fvector v = velocity;
    m_character_shell_control.apply_start_velocity_factor(who, v);

    if (!m_dying.looked())
        m_pPhysicsShell->set_LinearVel(v);
    // actualize
    m_pPhysicsShell->GetGlobalTransformDynamic(&mXFORM);
    m_pPhysicsShell->mXFORM.set(mXFORM);

    IKinematics* K = smart_cast<IKinematics*>(m_EntityAlife.Visual());

    K->CalculateBones_Invalidate();
    K->CalculateBones(TRUE);
    m_dying.fall(*m_pPhysicsShell, v);
}

void CCharacterPhysicsSupport::in_ChangeVisual()
{
    m_dying.stop();
    if (m_gore)
        m_gore->forget();
    if (IKinematics* const model = smart_cast<IKinematics*>(m_EntityAlife.Visual()))
        m_hit_springs.stop(*model);
    IKinematicsAnimated* KA = smart_cast<IKinematicsAnimated*>(m_EntityAlife.Visual());
    if (m_ik_controller)
    {
        DestroyIKController();
        if (KA)
            CreateIKController();
    }
    xr_delete(m_interactive_animation);
    destroy_animation_collision();
    destroy(m_interactive_motion);

    if (KA)
    {
        m_death_anims.setup(KA, m_EntityAlife.cNameSect().c_str(), pSettings);
        if (Type() != etBitting)
            m_hit_animations.SetupHitMotions(*KA);
    }

    if (!m_physics_skeleton && !m_pPhysicsShell)
        return;

    if (m_pPhysicsShell)
    {
        VERIFY(m_eType != etStalker);
        if (m_physics_skeleton)
        {
            m_EntityAlife.processing_deactivate();
            m_physics_skeleton->Deactivate();
            xr_delete(m_physics_skeleton);
        }
        if (m_EntityAlife.Visual())
            CreateSkeleton(m_physics_skeleton);
        if (m_pPhysicsShell)
            m_pPhysicsShell->Deactivate();
        xr_delete(m_pPhysicsShell);
        if (m_EntityAlife.Visual())
            ActivateShell(nullptr);
    }
}

bool CCharacterPhysicsSupport::CanRemoveObject()
{
    if (m_eType == etActor)
    {
        return false;
    }
    else
    {
        return !m_EntityAlife.IsPlaying();
    }
}

void CCharacterPhysicsSupport::PHGetLinearVell(Fvector& velocity)
{
    if (m_pPhysicsShell && m_pPhysicsShell->isActive())
    {
        m_pPhysicsShell->get_LinearVel(velocity);
    }
    else
        movement()->GetCharacterVelocity(velocity);
}

void CCharacterPhysicsSupport::CreateIKController()
{
    VERIFY(!m_ik_controller);
    m_ik_controller = xr_new<CIKLimbsController>();
    m_ik_controller->Create(&m_EntityAlife);
}
void CCharacterPhysicsSupport::DestroyIKController()
{
    if (!m_ik_controller)
        return;
    m_ik_controller->Destroy(&m_EntityAlife);
    xr_delete(m_ik_controller);
}

void CCharacterPhysicsSupport::set_collision_hit_callback(ICollisionHitCallback* cc)
{
    xr_delete(m_collision_hit_callback);
    m_collision_hit_callback = cc;
}
ICollisionHitCallback* CCharacterPhysicsSupport::get_collision_hit_callback() { return m_collision_hit_callback; }
void CCharacterPhysicsSupport::FlyTo(const Fvector& disp)
{
    R_ASSERT(m_pPhysicsShell);
    if (!fis_zero(disp.magnitude(), EPS_L))
        m_pPhysicsShell->TransformPosition(Fmatrix().translate(m_pPhysicsShell->free_way(disp)));
}

void CCharacterPhysicsSupport::on_create_anim_mov_ctrl()
{
    VERIFY(!anim_mov_state.active);
    m_PhysicMovementControl->SetNonInteractive(true);
    anim_mov_state.active = true;
}

void CCharacterPhysicsSupport::on_destroy_anim_mov_ctrl()
{
    VERIFY(anim_mov_state.active);
    m_PhysicMovementControl->SetNonInteractive(false);
    anim_mov_state.active = false;
}

bool CCharacterPhysicsSupport::is_interactive_motion() { return is_imotion(m_interactive_motion); }
bool CCharacterPhysicsSupport::can_drop_active_weapon()
{
    return !is_interactive_motion() && m_flags.test(fl_death_anim_on);
};

void CCharacterPhysicsSupport::in_Die()
{
    if (m_hit_valide_time < Device.dwTimeGlobal || !m_sv_hit.is_valide() || m_sv_hit_by != m_sv_hit.who)
    {
        if (!m_pPhysicsShell)
            look_at_death(nullptr);
        ActivateShell(nullptr);
        m_PhysicMovementControl->DestroyCharacter();
        return;
    }
    in_Hit(m_sv_hit, true);
}

u16 CCharacterPhysicsSupport::PHGetSyncItemsNumber()
{
    if (movement()->CharacterExist())
        return 1;
    else
        return m_EntityAlife.CPhysicsShellHolder::PHGetSyncItemsNumber();
}
CPHSynchronize* CCharacterPhysicsSupport::PHGetSyncItem(u16 item)
{
    if (movement()->CharacterExist())
        return movement()->GetSyncItem();
    else
        return m_EntityAlife.CPhysicsShellHolder::PHGetSyncItem(item);
}
