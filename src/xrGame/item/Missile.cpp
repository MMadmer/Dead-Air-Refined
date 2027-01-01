#include "StdAfx.h"
#include "item/Missile.h"
#include "base/combat/WeaponMount.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrEngine/CameraBase.h"
#include "alife/xrServer_Objects_ALife.h"
#include "object/Level.h"
#include "xrEngine/xr_level_controller.h"
#include "Include/xrRender/Kinematics.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrPhysics/MathUtils.h"
#include "object/CharacterPhysicsSupport.h"
#include "item/Inventory.h"
#include "xrEngine/IGame_Persistent.h"
#include "item/thrown_data.h"

#include "xrUICore/ProgressBar/UIProgressShape.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "object/PhysicsShellHolder.h"
#include "item/attachable_item.h"
#include "item/attachment_owner.h"
#include "base/combat/StateTimeline.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "object/IPlayer.h"
#include "object/PHMovementControl.h"
#include "object/PHShellCreator.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/inventory_space.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "base/xrServer_Space.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUIProgressShape* g_MissileForceShape = nullptr;

void create_force_progress()
{
    VERIFY(!g_MissileForceShape);
    CUIXml uiXml;
    uiXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "grenade.xml");

    g_MissileForceShape = xr_new<CUIProgressShape>();
    CUIXmlInitBase::InitProgressShape(uiXml, "progress", 0, g_MissileForceShape);
}

CMissile::CMissile() { m_dwStateTime = 0; }
CMissile::~CMissile() {}
void CMissile::reinit()
{
    inherited::reinit();
    m_throw = false;
    m_constpower = false;
    m_fThrowForce = 0;
    m_dwDestroyTime = 0xffffffff;
    SetPending(FALSE);
    m_fake_missile = nullptr;
    SetState(eHidden);
}

void CMissile::Load(LPCSTR section)
{
    inherited::Load(section);

    m_fMinForce = pSettings->r_float(section, "force_min");
    m_fConstForce = pSettings->r_float(section, "force_const");
    m_fMaxForce = pSettings->r_float(section, "force_max");
    m_fForceGrowSpeed = pSettings->r_float(section, "force_grow_speed");

    m_dwDestroyTimeMax = pSettings->r_u32(section, "destroy_time");

    m_vThrowPoint = pSettings->r_fvector3(section, "throw_point");
    m_vThrowDir = pSettings->r_fvector3(section, "throw_dir");

    m_ef_weapon_type = READ_IF_EXISTS(pSettings, r_u32, section, "ef_weapon_type", u32(-1));
}

bool CMissile::net_Spawn(CSE_Abstract* DC)
{
    BOOL l_res = inherited::net_Spawn(DC);

    dwXF_Frame = 0xffffffff;

    m_throw_direction.set(0.0f, 1.0f, 0.0f);
    m_throw_matrix.identity();

    return l_res;
}

void CMissile::net_Destroy()
{
    inherited::net_Destroy();
    m_fake_missile = nullptr;
    m_dwStateTime = 0;
}

void CMissile::OnActiveItem()
{
    SwitchState(eShowing);
    inherited::OnActiveItem();
    SetState(eIdle);
    SetNextState(eIdle);
}

void CMissile::OnHiddenItem()
{
    //. -Hide
    SwitchState(eHiding);
    //-

    inherited::OnHiddenItem();
    SetState(eHidden);
    SetNextState(eHidden);
}

void CMissile::spawn_fake_missile()
{
    if (!getDestroy())
    {
        CSE_Abstract* object = Level().spawn_item(cNameSect().c_str(), Position(),
            ai_location().level_vertex_id(), ID(), true);

        CSE_ALifeObject* alife_object = smart_cast<CSE_ALifeObject*>(object);
        VERIFY(alife_object);
        alife_object->m_flags.set(CSE_ALifeObject::flCanSave, FALSE);

        NET_Packet P;
        object->Spawn_Write(P, TRUE);
        Level().Send(P);
        F_entity_Destroy(object);
    }
}

void CMissile::OnH_A_Chield()
{
    inherited::OnH_A_Chield();

    if (!m_fake_missile && !smart_cast<CMissile*>(H_Parent()))
        spawn_fake_missile();
}

void CMissile::OnH_B_Independent(bool just_before_destroy)
{
    inherited::OnH_B_Independent(just_before_destroy);

    if (!just_before_destroy)
    {
        VERIFY(PPhysicsShell());
        PPhysicsShell()->SetAirResistance(0.f, 0.f);
        PPhysicsShell()->set_DynamicScales(1.f, 1.f);

        if (GetState() == eThrow)
        {
            Msg("Throw on reject");
            Throw();
        }
    }

    if (!m_dwDestroyTime)
    {
        DestroyObject();
        return;
    }
}

void CMissile::UpdateCL()
{
    m_dwStateTime += Device.dwTimeDelta;

    inherited::UpdateCL();

    if (GetState() == eReady)
    {
        if (m_throw)
        {
            SwitchState(eThrow);
        }
        else
        {
            if (player_of(H_Parent()))
            {
                m_fThrowForce += (m_fForceGrowSpeed * Device.dwTimeDelta) * .001f;
                clamp(m_fThrowForce, m_fMinForce, m_fMaxForce);
            }
        }
    }
    // Everybody but the player is seen from aside: his own hand lets go.
    else if (GetState() == eThrow && m_in_hand && H_Parent() && !player_of(H_Parent()))
    {
        CEntity* const holder = smart_cast<CEntity*>(H_Parent());
        if (combat::IWeaponMount* const hands = holder ? holder->weapon_mount() : nullptr; hands && hands->may_fire())
            Throw();
    }
}
void CMissile::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);
    if (!H_Parent() && getVisible() && m_pPhysicsShell)
    {
        if (m_dwDestroyTime <= Level().timeServer())
        {
            m_dwDestroyTime = 0xffffffff;
            VERIFY(!m_pInventory);
            Destroy();
            return;
        }
    }
}

void CMissile::State(u32 state, u32 oldState)
{
    switch (state)
    {
    case eShowing:
    {
        SetPending(TRUE);
        PlayHUDMotion("anm_show", "anim_show", FALSE, this, GetState());
    }
    break;
    case eIdle:
    {
        SetPending(FALSE);
        PlayAnimIdle();
    }
    break;
    case eHiding:
    {
        if (H_Parent())
        {
            if (oldState != eHiding)
            {
                SetPending(TRUE);
                PlayHUDMotion("anm_hide", "anim_hide", TRUE, this, GetState());
            }
        }
    }
    break;
    case eHidden:
    {
        if (true /*GetHUD()*/)
        {
            StopCurrentAnimWithoutCallback();
        };

        if (H_Parent())
        {
            setVisible(FALSE);
            setEnabled(FALSE);
        };
        SetPending(FALSE);
    }
    break;
    case eThrowStart:
    {
        SetPending(TRUE);
        m_fThrowForce = m_fMinForce;
        PlayHUDMotion("anm_throw_begin", "anim_throw_begin", TRUE, this, GetState());
    }
    break;
    case eReady: { PlayHUDMotion("anm_throw_idle", "anim_throw_idle", TRUE, this, GetState());
    }
    break;
    case eThrow:
    {
        SetPending(TRUE);
        m_throw = false;
        m_in_hand = true;
        PlayHUDMotion("anm_throw", "anim_throw_act", TRUE, this, GetState());
    }
    break;
    case eThrowEnd:
    {
        PlayHUDMotion("anm_throw_end", "anim_throw_end", TRUE, this, GetState());
        SwitchState(eShowing);
    }
    break;
    }
}

void CMissile::OnStateSwitch(u32 S, u32 oldState)
{
    m_dwStateTime = 0;
    inherited::OnStateSwitch(S, oldState);
    State(S, oldState);
}

void CMissile::OnAnimationEnd(u32 state)
{
    switch (state)
    {
    case eHiding:
    {
        setVisible(FALSE);
        SwitchState(eHidden);
    }
    break;
    case eShowing:
    {
        setVisible(TRUE);
        SwitchState(eIdle);
    }
    break;
    case eThrowStart:
    {
        if (!m_fake_missile && !smart_cast<CMissile*>(H_Parent()))
            spawn_fake_missile();

        if (m_throw)
            SwitchState(eThrow);
        else
            SwitchState(eReady);
    }
    break;
    case eThrow:
    {
        // The swing was not seen, for a clip of its own: it goes now at the latest.
        if (m_in_hand && H_Parent() && !player_of(H_Parent()))
            Throw();
        SwitchState(eThrowEnd);
    }
    break;
    case eThrowEnd: { SwitchState(eShowing);
    }
    break;
    default: inherited::OnAnimationEnd(state);
    }
}

void CMissile::OnStateAct(u32 state)
{
    inherited::OnStateAct(state);
    if (state == eThrow && !m_throw && player_of(H_Parent()) && m_timeline.given(combat::Moment::Act) == 1)
        Throw();
}

void CMissile::UpdatePosition(const Fmatrix& trans) { XFORM().mul(trans, offset()); }
void CMissile::UpdateXForm()
{
    if (Device.dwFrame != dwXF_Frame)
    {
        dwXF_Frame = Device.dwFrame;

        if (!H_Parent())
            return;

        // Get access to entity and its visual
        CEntityAlive* E = smart_cast<CEntityAlive*>(H_Parent());

        if (!E)
            return;

        const CInventoryOwner* parent = smart_cast<const CInventoryOwner*>(E);
        if (parent && parent->attached(this))
            return;

        IKinematics* V = smart_cast<IKinematics*>(E->Visual());
        VERIFY(V);

        // Get matrices
        int boneL = -1, boneR = -1, boneR2 = -1;
        E->g_WeaponBones(boneL, boneR, boneR2);
        if (boneR == -1)
            return;

        boneL = boneR2;

        V->CalculateBones();
        Fmatrix& mL = V->LL_GetTransform(u16(boneL));
        Fmatrix& mR = V->LL_GetTransform(u16(boneR));

        // Calculate
        Fmatrix mRes;
        Fvector R, D, N;
        D.sub(mL.c, mR.c);
        D.normalize_safe();
        R.crossproduct(mR.j, D);
        R.normalize_safe();
        N.crossproduct(D, R);
        N.normalize_safe();
        mRes.set(R, N, D, mR.c);
        mRes.mulA_43(E->XFORM());
        UpdatePosition(mRes);
    }
}

void CMissile::setup_throw_params()
{
    CEntity* entity = smart_cast<CEntity*>(H_Parent());
    VERIFY(entity);
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(H_Parent());
    VERIFY(inventory_owner);

    combat::Line line{XFORM().c, XFORM().k};
    combat::IWeaponMount* hands = entity->weapon_mount();
    if (hands && this == inventory_owner->inventory().ActiveItem())
        line = hands->aim(throw_point_offset());

    Fmatrix trans;
    trans.identity();
    trans.k.set(line.direction);
    Fvector::generate_orthonormal_basis(trans.k, trans.j, trans.i);
    trans.c.set(line.position);
    m_throw_matrix.set(trans);
    m_throw_direction.set(trans.k);
}

void CMissile::Throw()
{
    Msg("throw [%d]", Device.dwFrame);
    VERIFY(smart_cast<CEntity*>(H_Parent()));
    setup_throw_params();

    m_fake_missile->m_throw_direction = m_throw_direction;
    m_fake_missile->m_throw_matrix = m_throw_matrix;

    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(H_Parent());
    VERIFY(inventory_owner);
    if (inventory_owner->use_default_throw_force())
        m_fake_missile->m_fThrowForce = m_constpower ? m_fConstForce : m_fThrowForce;
    else
        m_fake_missile->m_fThrowForce = inventory_owner->missile_throw_force();

    m_fThrowForce = m_fMinForce;
    m_in_hand = false;

    if (H_Parent())
    {
        Level().Post({ GE_OWNERSHIP_REJECT, ID(), GameEvent::Release{ m_fake_missile->ID() } });
    }
}

void CMissile::OnEvent(const GameEvent& event)
{
    inherited::OnEvent(event);
    switch (event.type)
    {
    case GE_OWNERSHIP_TAKE:
    {
        CMissile* missile = smart_cast<CMissile*>(Level().Objects.net_Find(event.as<GameEvent::Object>().id));
        if (!missile)
            break;
        m_fake_missile = missile;
        missile->H_SetParent(this);
        missile->Position().set(Position());
        break;
    }
    case GE_OWNERSHIP_REJECT:
    {
        const auto& [id, just_before_destroy, position] = event.as<GameEvent::Release>();
        if (m_fake_missile && (id == m_fake_missile->ID()))
            m_fake_missile = nullptr;

        CMissile* missile = smart_cast<CMissile*>(Level().Objects.net_Find(id));
        if (!missile)
        {
            break;
        }
        missile->H_SetParent(nullptr, just_before_destroy);
        break;
    }
    }
}

void CMissile::Destroy()
{
    DestroyObject();
}

// The key that winds the throw up also says when to let go.
bool CMissile::Listens(u16 cmd) const
{
    return inherited::Listens(cmd) || (cmd == kWPN_ZOOM && (GetState() == eThrowStart || GetState() == eReady));
}

bool CMissile::Action(u16 cmd, u32 flags)
{
    if (inherited::Action(cmd, flags))
        return true;

    switch (cmd)
    {
    case kWPN_FIRE:
    {
        m_constpower = true;
        if (flags & CMD_START)
        {
            if (GetState() == eIdle)
            {
                m_throw = true;
                SwitchState(eThrowStart);
            }
        }
        return true;
    }
    break;

    case kWPN_ZOOM:
    {
        m_constpower = false;
        if (flags & CMD_START)
        {
            m_throw = false;
            if (GetState() == eIdle)
                SwitchState(eThrowStart);
            else if (GetState() == eReady)
            {
                m_throw = true;
            }
        }
        else if (GetState() == eReady || GetState() == eThrowStart || GetState() == eIdle)
        {
            m_throw = true;
            if (GetState() == eReady)
                SwitchState(eThrow);
        }
        return true;
    }
    break;
    }
    return false;
}

void CMissile::UpdateFireDependencies_internal()
{
    if (!H_Parent())
        return;

    if (Device.dwFrame != dwFP_Frame)
    {
        dwFP_Frame = Device.dwFrame;

        UpdateXForm();

        if (GetHUDmode() && !IsHidden())
        {
            R_ASSERT(0); // implement this!!!
        }
        else
        {
            // 3rd person
            Fmatrix& parent = H_Parent()->XFORM();
            m_throw_direction.set(m_vThrowDir);
            parent.transform_dir(m_throw_direction);
        }
    }
}

void CMissile::activate_physic_shell()
{
    if (!smart_cast<CMissile*>(H_Parent()))
    {
        inherited::activate_physic_shell();
        return;
    }

    Fvector l_vel;
    l_vel.set(m_throw_direction);
    l_vel.normalize_safe();
    l_vel.mul(m_fThrowForce);

    Fvector a_vel;
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(H_Root());
    if (inventory_owner && inventory_owner->use_throw_randomness())
    {
        float fi, teta, r;
        fi = ::Random.randF(0.f, 2.f * M_PI);
        teta = ::Random.randF(0.f, M_PI);
        const Fvector2& turns = g_thrown_things->spin;
        r = ::Random.randF(turns.x * 2.f * M_PI, turns.y * 2.f * M_PI);
        float rxy = r * _sin(teta);
        a_vel.set(rxy * _cos(fi), rxy * _sin(fi), r * _cos(teta));
    }
    else
        a_vel.set(0.f, 0.f, 0.f);

    XFORM().set(m_throw_matrix);

    CEntityAlive* entity_alive = smart_cast<CEntityAlive*>(H_Root());
    if (entity_alive && entity_alive->character_physics_support())
    {
        Fvector parent_vel;
        entity_alive->character_physics_support()->movement()->GetCharacterVelocity(parent_vel);
        l_vel.add(parent_vel);
    }

    R_ASSERT(!m_pPhysicsShell);
    create_physic_shell();
    m_pPhysicsShell->Activate(m_throw_matrix, l_vel, a_vel);
    m_pPhysicsShell->SetThrown();
    m_pPhysicsShell->change_contact_rules([entity_alive](SPHContactRules& rules) { rules.passes = entity_alive; });
    if (entity_alive)
        m_thrower.set(entity_alive, MakeDelegate<&CMissile::ThrowerGone>(this));
    else
        m_thrower.clear();
    m_pPhysicsShell->SetAirResistance(0.f, 0.f);
    m_pPhysicsShell->set_DynamicScales(1.f, 1.f);

    IKinematics* kinematics = smart_cast<IKinematics*>(Visual());
    VERIFY(kinematics);
    kinematics->CalculateBones_Invalidate();
    kinematics->CalculateBones(TRUE);
}

void CMissile::ThrowerGone(IGameObject* thrower)
{
    CPhysicsShell* shell = PPhysicsShell();
    if (!shell)
        return;
    const IPhysicsShellHolder* gone = smart_cast<CPhysicsShellHolder*>(thrower);
    shell->change_contact_rules([gone](SPHContactRules& rules) {
        if (rules.passes == gone)
            rules.passes = nullptr;
    });
}

void CMissile::create_physic_shell()
{
    CInventoryItemObject::CreatePhysicsShell();
}

void CMissile::setup_physic_shell()
{
    R_ASSERT(!m_pPhysicsShell);
    create_physic_shell();
    m_pPhysicsShell->Activate(XFORM(), 0, XFORM()); //,true
    IKinematics* kinematics = smart_cast<IKinematics*>(Visual());
    R_ASSERT(kinematics);
    kinematics->CalculateBones_Invalidate();
    kinematics->CalculateBones(TRUE);
}

u32 CMissile::ef_weapon_type() const
{
    VERIFY(m_ef_weapon_type != u32(-1));
    return (m_ef_weapon_type);
}

bool CMissile::render_item_ui_query()
{
    bool b_is_active_item = m_pInventory->ActiveItem() == this;
    return b_is_active_item && (GetState() == eReady) && !m_throw && player_of(H_Parent());
}

void CMissile::render_item_ui()
{
    R_ASSERT(player_of(H_Parent()));

    if (!g_MissileForceShape)
        create_force_progress();
    float k = (m_fThrowForce - m_fMinForce) / (m_fMaxForce - m_fMinForce);
    g_MissileForceShape->SetPos(k);
    g_MissileForceShape->Draw();
}
