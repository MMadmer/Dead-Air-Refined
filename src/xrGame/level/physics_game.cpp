#include "StdAfx.h"
#include "level/physics_game.h"
#include "object/Level.h"
#include "object/surface_fx.h"

#include "xrPhysics/IPHWorld.h"
#include "xrPhysics/IPhysicsShellHolder.h"
#include "xrPhysics/ph_ice.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"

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
        u16(level_contact.triangle->face.material), &level_contact.point.x, level_contact.depth);
    if (body.holder)
        contact.object = body.holder->ObjectID();
    contact.triangle = int(level_contact.triangle - Level().ObjectSpace.GetStaticTris());
    contact.point = level_contact.point;
    contact.normal = level_contact.normal;
    contact.power = level_contact.impact;
    surface_fx::submit(contact);
}

class LevelObjects final : public IPhysicsObjects
{
public:
    IGameObject* Find(u16 id) override { return Level().Objects.net_Find(id); }
    IPhysicsShellHolder* Holder(IGameObject& object) override { return smart_cast<IPhysicsShellHolder*>(&object); }
};
} // namespace

IPhysicsObjects& physics_objects()
{
    static LevelObjects objects;
    return objects;
}

ContactCallbackFun* ContactShotMark = &on_level_contact<SurfaceContact::Kind::Thing>;
ContactCallbackFun* CharacterContactShotMark = &on_level_contact<SurfaceContact::Kind::Body>;
