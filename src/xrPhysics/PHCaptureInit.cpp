#include "StdAfx.h"

#include "PHCapture.h"

#include "IPhysicsShellHolder.h"
#include "PHCharacter.h"
#include "PHElement.h"
#include "PHWorld.h"
#include "PhysicsCommon.h"
#include "Solver/SolverWorld.h"

#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"

// What the model of the character says of how it drags.
static const CInifile* capture_numbers(CPHCharacter& character)
{
    const CInifile* const ini = character.PhysicsRefObject()->ObjectKinematics()->LL_UserData();
    return ini && ini->section_exist("capture") ? ini : nullptr;
}

static bool has_own_hands(CPHCharacter& character)
{
    Fvector at;
    float reach;
    return character.PhysicsRefObject()->ObjectHands(at, reach);
}

bool can_capture(CPHCharacter* a_character, IPhysicsShellHolder* a_taget_object)
{
    if (!a_taget_object || !a_taget_object->ObjectPPhysicsShell() ||
        !a_taget_object->ObjectPPhysicsShell()->isActive() || !a_character || !a_character->Exists() ||
        !a_character->PhysicsRefObject() ||
        //! a_character->PhysicsRefObject()->ObjectVisual( )
        !a_character->PhysicsRefObject()->ObjectKinematics())
        return false;

    return has_own_hands(*a_character) || capture_numbers(*a_character);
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
    if (has_own_hands(*a_character))
        return nullptr;
    IKinematics* p_kinematics = a_character->PhysicsRefObject()->ObjectKinematics();
    VERIFY(p_kinematics);
    const CInifile* ini = capture_numbers(*a_character);
    VERIFY(ini);
    u16 capture_bone_id = p_kinematics->LL_BoneID(ini->r_string("capture", "bone"));

    R_ASSERT2(capture_bone_id != BI_NONE, "wrong capture bone");

    return &p_kinematics->LL_GetBoneInstance(capture_bone_id);
}

CPHCapture::CPHCapture(
    CPHCharacter* a_character, IPhysicsShellHolder* a_taget_object, NearestToPointCallback* cb /*=0*/)
    : m_character(a_character), m_taget_object(a_taget_object)
{
    if (!can_capture(a_character, a_taget_object))
        return;

    VERIFY(m_taget_object);
    VERIFY(m_taget_object->ObjectPPhysicsShell());
    VERIFY(a_character);
    m_capture_bone = get_capture_bone(a_character);
    const Fvector near_to = m_capture_bone ? m_capture_bone->mTransform.c : HandPosition();
    m_taget_element = cast_PHElement(m_taget_object->ObjectPPhysicsShell()->NearestToPoint(near_to, cb));
    if (!m_taget_element)
        return;
    Init();
}

CPHCapture::CPHCapture(CPHCharacter* a_character, IPhysicsShellHolder* a_taget_object, u16 a_taget_element)
    : m_character(a_character), m_taget_object(a_taget_object)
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

    // The numbers of a man, for a player whose model says nothing.
    const CInifile* const ini = capture_numbers(*m_character);
    const auto number = [ini](const pcstr key, const float mans) { return ini ? ini->r_float("capture", key) : mans; };

    if (Fvector at; !m_character->PhysicsRefObject()->ObjectHands(at, m_pull_distance))
        m_pull_distance = number("pull_distance", g_dragging->reach);
    if (HandPosition().distance_to(m_taget_element->mass_Center()) > m_pull_distance)
        return;

    m_capture_distance = number("distance", g_dragging->in_hand);
    m_capture_force = number("capture_force", g_dragging->hold);
    m_capture_time = u32(number("time_limit", g_dragging->time) * 1000.f);
    m_time_start = ph_world->Times().dwTimeGlobal;
    float max_pull_force = number("pull_force", g_dragging->pull);
    m_pull_force = g_dragging->pull_weights * ph_world->Gravity() * m_taget_element->PhysicsShell()->getMass();
    if (m_pull_force > max_pull_force)
        m_pull_force = max_pull_force;
    float pulling_vel_scale = number("velocity_scale", g_dragging->slowed);

    m_taget_element->set_DynamicLimits(
        g_free_bodies->fastest * pulling_vel_scale, g_free_bodies->fastest_turn * pulling_vel_scale);
    m_character->PassThrough(m_taget_object);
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
        m_character->PassThrough(nullptr);
    CPHUpdateObject::Deactivate();
    e_state = cstFree;
    m_character = nullptr;
    m_taget_object = nullptr;
    m_taget_element = nullptr;
}
