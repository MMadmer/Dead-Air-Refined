#include "pch_script.h"
#include "object/PhysicObject.h"
#include "xrPhysics/PhysicsShell.h"

#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrEngine/xr_collide_form.h"
#include "xrEngine/cf_dynamic_mesh.h"
#include "xrPhysics/PHSynchronize.h"
#include "xrEngine/game_object_space.h"
#include "base/ai_space.h"
#include "creature/doors_manager.h"
#include "creature/movers.h"

#include "object/moving_bones_snd_player.h"
#include "object/script_binder.h"
#include "xrPhysics/PHNetState.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects.h"
#include "alife/xrServer_Objects_Abstract.h"
#include "object/things_air.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\physical_things.ltx
struct ChainLinks
{
    float least_half, mass, turns;

    void Read(const Tuning::Section& in)
    {
        in(least_half, "least_half");
        in(mass, "mass");
        in(turns, "turns");
    }
};
const Tuning::Table<ChainLinks> g_chain_links{"engine_chain"};
} // namespace

BOOL dbg_draw_doors = false;
CPhysicObject::CPhysicObject()
    : m_type(epotBox), m_mass(0.f), m_collision_hit_callback(nullptr),
      bones_snd_player(nullptr) {}

CPhysicObject::~CPhysicObject() = default;
bool CPhysicObject::net_Spawn(CSE_Abstract* DC)
{
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeObjectPhysic* po = smart_cast<CSE_ALifeObjectPhysic*>(e);
    R_ASSERT(po);
    m_type = EPOType(po->type);
    m_mass = po->mass;
    m_collision_hit_callback = nullptr;
    m_anim_blend = {};
    inherited::net_Spawn(DC);

    create_collision_model();

    CPHSkeleton::Spawn(e);
    setVisible(TRUE);
    setEnabled(TRUE);

    if (!PPhysicsShell()->isBreakable() && !scriptBinder.object() && !CPHSkeleton::IsRemoving())
        SheduleUnregister();

    bones_snd_player = create_moving_bones_snd_player(*this);
    if (bones_snd_player)
        play_bones_sound();
    return TRUE;
}
void CPhysicObject::create_collision_model()
{
    xr_delete(CForm);

    VERIFY(Visual());
    IKinematics* K = Visual()->dcast_PKinematics();
    VERIFY(K);

    CInifile* ini = K->LL_UserData();
    if (ini && ini->section_exist("collide") && ini->line_exist("collide", "mesh") && ini->r_bool("collide", "mesh"))
    {
        CForm = xr_new<CCF_DynamicMesh>(this);
        return;
    }

    CForm = xr_new<CCF_Skeleton>(this);

}
void CPhysicObject::play_bones_sound()
{
    if (!bones_snd_player)
    {
        Msg("! no sound loaded for obj: %s, model :%s - can not play", cName().c_str(), cNameVisual().c_str());
        return;
    }
    if (is_active(bones_snd_player))
        return;
    bones_snd_player->play(*this);
}

void CPhysicObject::stop_bones_sound()
{
    if (!is_active(bones_snd_player))
        return;
    bones_snd_player->stop();
}

void CPhysicObject::set_door_ignore_dynamics()
{
    R_ASSERT(PPhysicsShell());
    PPhysicsShell()->change_contact_rules([](SPHContactRules& rules) { rules.door = true; });
}
void CPhysicObject::unset_door_ignore_dynamics()
{
    R_ASSERT(PPhysicsShell());
    PPhysicsShell()->change_contact_rules([](SPHContactRules& rules) { rules.door = false; });
}

void CPhysicObject::SpawnInitPhysics(CSE_Abstract* D)
{
    CreatePhysicsShell(D);
    RunStartupAnim(D);
    m_mover = movers::make(*this);
    if (m_door)
        ai().doors().on_door_is_built(*m_door);
}

void CPhysicObject::RunStartupAnim(CSE_Abstract* D)
{
    if (Visual() && smart_cast<IKinematics*>(Visual()))
    {
        IKinematicsAnimated* PKinematicsAnimated = nullptr;
        R_ASSERT(Visual() && smart_cast<IKinematics*>(Visual()));
        PKinematicsAnimated = smart_cast<IKinematicsAnimated*>(Visual());
        if (PKinematicsAnimated)
        {
            CSE_Visual* visual = smart_cast<CSE_Visual*>(D);
            R_ASSERT(visual);
            R_ASSERT2(visual->startup_animation.c_str(), "no startup animation");

            m_anim_blend = m_anim_script_callback.play_cycle(PKinematicsAnimated, visual->startup_animation);
        }
        smart_cast<IKinematics*>(Visual())->CalculateBones_Invalidate();
        smart_cast<IKinematics*>(Visual())->CalculateBones(TRUE);
    }
}
IC bool check_blend(const BlendRef& b, LPCSTR name, LPCSTR sect, LPCSTR visual)
{
    return !!b;
}
void CPhysicObject::run_anim_forward()
{
    if (!check_blend(m_anim_blend, cName().c_str(), cNameSect().c_str(), cNameVisual().c_str()))
        return;
    m_anim_blend->playing = true;
    m_anim_blend->stop_at_end_callback = true;
    if (m_anim_blend->speed < 0.f)
        m_anim_blend->speed = -m_anim_blend->speed;
}
void CPhysicObject::run_anim_back()
{
    if (!check_blend(m_anim_blend, cName().c_str(), cNameSect().c_str(), cNameVisual().c_str()))
        return;
    m_anim_blend->playing = true;
    m_anim_blend->stop_at_end_callback = true;
    if (m_anim_blend->speed > 0.f)
        m_anim_blend->speed = -m_anim_blend->speed;
}
void CPhysicObject::stop_anim()
{
    if (!check_blend(m_anim_blend, cName().c_str(), cNameSect().c_str(), cNameVisual().c_str()))
        return;
    m_anim_blend->playing = false;
}

float CPhysicObject::anim_time_get()
{
    if (!check_blend(m_anim_blend, cName().c_str(), cNameSect().c_str(), cNameVisual().c_str()))
        return 0.f;
    return m_anim_blend->timeCurrent;
}
void CPhysicObject::anim_time_set(float time)
{
    if (!check_blend(m_anim_blend, cName().c_str(), cNameSect().c_str(), cNameVisual().c_str()))
        return;
    if (time < 0.f || time > m_anim_blend->timeTotal)
    {
        return;
    }
    m_anim_blend->timeCurrent = time;
    IKinematics* K = smart_cast<IKinematics*>(Visual());
    VERIFY(K);
    K->CalculateBones_Invalidate();
    K->CalculateBones(TRUE);
}

void CPhysicObject::net_Destroy()
{
    inherited::net_Destroy();
    // Not earlier: the scripts of a door may speak of it to the last.
    unregister_door();
    m_mover.reset();
    CPHSkeleton::RespawnInit();
    xr_delete(bones_snd_player);
}

void CPhysicObject::net_Save(NET_Packet& P)
{
    inherited::net_Save(P);
    CPHSkeleton::SaveNetState(P);
}
void CPhysicObject::CreatePhysicsShell(CSE_Abstract* e)
{
    CSE_ALifeObjectPhysic* po = smart_cast<CSE_ALifeObjectPhysic*>(e);
    CreateBody(po);
}

void CPhysicObject::CreateSkeleton(CSE_ALifeObjectPhysic* po)
{
    if (m_pPhysicsShell)
        return;
    if (!Visual())
        return;
    LPCSTR fixed_bones = po->fixed_bones.c_str();
    m_pPhysicsShell = P_build_Shell(this, !po->_flags.test(CSE_PHSkeleton::flActive), fixed_bones);
    ApplySpawnIniToPhysicShell(&po->spawn_ini(), m_pPhysicsShell, fixed_bones[0] != '\0');
    ApplySpawnIniToPhysicShell(
        smart_cast<IKinematics*>(Visual())->LL_UserData(), m_pPhysicsShell, fixed_bones[0] != '\0');
}

void CPhysicObject::Load(LPCSTR section)
{
    inherited::Load(section);
    CPHSkeleton::Load(section);
    m_is_ai_obstacle = pSettings->read_if_exists<bool>(section, "is_ai_obstacle", true);
}

void CPhysicObject::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);
    CPHSkeleton::Update(dt);
}

void CPhysicObject::UpdateCL()
{
    //Если наш физический объект анимированный, то
    //двигаем объект за анимацией
    if (m_pPhysicsShell->PPhysicsShellAnimator())
    {
        m_pPhysicsShell->AnimatorOnFrame();
    }

    m_anim_script_callback.update(*this);
    PHObjectPositionUpdate();

    // What the object carries goes by where it is in this frame.
    inherited::UpdateCL();

    if (!is_active(bones_snd_player))
        return;
    bones_snd_player->update(Device.fTimeDelta, *this);
}
void CPhysicObject::PHObjectPositionUpdate()
{
    if (m_pPhysicsShell)
    {
        if (m_type == epotBox)
        {
            m_pPhysicsShell->Update();
            XFORM().set(m_pPhysicsShell->mXFORM);
        }
        else if (m_pPhysicsShell->PPhysicsShellAnimator())
        {
            Fmatrix m;
            m_pPhysicsShell->InterpolateGlobalTransform(&m);
            XFORM().set(m);
        }
        else
            m_pPhysicsShell->InterpolateGlobalTransform(&XFORM());
    }
}

void CPhysicObject::AddElement(CPhysicsElement* root_e, int id)
{
    IKinematics* K = smart_cast<IKinematics*>(Visual());

    CPhysicsElement* E = P_create_Element();
    CBoneInstance& B = K->LL_GetBoneInstance(u16(id));
    E->mXFORM.set(K->LL_GetTransform(u16(id)));
    Fobb bb = K->LL_GetBox(u16(id));

    if (bb.m_halfsize.magnitude() < g_chain_links->least_half)
    {
        bb.m_halfsize.add(g_chain_links->least_half);
    }
    E->add_Box(bb);
    E->setMass(g_chain_links->mass);
    E->set_ParentElement(root_e);
    B.link_body(E, BodyLink::Settling);
    m_pPhysicsShell->add_Element(E);
    if (!(m_type == epotFreeChain && !root_e))
    {
        CPhysicsJoint* J = P_create_Joint(CPhysicsJoint::full_control, root_e, E);
        J->SetAnchorVsSecondElement(0, 0, 0);
        J->SetAxisDirVsSecondElement(1, 0, 0, 0);
        J->SetAxisDirVsSecondElement(0, 1, 0, 2);
        const float turns = deg2rad(g_chain_links->turns);
        J->SetLimits(-turns, turns, 0);
        J->SetLimits(-turns, turns, 1);
        J->SetLimits(-turns, turns, 2);
        m_pPhysicsShell->add_Joint(J);
    }

    CBoneData& BD = K->LL_GetData(u16(id));
    for (auto& bone : BD.children)
    {
        AddElement(E, bone->GetSelfID());
    }
}

void CPhysicObject::CreateBody(CSE_ALifeObjectPhysic* po)
{
    if (m_pPhysicsShell)
        return;
    IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
    switch (m_type)
    {
    case epotBox:
    {
        m_pPhysicsShell = P_build_SimpleShell(this, m_mass, !po->_flags.test(CSE_ALifeObjectPhysic::flActive));
    }
    break;
    case epotFixedChain:
    case epotFreeChain:
    {
        m_pPhysicsShell = P_create_Shell();
        m_pPhysicsShell->set_Kinematics(pKinematics);
        AddElement(nullptr, pKinematics->LL_GetBoneRoot());
        m_pPhysicsShell->setMass1(m_mass);
    }
    break;

    case epotSkeleton:
    {
        CreateSkeleton(po);
    }
    break;
    }

    m_pPhysicsShell->mXFORM.set(XFORM());
    m_pPhysicsShell->SetAirResistance(g_things_air->air.x, g_things_air->air.y);
    if (pKinematics)
    {
        SAllDDOParams disable_params;
        disable_params.Load(pKinematics->LL_UserData());
        m_pPhysicsShell->set_DisableParams(disable_params);
    }
}

bool CPhysicObject::net_SaveRelevant()
{
    return TRUE; //! m_flags.test(CSE_ALifeObjectPhysic::flSpawnCopy);
}

bool CPhysicObject::UsedAI_Locations() { return (FALSE); }
void CPhysicObject::InitServerObject(CSE_Abstract* D)
{
    CPHSkeleton::InitServerObject(D);
    CSE_ALifeObjectPhysic* l_tpALifePhysicObject = smart_cast<CSE_ALifeObjectPhysic*>(D);
    if (!l_tpALifePhysicObject)
        return;
    l_tpALifePhysicObject->type = u32(m_type);
}
ICollisionHitCallback* CPhysicObject::get_collision_hit_callback() { return m_collision_hit_callback; }
void CPhysicObject::set_collision_hit_callback(ICollisionHitCallback* cc)
{
    xr_delete(m_collision_hit_callback);
    m_collision_hit_callback = cc;
}

//////////////////////////////////////////////////////////////////////////

// network synchronization ----------------------------

void CPhysicObject::net_Export(NET_Packet& P)
{
    P.w_u8(0);
};

//-----------

doors::door* CPhysicObject::register_door()
{
    if (!m_door)
        m_door = ai().doors().register_door(*this);
    return m_door;
}

void CPhysicObject::unregister_door()
{
    if (m_door)
        ai().doors().unregister_door(m_door);
}

bool CPhysicObject::use(IGameObject* who)
{
    // Somebody holds it as it is.
    if (m_door && ai().doors().is_door_blocked(m_door))
        return false;
    return inherited::use(who);
}
