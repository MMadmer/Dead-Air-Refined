// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The search of a way for whoever crawls: over the ground by the graph of those who walk, up walls, along ceilings, over
// roofs and down again, all in one search. It is done in slices, and stands still while surfaces it needs are not made.
#pragma once

#include "Path.h"
#include "Service.h"
#include "SurfaceFloor.h"
#include "SurfaceSpace.h"

#include "xrCore/Tuning.h"
#include "xrCommon/xr_hash_map.h"

#include <memory>
#include <optional>
#include <span>

namespace Nav
{
// Of whoever says nothing of his own: configs\engine\climbing.ltx.
struct UsualSurfaceTaste
{
    float wall, ceiling, edge, drop;

    void Read(const Tuning::Section& in)
    {
        in(wall, "wall");
        in(ceiling, "ceiling");
        in(edge, "edge");
        in(drop, "drop");
    }
};
inline const Tuning::Table<UsualSurfaceTaste> g_usual_surface_taste{"engine_climb_taste"};

struct SurfaceTaste
{
    // What a metre is worth against one on the ground.
    float wall{g_usual_surface_taste->wall};
    float ceiling{g_usual_surface_taste->ceiling};
    float edge{g_usual_surface_taste->edge}; // a right angle, in metres
    float drop{g_usual_surface_taste->drop}; // the deepest it lets itself fall, metres
    bool by_choice{}; // it leaves the ground also where the ground leads to the goal
};

class SurfaceSearch
{
public:
    // The space and the floor have to live as long as the search does.
    void begin(const SurfaceSpace& space, const SurfaceFloor& floor, const SurfaceTaste& taste, const SurfacePlace& from,
        const SurfacePlace& to);
    // A slice of the work.
    Outcome go_on();

    // What was found, the ends among it. A body that goes from point to point with its "up" turning evenly meets nothing
    // but the surface it is on.
    xr_vector<PathPoint>& line() { return m_line; }
    // The changes of the space it was found with.
    u32 since() const { return m_since; }

private:
    // A node of the ground, or a surfel of a tile that is held.
    using Node = u32;
    static constexpr Node Ground = 1u << 31;
    static constexpr Node NoNode = u32(-1);

    // What the ground has to say about a surfel.
    struct Below
    {
        u32 node; // under it, or None
        bool known;
        bool stands; // on that node
        bool open; // the creature may be there
    };

    struct Held
    {
        u32 tile;
        std::shared_ptr<const SurfaceTile> surfaces;
        xr_vector<Below> below; // of every surfel
    };

    enum class By : u8
    {
        Ground, // from a node of it to the next, onto a surfel that stands on it or back
        Link,
        Fall,
    };

    struct Step
    {
        Fvector position;
        Node node;
        u32 from; // step
        float cost;
        float total;
        By by;
        bool done;
    };

    struct Open
    {
        float total;
        u32 step;
    };

    // A node looked for: there is none, or it is not known yet.
    enum class Found : u8
    {
        Yes,
        No,
        Unknown,
    };

    enum class Stage : u8
    {
        Ends,
        Nodes,
    };

    const SurfaceSpace* m_space{};
    const SurfaceFloor* m_floor{};
    SurfaceTaste m_taste;
    SurfacePlace m_from{}, m_to{};
    Stage m_stage{};
    u32 m_since{}; // the changes of the space the tiles that are held were taken with
    Node m_start{}, m_goal{};
    bool m_wide{}; // surfaces are looked for along all of the ground
    float m_greed{};
    xr_vector<Held> m_held;
    xr_vector<Step> m_steps;
    xr_flat_hash_map<Node, u32> m_places; // the step of a node
    xr_vector<Open> m_open;
    std::optional<u32> m_unfinished; // the step whose neighbours were not all known
    u32 m_looked{}; // nodes and links in this slice

    xr_vector<PathPoint> m_line;

    void let_go();

    // ---- The nodes ----

    static Node node_of(const u32 held, const u32 surfel) { return held << 16 | surfel; }
    const Surfel& surfel_of(const Node surfel) const { return m_held[surfel >> 16].surfaces->surfels()[surfel & 0xffff]; }
    // Finds the tile of a cell among those that are held; `ask` for it when it is not.
    Found hold(const SurfaceCell& cell, bool ask, u32& held);
    Found surfel_at(const SurfaceCell& cell, u32 facing, bool ask, Node& surfel);
    // Where a link of a surfel leads.
    Found follow(Node from, SurfaceLink link, bool ask, Node& to);
    const Below& below(Node surfel);
    u32 ground_at(const Fvector& place, float up_to) const;

    // ---- The search ----

    Outcome find_ends();
    Found settle(const SurfacePlace& place, Node& node);
    void start();
    Outcome search();
    // Enter what is next to a step. False when some of it is unknown.
    bool enter_next(u32 step);
    bool enter_from_ground(u32 step);
    bool enter_from_surface(u32 step);
    bool enter_below(u32 step);
    // Whether more than the ground is to be reached from a surfel on it.
    bool is_rim(Node surfel);
    void enter(u32 from, Node node, const Fvector& position, float cost, By by);
    float worth(const Surfel& surfel) const;

    // ---- The line ----

    void draw(u32 step);
    // From a step of the way on, as long as it goes on the same way; the step it has come to.
    size_t draw_ground(std::span<const u32> way, size_t at);
    size_t draw_surface(std::span<const u32> way, size_t at);
    void put(const PathPoint& point);
    void put(const Fvector& place, const Fvector& up, Node node, Locomotion mode)
    {
        put({.position = place, .vertex_id = floor_of(node), .velocity = 0, .up = up, .mode = mode});
    }
    // Where the link between two surfels bends, or nothing when it is straight.
    const Fvector* bend_between(Node from, Node to);
    bool leads_straight(Node from, Node to);
    u32 floor_of(Node node) { return node & Ground ? node & ~Ground : below(node).node; }
};
} // namespace Nav
