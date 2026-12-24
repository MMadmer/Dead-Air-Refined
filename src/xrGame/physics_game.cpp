#include "StdAfx.h"
#include "Level.h"
#include "surface_fx.h"

#include "xrPhysics/ExtendedGeom.h"
#include "xrPhysics/PhysicsExternalCommon.h"
#include "xrPhysics/ph_ice.h"

namespace
{
// A body has met a triangle of the level inside a step of the world.
template <SurfaceContact::Kind kind>
void on_level_contact(CDB::TRI* triangle, dContactGeom* c)
{
    dxGeomUserData* body = nullptr;
    float impact = 0.f;
    bool invert_normal = false;
    if (!ContactShotMarkGetEffectPars(c, body, impact, invert_normal) || !body)
        return;

    SurfaceContact contact;
    contact.kind = kind;
    contact.material = body->material;
    contact.surface = ph_contact_material(u16(triangle->material), c->pos, c->depth);
    if (body->ph_ref_object)
        contact.object = body->ph_ref_object->ObjectID();
    contact.triangle = int(triangle - Level().ObjectSpace.GetStaticTris());
    contact.point.set(c->pos[0], c->pos[1], c->pos[2]);
    contact.normal.set(c->normal[0], c->normal[1], c->normal[2]);
    if (invert_normal)
        contact.normal.invert();
    contact.power = impact;
    surface_fx::submit(contact);
}
} // namespace

ContactCallbackFun* ContactShotMark = &on_level_contact<SurfaceContact::Kind::Thing>;
ContactCallbackFun* CharacterContactShotMark = &on_level_contact<SurfaceContact::Kind::Body>;
