#include "StdAfx.h"

#include "PHCapture.h"

#include "IPhysicsShellHolder.h"
#include "PHCharacterBase.h"
#include "PHElement.h"
#include "PHWorld.h"
#include "Physics.h"
#include "Solver/SolverWorld.h"

#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrEngine/device.h"

extern CPHWorld* ph_world;

bool can_capture(CPHCharacter* a_character, IPhysicsShellHolder* a_taget_object)
{
    if (!a_taget_object || !a_taget_object->ObjectPPhysicsShell() ||
        !a_taget_object->ObjectPPhysicsShell()->isActive() || !a_character || !a_character->Exists() ||
        !a_character->PhysicsRefObject() ||
        //! a_character->PhysicsRefObject()->ObjectVisual( )
        !a_character->PhysicsRefObject()->ObjectKinematics())
        return false;

    IKinematics* p_kinematics = a_character->PhysicsRefObject()->ObjectKinematics();
    VERIFY(p_kinematics);
    CInifile* ini = p_kinematics->LL_UserData();
    if (!ini || !ini->section_exist("capture"))
        return false;
    return true;
}

bool can_capture(CPHCharacter* a_character, IPhysicsShellHolder* a_taget_object, u16 a_taget_element)
{
    if (!can_capture(a_character, a_taget_object) || a_taget_element == BI_NONE ||
        //! a_taget_object->ObjectVisual()
        !a_taget_object->ObjectKinematics())
        return false;

    IKinematics* K = a_taget_object->ObjectKinematics();

    if (!K || a_taget_element >= K->LL_BoneCount() || !K->LL_GetBoneInstance(a_taget_element).body())
        return false;
    return true;
}

static CBoneInstance* get_capture_bone(CPHCharacter* a_character)
{
    VERIFY(a_character);
    VERIFY(a_character->PhysicsRefObject());
    IKinematics* p_kinematics = a_character->PhysicsRefObject()->ObjectKinematics();
    VERIFY(p_kinematics);
    CInifile* ini = p_kinematics->LL_UserData();
    VERIFY(ini);
    VERIFY(ini->section_exist("capture"));
    u16 capture_bone_id = p_kinematics->LL_BoneID(ini->r_string("capture", "bone"));

    R_ASSERT2(capture_bone_id != BI_NONE, "wrong capture bone");

    return &p_kinematics->LL_GetBoneInstance(capture_bone_id);
}

CPHCapture::CPHCapture(
    CPHCharacter* a_character, IPhysicsShellHolder* a_taget_object, NearestToPointCallback* cb /*=0*/)
    : m_character(static_cast<CPHCharacterBase*>(a_character)), m_taget_object(a_taget_object)
{
    if (!can_capture(a_character, a_taget_object))
        return;

    VERIFY(m_taget_object);
    VERIFY(m_taget_object->ObjectPPhysicsShell());
    VERIFY(a_character);
    m_capture_bone = get_capture_bone(a_character);
    VERIFY(m_capture_bone);
    m_taget_element =
        cast_PHElement(m_taget_object->ObjectPPhysicsShell()->NearestToPoint(m_capture_bone->mTransform.c, cb));
    if (!m_taget_element)
        return;
    Init();
}

CPHCapture::CPHCapture(CPHCharacter* a_character, IPhysicsShellHolder* a_taget_object, u16 a_taget_element)
    : m_character(static_cast<CPHCharacterBase*>(a_character)), m_taget_object(a_taget_object)
{
    if (!can_capture(a_character, a_taget_object, a_taget_element))
        return;
    VERIFY(m_taget_object);
    VERIFY(a_character);
    m_capture_bone = get_capture_bone(a_character);

    IKinematics* K = m_taget_object->ObjectKinematics();
    VERIFY(K);

    CBoneInstance& tag_bone = K->LL_GetBoneInstance(a_taget_element);
    m_taget_element = cast_PHElement(static_cast<CPhysicsElement*>(tag_bone.body()));
    VERIFY(m_taget_element);

    Init();
}

void CPHCapture::Init()
{
    VERIFY(m_taget_element);
    VERIFY(m_character);
    VERIFY(m_character->PhysicsRefObject());
    VERIFY(m_character->PhysicsRefObject()->ObjectKinematics());
    VERIFY(m_capture_bone);

    IKinematics* p_kinematics = m_character->PhysicsRefObject()->ObjectKinematics();
    VERIFY(p_kinematics);
    CInifile* ini = p_kinematics->LL_UserData();
    VERIFY(ini);

    m_pull_distance = ini->r_float("capture", "pull_distance");
    if (HandPosition().distance_to(m_taget_element->mass_Center()) > m_pull_distance)
        return;

    float pool_force_factor = 4.f;
    m_capture_distance = ini->r_float("capture", "distance"); // distance
    m_capture_force = ini->r_float("capture", "capture_force"); // capture force
    m_capture_time = ini->r_u32("capture", "time_limit") * 1000; // time;
    m_time_start = Device.dwTimeGlobal;
    float max_pull_force = ini->r_float("capture", "pull_force"); // pull force
    m_pull_force = pool_force_factor * ph_world->Gravity() * m_taget_element->PhysicsShell()->getMass();
    if (m_pull_force > max_pull_force)
        m_pull_force = max_pull_force;
    float pulling_vel_scale = ini->r_float("capture", "velocity_scale"); //

    m_taget_element->set_DynamicLimits(default_l_limit * pulling_vel_scale, default_w_limit * pulling_vel_scale);
    m_character->SetObjectContactCallback(object_contactCallbackFun);
    IPhysicsShellHolder* A = m_character->PhysicsRefObject();
    if (A->IsActor())
        A->HideAllWeapons(true);
    CPHUpdateObject::Activate();
    e_state = cstPulling;
}

void CPHCapture::Release()
{
    if (e_state == cstReleased || e_state == cstFree)
        return;
    if (m_joint != Solver::JointId::none)
        ph_world->Bodies().unjoin(m_joint);
    m_joint = Solver::JointId::none;
    if (m_hand != Solver::BodyId::none)
        ph_world->Bodies().remove(m_hand);
    m_hand = Solver::BodyId::none;

    if (e_state == cstPulling && m_taget_element && !m_taget_object->ObjectGetDestroy() &&
        m_taget_object->ObjectPPhysicsShell() && m_taget_object->ObjectPPhysicsShell()->isActive())
    {
        m_taget_element->set_DynamicLimits();
    }

    b_collide = true;
    if (IPhysicsShellHolder* A = m_character->PhysicsRefObject())
        A->HideAllWeapons(false);

    e_state = cstReleased;
}

void CPHCapture::Deactivate()
{
    Release();
    if (m_taget_element)
        m_taget_element->Enable();
    if (m_character)
        m_character->SetObjectContactCallback(nullptr);
    CPHUpdateObject::Deactivate();
    e_state = cstFree;
    m_character = nullptr;
    m_taget_object = nullptr;
    m_taget_element = nullptr;
}
