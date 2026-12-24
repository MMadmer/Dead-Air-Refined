// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The distance the actor keeps to the others. A restrictor is a cylinder about him, as high as he stands, that the foot of
// a character of its type stays out of.
#include "StdAfx.h"
#include "PHCharacter.h"

#include "PHWorld.h"

namespace
{
constexpr float push_out = 0.375f; // of the depth, in one step
constexpr float accepted_depth = 0.05f;
constexpr u32 aside_passes = 4;
} // namespace

void CPHCharacter::SetRestrictorRadius(ERestrictionType rtype, float r)
{
    VERIFY(u32(rtype) < std::size(m_restrictors));
    m_restrictors[rtype] = r;
}

// By how far the other one is inside; `away` leads from it to the actor.
float CPHCharacter::RestrictorDepth(ERestrictionType type, const CPHCharacter& other, Fvector& away) const
{
    if (u32(type) >= std::size(m_restrictors) || m_contacts.rules.ghost || other.m_contacts.rules.ghost)
        return 0.f;
    const Fvector from = Fvector().sub(m_center, other.m_center);
    const float over = m_frame.height(from); // of the middle of his foot over the other's
    if (over > other.m_trunk + other.m_radius || -over > m_height + other.m_radius)
        return 0.f;
    away = m_frame.flat(from);
    const float far = away.magnitude();
    if (far < EPS_L)
        away = m_frame.forward;
    else
        away.mul(1.f / far);
    return std::max(0.f, m_restrictors[type] + other.m_radius - far);
}

void CPHCharacter::KeepApart()
{
    for (CPHCharacter* const other : ph_world->Characters())
    {
        if (other == this)
            continue;
        Fvector away;
        if (RestrictorDepth(rtStalker, *other, away) > 0.f)
            ChooseRestrictionType(rtStalker, *other);
        const float depth = RestrictorDepth(other->m_restriction, *other, away);
        if (depth <= 0.f)
            continue;

        // One that does not give way to him is a wall.
        const float own_share = other->m_actor_movable ? other->m_mass / (other->m_mass + m_mass) : 1.f;
        const float comes =
            std::max(0.f, Fvector().sub(other->m_frame.velocity, m_frame.velocity).dotproduct(away));
        m_frame.velocity.mad(away, comes * own_share);
        m_out.mad(away, depth * push_out * own_share);
        if (!other->m_actor_movable)
            continue;
        other->Enable();
        other->m_frame.velocity.mad(away, -comes * (1.f - own_share));
        other->m_out.mad(away, -depth * push_out * (1.f - own_share));
    }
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
        if (deep < accepted_depth)
            break;
        StepAside(Fvector().mul(away, -deep * share));
        if (const float left = depth(); left > 0.f)
            ach->StepAside(Fvector().mul(away, left));
    }
    if (depth() < accepted_depth)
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
