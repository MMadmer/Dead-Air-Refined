#include "StdAfx.h"

#include "PHCharacterBase.h"
#include "PHDynamicData.h"
#include "Physics.h"
#include "ExtendedGeom.h"
#include "IPhysicsShellHolder.h"

#include "xrCDB/Intersect.hpp"

#include "tri-colliderknoopc/__aabb_tri.h"
#include "ode/ode/src/util.h"
#include "ph_valid_ode.h"
#include "PHAICharacter.h"
#include "PHActorCharacter.h"

CPHCharacterBase::CPHCharacterBase() : CPHDisablingTranslational()
{
    m_params.acceleration = 0.001f;
    m_params.velocity = 0.0001f;
    m_body = nullptr;
    m_safe_velocity[0] = 0.f;
    m_safe_velocity[1] = 0.f;
    m_safe_velocity[2] = 0.f;
    m_mean_y = 0.f;
    m_new_restriction_type = m_restriction_type = rtNone;
    b_actor_movable = true;
    p_lastMaterialIDX = &lastMaterialIDX;
    lastMaterialIDX = GAMEMTL_NONE_IDX;
    injuriousMaterialIDX = GAMEMTL_NONE_IDX;
    m_creation_step = u64(-1);
    b_in_touch_resrtrictor = false;
    m_current_object_radius = -1.f;
}

CPHCharacterBase::~CPHCharacterBase() {}
void CPHCharacterBase::FreezeContent()
{
    dBodyDisable(m_body);
    CPHObject::FreezeContent();
}
void CPHCharacterBase::UnFreezeContent()
{
    dBodyEnable(m_body);
    CPHObject::UnFreezeContent();
}
void CPHCharacterBase::getForce(Fvector& force)
{
    if (!b_exist)
        return;
    force.set(*(Fvector*)dBodyGetForce(m_body));
}
void CPHCharacterBase::setForce(const Fvector& force)
{
    if (!b_exist)
        return;
    dBodySetForce(m_body, force.x, force.y, force.z);
}

void CPHCharacterBase::get_State(SPHNetState& state)
{
    GetPosition(state.position);
    m_body_interpolation.GetPosition(state.previous_position, 0);
    GetVelocity(state.linear_vel);
    getForce(state.force);

    state.angular_vel.set(0.f, 0.f, 0.f);
    state.quaternion.identity();
    state.previous_quaternion.identity();
    state.torque.set(0.f, 0.f, 0.f);

    if (!b_exist)
    {
        state.enabled = false;
        return;
    }
    state.enabled = CPHObject::is_active(); //!!dBodyIsEnabled(m_body);
}
void CPHCharacterBase::set_State(const SPHNetState& state)
{
    m_body_interpolation.SetPosition(state.previous_position, 0);
    m_body_interpolation.SetPosition(state.position, 1);
    SetPosition(state.position);
    SetVelocity(state.linear_vel);
    setForce(state.force);

    if (!b_exist)
        return;
    if (state.enabled)
    {
        Enable();
    };
    if (!state.enabled)
    {
        Disable();
    };
    VERIFY2(dBodyStateValide(m_body), "WRONG BODYSTATE WAS SET");
}

void CPHCharacterBase::Disable()
{
    CPHObject::deactivate();
    dBodyDisable(m_body);
    m_body_interpolation.ResetPositions();
}

void CPHCharacterBase::Enable()
{
    if (!b_exist)
        return;
    CPHObject::activate();
    dBodyEnable(m_body);
}

void CPHCharacterBase::GetSavedVelocity(Fvector& vvel)
{
    if (IsEnabled())
        vvel.set(m_safe_velocity);
    else
        GetVelocity(vvel);
}

void CPHCharacterBase::CutVelocity(float l_limit, float /*a_limit*/)
{
    dVector3 limitedl, diffl;
    if (dVectorLimit(dBodyGetLinearVel(m_body), l_limit, limitedl))
    {
        dVectorSub(diffl, limitedl, dBodyGetLinearVel(m_body));
        dBodySetLinearVel(m_body, diffl[0], diffl[1], diffl[2]);
        dBodySetAngularVel(m_body, 0.f, 0.f, 0.f);
        dxStepBody(m_body, fixed_step);
        dBodySetLinearVel(m_body, limitedl[0], limitedl[1], limitedl[2]);
    }
}

const Fmatrix& CPHCharacterBase::XFORM() const
{
    return m_phys_ref_object->ObjectXFORM(); //>renderable.xform;
}
void CPHCharacterBase::get_LinearVel(Fvector& velocity) const { GetVelocity(velocity); }
void CPHCharacterBase::get_AngularVel(Fvector& velocity) const { velocity.set(0, 0, 0); }
const Fvector& CPHCharacterBase::mass_Center() const { return cast_fv(dBodyGetPosition(m_body)); }
void CPHCharacterBase::get_body_position(Fvector& p)
{
    VERIFY(b_exist);
    VERIFY(get_body());
    p.set(cast_fv(dBodyGetPosition(get_body())));
}

void virtual_move_collide_callback(bool& do_collide, SPHContact& contact)
{
    if (!do_collide)
        return;
    do_collide = false;
    if (contact.other.material->Flags.test(SGameMtl::flPassable))
        return;
    if (contact.other.shape && contact.other.holder == contact.own.holder)
        return;

    contact.friction = 0.f;
    contact.softness = 0.01f;
    contact.response = SPHContact::respOwn;
    do_collide = true;
}

void CPHCharacterBase::fix_body_rotation()
{
    dBodyID b = get_body(); // GetBody();
    if (b)
    {
        dMatrix3 R;
        dRSetIdentity(R);
        dBodySetAngularVel(b, 0.f, 0.f, 0.f);
        dBodySetRotation(b, R);
    }
}

CPHCharacter* create_ai_character() { return xr_new<CPHAICharacter>(); }
CPHCharacter* create_actor_character(bool single_game) { return xr_new<CPHActorCharacter>(single_game); }
