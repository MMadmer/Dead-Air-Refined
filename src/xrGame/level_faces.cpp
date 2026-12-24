// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level_faces.h"

#include "xrCDB/xrCDB.h"
#include "xrMaterialSystem/GameMtlLib.h"

namespace LevelFaces
{
xr_vector<std::array<Fvector, 3>> in(const CDB::MODEL& level, const Fbox& box, const Water water)
{
    Fvector centre, half;
    box.getcenter(centre);
    box.getradius(half);
    CDB::COLLIDER around;
    around.box_query(0, &level, centre, half);

    xr_vector<std::array<Fvector, 3>> faces;
    faces.reserve(around.r_count());
    for (const CDB::RESULT& face : *around.r_get())
    {
        const Flags32& flags = GMLib.GetMaterialByIdx(u16(face.material))->Flags;
        const bool stops = flags.test(SGameMtl::flLiquid) ? water == Water::Stops : !flags.test(SGameMtl::flPassable);
        if (stops && !flags.test(SGameMtl::flActorObstacle))
            faces.push_back({face.verts[0], face.verts[1], face.verts[2]});
    }
    return faces;
}
} // namespace LevelFaces
