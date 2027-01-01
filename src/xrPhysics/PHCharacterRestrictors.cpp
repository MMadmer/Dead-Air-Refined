// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The distance the actor keeps to the others. A restrictor is a cylinder about him, as high as he stands, and a character
// of its type stays out of it by a ball about his middle, twice as wide as he is.
#include "StdAfx.h"
#include "PHCharacter.h"

#include "PHWorld.h"

namespace
{
// configs\engine\on_feet.ltx
struct OnFeetApart
{
    float ball_radius, ball_height; // radii of the foot
    float push_out, accepted, unfelt;

    void Read(const Tuning::Section& in)
    {
        in(ball_radius, "ball_radius", 0.f);
        in(ball_height, "ball_height", 0.f);
        in(push_out, "push_out", 0.f, 1.f);
        in(accepted, "accepted", 0.f);
        in(unfelt, "unfelt", 0.f);
    }
};
const Tuning::Table<OnFeetApart> g_on_feet_apart{"engine_on_feet_apart"};

constexpr u32 aside_passes = 4;
} // namespace

void CPHCharacter::SetRestrictorRadius(ERestrictionType rtype, float r)
{
    VERIFY(u32(rtype) < std::size(m_restrictors));
    m_restrictors[rtype] = r;
}

// By how far the other one is inside; `away` leads from it to the actor.
float CPHCharacter::RestrictorDepth(
    ERestrictionType type, const CPHCharacter& other, Fvector& away, const Fvector& gone) const
{
    if (u32(type) >= std::size(m_restrictors) || m_contacts.rules.ghost || other.m_contacts.rules.ghost)
        return 0.f;
    const Fvector from = Fvector().sub(m_center, other.m_center).sub(gone);
    const float ball = g_on_feet_apart->ball_radius * other.m_radius;
    // Of the ball over the middle of his foot.
    const float over = g_on_feet_apart->ball_height * other.m_radius - m_frame.height(from);
    const float beyond = std::max({0.f, -over, over - m_height});
    if (beyond >= ball)
        return 0.f;
    away = m_frame.flat(from);
    const float far = away.magnitude();
    if (far < EPS_L)
        away = m_frame.forward;
    else
        away.mul(1.f / far);
    return std::max(0.f, m_restrictors[type] + _sqrt(_sqr(ball) - _sqr(beyond)) - far);
}

void CPHCharacter::KeepApart()
{
    if (!IsActor())
        return;
    for (CPHCharacter* const other : ph_world->Characters())
    {
        // Two that rest have settled it between them.
        if (other == this || (!m_active && !other->m_active))
            continue;
        Fvector away;
        if (RestrictorDepth(rtStalker, *other, away) > 0.f)
            ChooseRestrictionType(rtStalker, *other);
        const float depth = RestrictorDepth(other->m_restriction, *other, away);
        const bool wakes = !m_active || (other->m_actor_movable && !other->m_active);
        if (depth <= (wakes ? g_on_feet_apart->unfelt : 0.f))
            continue;

        // One that does not give way to him is a wall.
        const float own_share = other->m_actor_movable ? other->m_mass / (other->m_mass + m_mass) : 1.f;
        const float comes =
            std::max(0.f, Fvector().sub(other->m_frame.velocity, m_frame.velocity).dotproduct(away));
        const auto give_way = [&](CPHCharacter& one, float share) {
            one.GiveWay(
                Fvector().mul(away, comes * share), Fvector().mul(away, depth * g_on_feet_apart->push_out * share));
        };
        give_way(*this, own_share);
        if (other->m_actor_movable)
            give_way(*other, own_share - 1.f);
    }
}

void CPHCharacter::GiveWay(const Fvector& velocity, const Fvector& way)
{
    Enable();
    m_may_sleep = false;
    m_frame.velocity.add(velocity);
    m_aside.add(way);
}

bool CPHCharacter::HeldOff(const Fvector& way) const
{
    for (CPHCharacter* const actor : ph_world->Characters())
    {
        if (!actor->IsActor() || actor == this)
            continue;
        Fvector away;
        const float depth = actor->RestrictorDepth(m_restriction, *this, away, way);
        if (depth <= 0.f || depth <= actor->RestrictorDepth(m_restriction, *this, away))
            continue;
        if (m_actor_movable)
            return true;
        actor->Enable();
    }
    return false;
}

// A stalker is large or small to the actor by the room he takes himself.
void CPHCharacter::ChooseRestrictionType(ERestrictionType my_type, CPHCharacter& other)
{
    if (my_type != rtStalker)
        return;
    const float small_radius = m_restrictors[rtStalkerSmall];
    if (other.m_restriction == rtStalkerSmall && other.m_object_radius > small_radius)
    {
        other.m_new_restriction = rtStalker;
        Enable();
    }
    else if (other.m_restriction == rtStalker && other.m_object_radius < small_radius)
    {
        other.SetRestrictionType(rtStalkerSmall);
        Enable();
    }
}

bool CPHCharacter::UpdateRestrictionType(CPHCharacter* ach)
{
    if (m_restriction == m_new_restriction)
        return true;
    ach->Enable();
    Enable();

    Fvector away;
    const auto depth = [&] { return ach->RestrictorDepth(m_new_restriction, *this, away); };
    const Fvector from = m_frame.position, actor_from = ach->m_frame.position;
    const float share = m_actor_movable ? ach->m_mass / (ach->m_mass + m_mass) : 0.f;
    // The way one of them has no room for is left to the other.
    for (u32 pass = 0; pass < aside_passes; ++pass)
    {
        const float deep = depth();
        if (deep < g_on_feet_apart->accepted)
            break;
        StepAside(Fvector().mul(away, -deep * share));
        if (const float left = depth(); left > 0.f)
            ach->StepAside(Fvector().mul(away, left));
    }
    if (depth() < g_on_feet_apart->accepted)
    {
        m_restriction = m_new_restriction;
        return true;
    }
    Stand(from);
    ach->Stand(actor_from);
    m_new_restriction = m_restriction;
    return false;
}

void CPHCharacter::StepAside(const Fvector& way)
{
    if (!fis_zero(way.magnitude()))
        Stand(Fvector().add(m_frame.position, FreeWay(way)));
}
