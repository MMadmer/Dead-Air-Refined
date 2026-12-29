// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The actor climbs over a ledge: where one is, and the way of the body while a scene carries it (MoveMode::Climb).
#include "StdAfx.h"

#include "player/Actor.h"
#include "object/Level.h"
#include "object/CharacterPhysicsSupport.h"
#include "player/CharacterBoxes.h"
#include "player/LedgeSearch.h"
#include "xrEngine/CameraBase.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "object/GameObject.h"
#include "player/PlayerMovement.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"

namespace
{
// The level alone: things and creatures are no ledge and bar no way.
class LevelFaces final : public LedgeFaces
{
public:
    bool Meet(const Fvector& from, const Fvector& dir, float range, LedgeFace& face) const override
    {
        collide::rq_result hit;
        if (!Level().ObjectSpace.RayPick(from, dir, range, collide::rqtStatic, hit, nullptr))
            return false;

        const CDB::TRI& triangle = Level().ObjectSpace.GetStaticTris()[hit.element];
        const Fvector* corners = Level().ObjectSpace.GetStaticVerts();
        face.range = hit.range;
        face.normal.mknormal(corners[triangle.verts[0]], corners[triangle.verts[1]], corners[triangle.verts[2]]);
        if (face.normal.dotproduct(dir) > 0.f)
            face.normal.invert();
        // Leaves and water carry nobody.
        const SGameMtl* material = GMLib.GetMaterialByIdx(triangle.face.material);
        face.holds = !material || !material->Flags.test(SGameMtl::flPassable) ||
            material->Flags.test(SGameMtl::flActorObstacle);
        return true;
    }
};
} // namespace

bool CActor::FindLedge(LedgeSearch& search)
{
    if (!m_movement.MayClimb())
    {
        search.miss = "busy";
        return false;
    }
    return search.Find(WalkFrame(), cam_FirstEye()->pose.position, LookCamera().pose.forward(), LevelFaces());
}

bool CActor::BeginClimb()
{
    if (!m_movement.AskClimb())
        return false;
    AnswerMovement(m_movement.Follow(SenseMovement()));
    return IsClimbing();
}

bool CActor::ClimbTo(const Fvector& feet)
{
    if (!IsClimbing())
        return false;
    // The body follows in the next step of the physics (g_Physics).
    Position().set(feet);
    m_movement.KeepClimbing();
    return true;
}

bool CActor::EndClimb()
{
    if (!IsClimbing())
        return false;
    m_movement.EndClimb();
    AnswerMovement(m_movement.Follow(SenseMovement()));
    return true;
}

bool CActor::EndClimb(const Fvector& feet)
{
    if (!EndClimb())
        return false;
    const Fvector up = WalkFrame().up;
    constexpr float off_the_floor = 0.05f, high_enough = 2.f;
    LedgeFace ceiling;
    if (LevelFaces().Meet(Fvector().mad(feet, up, off_the_floor), up, high_enough, ceiling))
    {
        CharacterBoxes boxes(*character_physics_support()->movement());
        m_movement.GetLower(boxes.Under(ceiling.range + off_the_floor));
        boxes.Put(m_movement.Posture());
    }
    Fmatrix place = XFORM();
    place.c.set(feet);
    ForceTransform(place);
    return true;
}
