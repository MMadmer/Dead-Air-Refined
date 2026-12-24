// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "PHLadder.h"
#include "IClimableObject.h"
#include "PHCharacter.h"
#include "PHWorld.h"

namespace
{
constexpr float before_tolerance = -0.1f;
constexpr float touch_distance = 0.02f;
} // namespace

CPHLadder::CPHLadder(IClimableObject& climable, const Fmatrix& place, const Fobb& box) : m_climable(climable)
{
    Fmatrix stands;
    box.xform_get(stands);
    stands.mulA_43(place);
    m_middle = stands.c;
    m_bounds.setb({}, box.m_halfsize);
    m_bounds.xform(stands);
    ph_world->AddLadder(*this);
}

CPHLadder::~CPHLadder() { ph_world->RemoveLadder(*this); }

u16 CPHLadder::Material() const { return m_climable.Material(); }

bool CPHLadder::Holds(CPHCharacter& character, Fvector& normal, float& depth) const
{
    const SGameMtl* const material = GMLib.GetMaterialByIdx(Material());
    if (!material || material->Flags.test(SGameMtl::flPassable) ||
        !m_climable.BeforeLadder(&character, before_tolerance))
        return false;

    Fvector side, axis;
    const float width = m_climable.DDNorm(normal);
    const float half_side = m_climable.DDSide(side), half_height = m_climable.DDAxis(axis);

    // The foot is wider than the rest of the character, and it is the lowest part.
    Fvector center;
    character.GetFootCenter(center);
    const Fvector away = Fvector().sub(center, m_middle);
    const float along = away.dotproduct(axis);
    if (_abs(away.dotproduct(side)) > half_side || along - character.FootRadius() > half_height ||
        along + character.TrunkHeight() < -half_height)
        return false;
    const bool foot = along + character.FootRadius() >= -half_height;
    depth = (foot ? character.FootRadius() : character.TrunkRadius()) + width - away.dotproduct(normal);
    return depth > -touch_distance;
}
