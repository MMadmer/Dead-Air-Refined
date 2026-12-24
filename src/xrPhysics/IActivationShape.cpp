// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "IActivationShape.h"

#include "IPhysicsShellHolder.h"
#include "PHWorld.h"
#include "PhysicsShell.h"
#include "phvalide.h"
#include "Solver/SolverWorld.h"

#ifdef DEBUG
#include "debug_output.h"
#endif

namespace
{
// Moves a box to where it has room, and says how deep it still is in something there.
float MakeRoom(IPhysicsShellHolder& holder, const Fvector& size, Fmatrix& place, const SPHCollideClasses& classes = {})
{
    VERIFY(_valid(size) && _valid(place));
    Fobb box;
    box.m_rotate.identity();
    box.m_translate.set(0.f, 0.f, 0.f);
    box.m_halfsize.mul(size, 0.5f);
    const Solver::Part part{box};
    const Solver::Placed placed = ph_world->Bodies().find_place({.parts = {&part, 1},
        .place = place,
        .classes = classes.bits,
        .group = classes.group,
        .rules = {.owner = &holder, .passes = &holder, .held_by_doors = holder.IsActor()}});
#ifdef DEBUG
    const bool drawn = debug_output().ph_dbg_draw_mask().test(phDbgDrawDeathActivationBox);
    if (drawn)
    {
        debug_output().DBG_OpenCashedDraw();
        debug_output().DBG_DrawOBB(place, box.m_halfsize, color_xrgb(0, 255, 0));
    }
#endif
    place.c.add(placed.shift);
#ifdef DEBUG
    if (drawn)
    {
        debug_output().DBG_DrawOBB(place, box.m_halfsize, color_xrgb(0, 255, 255));
        debug_output().DBG_ClosedCashedDraw(30000);
    }
    if (!valid_pos(place.c, phBoundaries))
    {
        Msg("not valid position	%f,%f,%f", place.c.x, place.c.y, place.c.z);
        Msg("size	%f,%f,%f", size.x, size.y, size.z);
        Msg("Object: %s", holder.ObjectName());
        Msg("Visual: %s", holder.ObjectNameVisual());
    }
#endif
    VERIFY(valid_pos(place.c, phBoundaries));
    return placed.depth;
}

Fmatrix turned_at(const Fmatrix& turned, const Fvector& at)
{
    Fmatrix place = turned;
    place.c = at;
    return place;
}

SPHCollideClasses beside_characters()
{
    SPHCollideClasses classes;
    classes.bits |= cbNCClassCharacter;
    return classes;
}
} // namespace

void ActivateShapeExplosive(IPhysicsShellHolder& holder, const Fvector& size, Fvector& in_out_pos)
{
    Fmatrix place = turned_at(Fidentity, in_out_pos);
    MakeRoom(holder, size, place, beside_characters());
    in_out_pos = place.c;
}

void ActivateShapePhysShellHolder(
    IPhysicsShellHolder& holder, const Fmatrix& in_xform, const Fvector& in_size, const Fvector& in_pos, Fvector& out_pos)
{
    const CPhysicsShell* const shell = holder.ObjectPPhysicsShell();
    Fmatrix place = turned_at(in_xform, in_pos);
    MakeRoom(holder, in_size, place, shell ? shell->collide_classes() : SPHCollideClasses{});
    out_pos = place.c;
}

bool ActivateShapeCharacterPhysicsSupport(IPhysicsShellHolder& holder, const Fvector& size, const Fvector& in_pos,
    const Fmatrix& in_xform, bool not_collide_characters, bool set_rotation, Fvector& out_pos)
{
    constexpr float resolved = 0.01f; // m
    Fmatrix place = turned_at(set_rotation ? in_xform : Fidentity, in_pos);
    const float depth =
        MakeRoom(holder, size, place, not_collide_characters ? beside_characters() : SPHCollideClasses{});
    out_pos = place.c;
    return depth < resolved;
}
