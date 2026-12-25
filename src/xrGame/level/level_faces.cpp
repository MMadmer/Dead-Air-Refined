// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level/level_faces.h"

#include "xrCDB/xrCDB.h"
#include "xrMaterialSystem/GameMtlLib.h"

namespace LevelFaces
{
void in(const CDB::MODEL& level, const Fbox& box, const Water water, Faces& faces)
{
    Fvector centre, half;
    box.getcenter(centre);
    box.getradius(half);
    static thread_local CDB::COLLIDER around;
    around.box_query(0, &level, centre, half);

    faces.clear();
    faces.reserve(around.r_count());
    for (const CDB::RESULT& face : *around.r_get())
    {
        const Flags32& flags = GMLib.GetMaterialByIdx(u16(face.face.material))->Flags;
        const bool stops = flags.test(SGameMtl::flLiquid) ? water == Water::Stops : !flags.test(SGameMtl::flPassable);
        if (stops && !flags.test(SGameMtl::flActorObstacle))
            faces.push_back({face.verts[0], face.verts[1], face.verts[2]});
    }
}
} // namespace LevelFaces
