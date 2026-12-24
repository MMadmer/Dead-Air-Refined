// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature_drive.h"
#include "CustomMonster.h"
#include "drives/fly_drive.h"
#include "drives/hover_drive.h"
#include "drives/walk_drive.h"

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

BodyFrame CreatureDrive::frame() const
{
    BodyFrame frame;
    frame.position = body.Position();
    const Fvector ahead = frame.flat(body.XFORM().k);
    if (ahead.square_magnitude() > EPS_S)
        frame.forward.normalize(ahead);
    return frame;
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
};
} // namespace

std::span<const Kind> all() { return kinds; }

const Kind* find(std::string_view name)
{
    const auto found = std::ranges::find(kinds, name, &Kind::name);
    return found == std::end(kinds) ? nullptr : found;
}
} // namespace CreatureDrives
