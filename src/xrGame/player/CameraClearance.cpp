// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "player/CameraClearance.h"

#include "object/CharacterPhysicsSupport.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "object/PhysicsShellHolder.h"
#include "Include/xrRender/Kinematics.h"
#include "xrCDB/ISpatial.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/camera/CameraPose.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "Common/math/BoxSweep.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/SkeletonCollider.h"
#include "xrEngine/xr_collide_form.h"
#include "xrCore/Tuning.h"

namespace
{
// The box stops this far before what it meets, so that it does not stand in it by a rounding error.
constexpr float clearance_gap = 0.001f;
// The box slides along so many things in one move.
constexpr int most_slides = 4;

// A long way is looked through by so much at a time.
constexpr float longest_look = 1.5f;

// configs\engine\player_view.ltx
struct PlayerClearanceData
{
    float skin, lower, longer;
    float person_distance, person_ahead, person_below, person_reach, widest_person;
    float bears_from, stands_below;

    void Read(const Tuning::Section& in)
    {
        in(skin, "skin");
        in(lower, "lower");
        in(longer, "longer");
        in(person_distance, "person_distance");
        in(person_ahead, "person_ahead");
        in(person_below, "person_below");
        in(person_reach, "person_reach");
        in(widest_person, "widest_person");
        in(bears_from, "bears_from");
        in(stands_below, "stands_below");
    }
    // As far as people push the box, and half of the widest of them.
    float person_push() const { return person_distance + widest_person; }
};
const Tuning::Table<PlayerClearanceData> g_player_clearance{"engine_player_clearance"};

bool bears(CPhysicsShellHolder& object)
{
    if (object.cast_entity_alive() || object.character_physics_support())
        return false;
    CPhysicsShell* const shell = object.PPhysicsShell();
    if (!shell || !shell->isActive())
    {
        // Something else than the physics may be moving it.
        const u32 known = object.ps_Size();
        if (known < 2)
            return true;
        const GameObjectSavedPosition now = object.ps_Element(known - 1), before = object.ps_Element(known - 2);
        return now.vPosition.distance_to(before.vPosition) <=
            g_player_clearance->stands_below * float(now.dwTime - before.dwTime) * 0.001f;
    }
    Fvector velocity;
    shell->get_LinearVel(velocity);
    return velocity.magnitude() < g_player_clearance->stands_below && shell->getMass() >= g_player_clearance->bears_from;
}
} // namespace

bool CameraClearance::lets_through(u16 material) const
{
    const SGameMtl* mtl = GMLib.GetMaterialByIdx(material);
    return mtl && mtl->Flags.is(SGameMtl::flPassable) && !(m_for_body && mtl->Flags.is(SGameMtl::flActorObstacle));
}

BoxSweep::Box eye_box(const CameraPose& eye)
{
    const float eye_skin = g_player_clearance->skin, lower = g_player_clearance->lower;
    const float up = eye.near_plane * std::tan(deg2rad(eye.fov) * 0.5f);
    const Fvector half{ up / eye.aspect + eye_skin, up + eye_skin, eye.near_plane * 0.5f + eye_skin };
    const Fmatrix frame = eye.matrix();
    BoxSweep::Box box{ eye.position, { frame.i, frame.j, frame.k },
        { half.x, half.y * (1.f + lower), half.z * g_player_clearance->longer } };
    box.centre.mad(frame.k, eye.near_plane * 0.5f - half.z);
    box.centre.mad(frame.j, -half.y * lower);
    return box;
}

// ---- the pieces

void CameraClearance::begin()
{
    Piece piece{};
    piece.point = u32(m_points.size());
    piece.direction = u32(m_directions.size());
    piece.bears = m_bears;
    m_pieces.push_back(piece);
}

void CameraClearance::end(u32 faces, float radius)
{
    Piece& piece = m_pieces.back();
    piece.points = u8(m_points.size() - piece.point);
    piece.faces = u8(faces);
    piece.edges = u8(m_directions.size() - piece.direction - faces);
    piece.radius = radius;
    piece.bounds.invalidate();
    for (u32 i = piece.point; i < m_points.size(); ++i)
        piece.bounds.modify(m_points[i]);
    piece.bounds.grow(radius);
    if (piece.bounds.intersect(m_region))
        return;
    m_points.resize(piece.point);
    m_directions.resize(piece.direction);
    m_pieces.pop_back();
}

void CameraClearance::add_triangle(const Fvector* corners)
{
    Fvector face;
    face.crossproduct(corners[1] - corners[0], corners[2] - corners[0]);
    const float area = face.magnitude();
    if (area < 1e-8f)
        return;

    begin();
    m_points.insert(m_points.end(), corners, corners + 3);
    m_directions.push_back(face / area);
    for (int i = 0; i < 3; ++i)
        m_directions.push_back((corners[(i + 1) % 3] - corners[i]).normalize());
    end(1, 0.f);
}

void CameraClearance::add_box(const Fmatrix& frame, const Fvector& half)
{
    begin();
    for (int i = 0; i < 8; ++i)
    {
        Fvector corner;
        frame.transform_tiny(corner, Fvector{ i & 1 ? half.x : -half.x, i & 2 ? half.y : -half.y, i & 4 ? half.z : -half.z });
        m_points.push_back(corner);
    }
    for (int pass = 0; pass < 2; ++pass)
    {
        for (const Fvector* axis : { &frame.i, &frame.j, &frame.k })
            m_directions.push_back(Fvector(*axis).normalize_safe());
    }
    end(3, 0.f);
}

void CameraClearance::add_ball(const Fsphere& ball)
{
    begin();
    m_points.push_back(ball.P);
    end(0, ball.R);
}

// Eight flat sides in place of the round one.
void CameraClearance::add_cylinder(const Fcylinder& cylinder)
{
    constexpr int sides = 8;
    Fvector axis = cylinder.m_direction, up, right;
    axis.normalize_safe();
    Fvector::generate_orthonormal_basis(axis, up, right);
    const Fvector end_to = axis * (cylinder.m_height * 0.5f);
    // Halfway between the sides that touch the round one from the outside and from the inside.
    const float radius = cylinder.m_radius * 1.04f;

    const auto around = [&](float turn) {
        const float angle = turn * PI_MUL_2 / float(sides);
        return up * std::cos(angle) + right * std::sin(angle);
    };
    begin();
    for (int i = 0; i < sides; ++i)
    {
        const Fvector rim = cylinder.m_center + around(float(i)) * radius;
        m_points.push_back(rim + end_to);
        m_points.push_back(rim - end_to);
    }
    m_directions.push_back(axis);
    for (int i = 0; i < sides / 2; ++i)
        m_directions.push_back(around(float(i) + 0.5f));
    m_directions.push_back(axis);
    // A side of the rim runs square to the direction it looks in.
    for (int i = 0; i < sides / 2; ++i)
        m_directions.push_back(around(float(i) + 0.5f + float(sides) / 4.f));
    end(1 + sides / 2, 0.f);
}

// ---- what is around

bool CameraClearance::find_body(CPhysicsShellHolder& object, Fcylinder& body)
{
    CCharacterPhysicsSupport* support = object.character_physics_support();
    if (!support || !support->movement()->CharacterExist())
        return false;
    const Fbox& box = support->movement()->Box();
    Fvector size, middle;
    box.getsize(size);
    box.getcenter(middle);
    object.XFORM().transform_tiny(body.m_center, middle);
    body.m_direction = object.XFORM().j;
    body.m_height = size.y;
    body.m_radius = std::min(size.x, size.z) * 0.5f;
    return true;
}

void CameraClearance::add_object(CPhysicsShellHolder& object)
{
    if (Fcylinder body; find_body(object, body))
    {
        add_cylinder(body);
        return;
    }

    auto* form = smart_cast<CCF_Skeleton*>(object.GetCForm());
    IKinematics* bones = PKinematics(object.Visual());
    if (!form || !bones)
        return;
    for (const SkeletonCollider::Shape& bone : form->shapes())
    {
        if (!bone.valid() || lets_through(bones->LL_GetData(bone.elem_id).game_mtl_idx))
            continue;
        switch (bone.type)
        {
        case SBoneShape::stBox: add_box(bone.box.frame, bone.box.half); break;
        case SBoneShape::stSphere: add_ball(bone.s_sphere); break;
        case SBoneShape::stCylinder: add_cylinder(bone.c_cylinder); break;
        }
    }
}

void CameraClearance::clear()
{
    m_points.clear();
    m_directions.clear();
    m_pieces.clear();
    m_people.clear();
    m_for_body = false;
}

void CameraClearance::add_level(const Fbox& region)
{
    m_region = region;
    m_bears = true;
    Fvector centre, half;
    region.get_CD(centre, half);
    m_level.box_query(CDB::OPT_FULL_TEST, Level().ObjectSpace.GetStaticModel(), centre, half);
    for (const CDB::RESULT& face : *m_level.r_get())
    {
        if (!lets_through(u16(face.face.material)))
            add_triangle(face.verts);
    }
}

void CameraClearance::find_things(const Fbox& region, const IGameObject* owner, const IGameObject* partner)
{
    const IGameObject* player = Level().CurrentEntity();
    const auto is_mine = [&](const IGameObject* object) { return object == owner || object == player; };
    // What lies about or flies is too small to look into and is no wall.
    const auto is_obstacle = [&](ISpatial* spatial) {
        IGameObject* object = spatial->dcast_GameObject();
        return object && object != partner && !object->getDestroy() && !is_mine(object) && !is_mine(object->H_Root()) &&
            !object->cast_inventory_item() && object->cast_physics_shell_holder();
    };

    Fvector centre, half;
    region.get_CD(centre, half);
    m_found.clear();
    g_pGamePersistent->SpatialSpace.q_box(m_found, STYPE_COLLIDEABLE, centre, half);
    std::erase_if(m_found, [&](ISpatial* spatial) { return !is_obstacle(spatial); });
}

void CameraClearance::add_things()
{
    for (ISpatial* spatial : m_found)
    {
        CPhysicsShellHolder& object = *spatial->dcast_GameObject()->cast_physics_shell_holder();
        m_bears = bears(object);
        add_object(object);
    }
}

void CameraClearance::gather(const Fbox& region, const IGameObject* owner, bool people, const IGameObject* partner)
{
    clear();
    Fbox pushed = region;
    if (people)
        pushed.grow(g_player_clearance->person_push());
    find_things(pushed, owner, partner);
    for (ISpatial* spatial : m_found)
    {
        IGameObject* object = spatial->dcast_GameObject();
        Fcylinder body;
        if (people && object->cast_stalker() && find_body(*object->cast_physics_shell_holder(), body))
            m_people.push_back({ body.m_center, body.m_radius, body.m_height * 0.5f });
    }

    // People push the box, and what it may be pushed into is wanted then too.
    add_level(m_people.empty() ? region : pushed);
    add_things();
}

void CameraClearance::gather_for_body(const Fbox& region, const IGameObject* owner, const IGameObject* partner)
{
    clear();
    m_for_body = true;
    add_level(region);
    find_things(region, owner, partner);
    // The dead lie under his feet.
    std::erase_if(m_found, [&](ISpatial* spatial) {
        const CEntityAlive* const creature = spatial->dcast_GameObject()->cast_entity_alive();
        return creature && !creature->g_Alive();
    });
    add_things();
}

// ---- the questions

BoxSweep::Body CameraClearance::body(const Piece& piece) const
{
    const Fvector* directions = m_directions.data() + piece.direction;
    return { { m_points.data() + piece.point, piece.points }, { directions, piece.faces },
        { directions + piece.faces, piece.edges }, piece.radius };
}

template <typename See>
void CameraClearance::each_near(const Fbox& bounds, See&& see) const
{
    for (const Piece& piece : m_pieces)
    {
        if (piece.bounds.intersect(bounds))
            see(body(piece));
    }
}

Fbox CameraClearance::bounds_of(const BoxSweep::Box& box, const Fvector& way)
{
    const Fvector reach{ box.reach({ 1.f, 0.f, 0.f }), box.reach({ 0.f, 1.f, 0.f }), box.reach({ 0.f, 0.f, 1.f }) };
    const Fvector there = box.centre + way;
    Fbox bounds;
    bounds.set(Fvector().min(box.centre, there) - reach, Fvector().max(box.centre, there) + reach);
    return bounds;
}

BoxSweep::Touch CameraClearance::meet(const BoxSweep::Box& box, const Fvector& way) const
{
    BoxSweep::Touch first;
    each_near(bounds_of(box, way), [&](const BoxSweep::Body& body) { BoxSweep::meets(box, way, body, first); });
    return first;
}

float CameraClearance::free_share(const BoxSweep::Box& box, const Fvector& way) const
{
    const float length = way.magnitude();
    if (length < EPS_L)
        return 1.f;
    const BoxSweep::Touch touch = meet(box, way);
    return touch.time < 1.f ? std::max(touch.time - clearance_gap / length, 0.f) : 1.f;
}

CameraClearance::Met CameraClearance::look(const BoxSweep::Box& box, const Fvector& way) const
{
    BoxSweep::Touch first;
    Met met;
    const Fbox passed = bounds_of(box, way);
    for (const Piece& piece : m_pieces)
    {
        if (!piece.bounds.intersect(passed))
            continue;
        const float before = first.time;
        BoxSweep::meets(box, way, body(piece), first);
        if (first.time < before)
            met.bears = piece.bears;
    }
    met.share = first.time;
    met.normal = first.normal;
    return met;
}

float CameraClearance::look_along(const BoxSweep::Box& box, const Fvector& way, const IGameObject* owner)
{
    // The bounds of a long way aslant hold far more of the level than those of its pieces together.
    const int parts = std::max(iCeil(way.magnitude() / longest_look), 1);
    const Fvector part = way / float(parts);
    float share = 1.f;
    BoxSweep::Box here = box;
    for (int i = 0; i < parts && share >= 1.f; ++i)
    {
        clear();
        add_level(bounds_of(here, part));
        if (const float open = free_share(here, part); open < 1.f)
            share = (float(i) + open) / float(parts);
        here.centre.add(part);
    }

    const Fvector left = way * share;
    clear();
    m_region = bounds_of(box, left);
    find_things(m_region, owner);
    add_things();
    return share * free_share(box, left);
}

void CameraClearance::go(BoxSweep::Box& box, const Fvector& way) const
{
    Fvector left = way;
    Fvector met[most_slides];
    for (int slide = 0; slide < most_slides; ++slide)
    {
        const float length = left.magnitude();
        if (length < EPS_L)
            return;
        const BoxSweep::Touch touch = meet(box, left);
        if (touch.time >= 1.f)
        {
            box.centre.add(left);
            return;
        }
        box.centre.mad(left, std::max(touch.time - clearance_gap / length, 0.f));
        left.mul(1.f - touch.time);
        met[slide] = touch.normal;

        // Along the face; in a corner of two along their edge; three hold it.
        left.mad(touch.normal, -left.dotproduct(touch.normal));
        for (int i = 0; i < slide; ++i)
        {
            if (left.dotproduct(met[i]) >= -EPS_L)
                continue;
            Fvector edge;
            edge.crossproduct(met[i], touch.normal);
            if (edge.square_magnitude() < EPS_S)
                return;
            edge.normalize();
            left = edge * left.dotproduct(edge);
            for (int k = 0; k < slide; ++k)
            {
                if (k != i && left.dotproduct(met[k]) < -EPS_L)
                    return;
            }
        }
    }
}

void CameraClearance::get_out(BoxSweep::Box& box) const
{
    for (int step = 0; step < most_slides; ++step)
    {
        Fvector out{ 0.f, 0.f, 0.f };
        float deepest = clearance_gap;
        each_near(bounds_of(box), [&](const BoxSweep::Body& body) {
            Fvector way;
            if (BoxSweep::way_out(box, body, way) && way.magnitude() > deepest)
            {
                deepest = way.magnitude();
                out = way;
            }
        });
        if (deepest <= clearance_gap)
            return;
        box.centre.add(out);
    }
}

bool CameraClearance::is_free(const BoxSweep::Box& box) const
{
    bool free = true;
    each_near(bounds_of(box), [&](const BoxSweep::Body& body) {
        Fvector way;
        free &= !BoxSweep::way_out(box, body, way) || way.magnitude() <= clearance_gap;
    });
    return free;
}

bool CameraClearance::stands_to(const BoxSweep::Box& box, const Person& person, const Fvector& forward,
    const Fvector& up, Fvector& between, float& least)
{
    between = box.centre + forward * g_player_clearance->person_ahead - person.centre;
    const float height = (box.centre - person.centre).dotproduct(up);
    between.mad(up, -between.dotproduct(up));
    least = box.half.x + g_player_clearance->person_distance + person.radius;
    return std::abs(height - g_player_clearance->person_below) < g_player_clearance->person_reach + person.half_height;
}

float CameraClearance::share_off_people(
    const BoxSweep::Box& box, const Fvector& way, const Fvector& forward, const Fvector& up) const
{
    const Fvector flat = way - up * way.dotproduct(up);
    const float length2 = flat.square_magnitude();
    float share = 1.f;
    if (length2 < EPS_S)
        return share;
    for (const Person& person : m_people)
    {
        Fvector between;
        float least;
        if (!stands_to(box, person, forward, up, between, least))
            continue;
        // Where the point comes to the circle round the person; one that is in it already may only leave.
        const float closing = -between.dotproduct(flat);
        if (closing <= 0.f)
            continue;
        const float inside = between.square_magnitude() - least * least;
        const float root = closing * closing - length2 * inside;
        if (root > 0.f)
            share = std::min(share, std::max((closing - std::sqrt(root)) / length2, 0.f));
    }
    return share;
}

void CameraClearance::keep_off_people(BoxSweep::Box& box, const Fvector& forward, const Fvector& up) const
{
    for (int step = 0; step < most_slides; ++step)
    {
        Fvector away{ 0.f, 0.f, 0.f };
        float deepest = clearance_gap;
        for (const Person& person : m_people)
        {
            Fvector between;
            float least;
            if (!stands_to(box, person, forward, up, between, least))
                continue;
            const float distance = between.magnitude();
            const float depth = least - distance;
            if (depth <= deepest)
                continue;
            deepest = depth;
            away = distance > EPS_L ? between * (depth / distance) : box.axis[0] * depth;
        }
        if (deepest <= clearance_gap)
            return;
        go(box, away);
    }
}
