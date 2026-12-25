// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "object/creature_drive.h"
#include "object/CharacterPhysicsSupport.h"
#include "creature/CustomMonster.h"
#include "object/PHMovementControl.h"
#include "creature/detail_path_manager.h"
#include "creature/drives/climb_drive.h"
#include "creature/drives/fly_drive.h"
#include "creature/drives/hover_drive.h"
#include "creature/drives/walk_drive.h"
#include "creature/movement_manager.h"

#include "xrPhysics/IPHWorld.h"
#include "xrPhysics/MathUtils.h"
#include "Common/world/BodyFrame.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "xrNav/Leap.h"
#include "xrNav/Path.h"

Fmatrix CreatureDrive::looking(float yaw, float pitch) const
{
    Fmatrix axes;
    axes.setHPB(-yaw, -pitch, 0.f);
    return axes;
}

void CreatureDrive::face(float yaw, float pitch)
{
    const Fvector place = body.Position();
    body.XFORM() = looking(yaw, pitch);
    body.Position() = place;
}

void CreatureDrive::stand(const Fvector& place) { body.XFORM().translate_over(place); }

void CreatureDrive::stand(const Fvector& place, float yaw, float pitch)
{
    Fmatrix& transform = body.XFORM();
    transform.rotateY(yaw);
    transform.translate_over(place);

    Fmatrix leaning;
    leaning.setHPB(0.f, -pitch, 0.f);
    transform.mulB_43(leaning);
}

BodyFrame CreatureDrive::headed(BodyFrame frame) const
{
    frame.position = body.Position();
    const Fvector ahead = frame.flat(body.XFORM().k);
    if (ahead.square_magnitude() > EPS_S)
        frame.forward.normalize(ahead);
    return frame;
}

bool CreatureDrive::goes_to(Fvector& direction) const { return body.movement().detail().try_get_direction(direction); }

std::optional<Nav::Leap> CreatureDrive::leap_to(const Fvector& target, const float times) const
{
    const Fvector& here = body.Position();
    const float gravity = physics_world()->Gravity();
    return Nav::Leap({here}, {target}, gravity, ThrowMinVelTime(Fvector().sub(target, here), gravity) / times);
}

void CreatureDrive::leap(const Nav::Leap& leap)
{
    body.character_physics_support()->movement()->Jump(leap.to().position, leap.duration());
}

namespace CreatureDrives
{
namespace
{
template <class Drive>
xr_unique_ptr<CreatureDrive> make(CCustomMonster& body)
{
    return xr_unique_ptr<CreatureDrive>(xr_new<Drive>(body));
}

constexpr Kind kinds[] = {
    {"walk", make<WalkDrive>},
    {"hover", make<HoverDrive>},
    {"fly", make<FlyDrive>},
    {"climb", make<ClimbDrive>},
};
} // namespace

std::span<const Kind> all() { return kinds; }

const Kind* find(std::string_view name)
{
    const auto found = std::ranges::find(kinds, name, &Kind::name);
    return found == std::end(kinds) ? nullptr : found;
}
} // namespace CreatureDrives
