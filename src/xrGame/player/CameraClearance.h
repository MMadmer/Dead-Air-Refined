// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Common/math/BoxSweep.h"
#include "xrCDB/SpatialIndex.h"
#include "xrCDB/xrCDB.h"
#include "xrEngine/xr_collide_form.h"

class CPhysicsShellHolder;
class IGameObject;
struct CameraPose;

// The room an eye needs: its near plane with a skin round it, and as much again behind it, half as much below.
BoxSweep::Box eye_box(const CameraPose& eye);

// What stands around a camera, and where the camera may be among it. Gathered for the place the camera may come to in this
// frame: the triangles of the level, voxel terrain included, the shapes of the bones of things, and a pillar for every
// creature on its feet. What a body walks through - leaves, nets - lets the camera through as well. Knows nothing of the
// physics' world. The body of the player asks it as well, before it climbs over something.
class CameraClearance
{
public:
    // `owner`, the player and what they carry are no obstacle, nor is `partner`, whom the player takes hold of. With `people`
    // the camera is told to keep off them as well.
    void gather(const Fbox& region, const IGameObject* owner, bool people, const IGameObject* partner = nullptr);
    // For the body itself: what stops the player alone counts too.
    void gather_for_body(const Fbox& region, const IGameObject* owner, const IGameObject* partner = nullptr);

    // The box goes by `way` and slides along what it meets.
    void go(BoxSweep::Box& box, const Fvector& way) const;
    // The share of the way the box goes before it meets something.
    float free_share(const BoxSweep::Box& box, const Fvector& way) const;
    struct Met
    {
        float share{1.f};
        Fvector normal{0.f, 0.f, 0.f}; // from it to the box
        bool bears{}; // the level, or a thing that stands still and does not give way: a man may lean on it
    };
    Met look(const BoxSweep::Box& box, const Fvector& way) const;
    // Out of what has come into the box by itself.
    void get_out(BoxSweep::Box& box) const;
    // Nothing stands in the box.
    bool is_free(const BoxSweep::Box& box) const;

    // A face is not looked at from the inside: a box that looks `forward` stays off the people before it.
    float share_off_people(
        const BoxSweep::Box& box, const Fvector& way, const Fvector& forward, const Fvector& up) const;
    void keep_off_people(BoxSweep::Box& box, const Fvector& forward, const Fvector& up) const;

    // The share of a long way that is free. Gathers for itself, and only what the way passes: the level piece by piece as
    // far as it is open, then each of the things on what is left of it, once.
    float look_along(const BoxSweep::Box& box, const Fvector& way, const IGameObject* owner);

private:
    // A convex piece of what was gathered: its corners and directions lie in the common lists.
    struct Piece
    {
        Fbox bounds;
        float radius;
        u32 point, direction;
        u8 points, faces, edges;
        bool bears;
    };
    struct Person
    {
        Fvector centre;
        float radius, half_height;
    };

    BoxSweep::Body body(const Piece& piece) const;
    // Calls `see` with every piece that touches the bounds.
    template <typename See>
    void each_near(const Fbox& bounds, See&& see) const;
    // Of the box on all of its way.
    static Fbox bounds_of(const BoxSweep::Box& box, const Fvector& way = {0.f, 0.f, 0.f});
    BoxSweep::Touch meet(const BoxSweep::Box& box, const Fvector& way) const;
    // How the box stands to a person, square to `up`: from him to a point before the box, and how near that may come. False:
    // they pass at different heights.
    static bool stands_to(const BoxSweep::Box& box, const Person& person, const Fvector& forward, const Fvector& up,
        Fvector& between, float& least);

    // A piece is what was added between the two; one that lies off the region is dropped again.
    void begin();
    void end(u32 faces, float radius);
    void add_triangle(const Fvector* corners);
    void add_box(const Fmatrix& frame, const Fvector& half);
    void add_ball(const Fsphere& ball);
    void add_cylinder(const Fcylinder& cylinder);
    // The body of a creature that stands on its feet; false: the object is none.
    static bool find_body(CPhysicsShellHolder& object, Fcylinder& body);
    void add_object(CPhysicsShellHolder& object);

    void clear();
    bool lets_through(u16 material) const;
    // What of the level is in the region, which becomes the one that is gathered.
    void add_level(const Fbox& region);
    // The things in the region that are obstacles come into the list of the found ones.
    void find_things(const Fbox& region, const IGameObject* owner, const IGameObject* partner = nullptr);
    void add_things();

    Fbox m_region;
    bool m_for_body{};
    bool m_bears{}; // what is being added
    xr_vector<Fvector> m_points;
    xr_vector<Fvector> m_directions; // the faces' of a piece, then the edges'
    xr_vector<Piece> m_pieces;
    xr_vector<Person> m_people;

    // Kept for their memory.
    CDB::COLLIDER m_level;
    xr_vector<ISpatial*> m_found;
};
