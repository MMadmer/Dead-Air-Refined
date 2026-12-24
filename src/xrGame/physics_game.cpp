#include "StdAfx.h"
#include "physics_game.h"
#include "Level.h"
#include "surface_fx.h"

#include "xrPhysics/IPhysicsShellHolder.h"
#include "xrPhysics/ph_ice.h"

namespace
{
// A body has met a triangle of the level inside a step of the world.
template <SurfaceContact::Kind kind>
void on_level_contact(const SPHLevelContact& level_contact)
{
    const SPHContactSide& body = level_contact.body;

    SurfaceContact contact;
    contact.kind = kind;
    contact.material = body.material_idx;
    contact.surface = ph_contact_material(
        u16(level_contact.triangle->material), &level_contact.point.x, level_contact.depth);
    if (body.holder)
        contact.object = body.holder->ObjectID();
    contact.triangle = int(level_contact.triangle - Level().ObjectSpace.GetStaticTris());
    contact.point = level_contact.point;
    contact.normal = level_contact.normal;
    contact.power = level_contact.impact;
    surface_fx::submit(contact);
}
} // namespace

ContactCallbackFun* ContactShotMark = &on_level_contact<SurfaceContact::Kind::Thing>;
ContactCallbackFun* CharacterContactShotMark = &on_level_contact<SurfaceContact::Kind::Body>;
