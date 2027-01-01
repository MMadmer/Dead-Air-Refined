// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The AI map follows the voxel terrain (docs/dead-air/VOXEL_TERRAIN.md, "The AI map"). level.ai holds a node for every
// cell of the terrain; where nobody can stand the node has no links. An edit gives the nodes over it their new height,
// slope, links and cover, and the cover points with them; the rest of the map and every id stay. All of it derives from
// the field, so a save carries none of it.

#include "StdAfx.h"

#include "xrEngine/VoxelTerrain.h"
#include "creature/CustomMonster.h"
#include "base/ai_space.h"
#include "creature/cover_manager.h"
#include "level/level_roads.h"
#include "creature/movement_manager.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrCommon/xr_unordered_map.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCore/Tuning.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "xrVoxel/xrVoxel.h"

namespace
{
constexpr float kPiece = 8.f; // metres: what is looked at as a whole
constexpr u32 kFloors = 8;

// configs\engine\voxel_navigation.ltx; metres
struct NavigationData
{
    float on_ground, looks_from, headroom;
    float slope; // the upright part of a normal
    float step, rough, ground_share;
    float body_middle;
    Fvector body_half;
    float same_height, same_slope;
    float cover_reach, cover_low, cover_high;
    int cover_rays;
    float path_reach;

    void Read(const Tuning::Section& in)
    {
        in(on_ground, "on_ground");
        in(looks_from, "looks_from");
        in(headroom, "headroom");
        in(slope, "slope");
        in(step, "step");
        in(rough, "rough");
        in(ground_share, "ground_share", 0.f, 1.f);
        in(body_middle, "body_middle");
        in(body_half, "body_half");
        in(same_height, "same_height");
        in(same_slope, "same_slope");
        in(cover_reach, "cover_reach");
        in(cover_rays, "cover_rays", 1, 16);
        in(cover_low, "cover_low");
        in(cover_high, "cover_high");
        in(path_reach, "path_reach");
    }
};
const Tuning::Table<NavigationData> g_navigation{"engine_voxel_navigation"};

struct Cell
{
    int x, z;
    bool operator==(const Cell&) const = default;
};

struct Ground
{
    float y;
    Fvector n;
    bool open;
};

class Navigation
{
public:
    void queue(const Fbox& box, bool edited_only)
    {
        const CVoxelTerrain& terrain = voxel_terrain(*g_pGameLevel);
        if (!ai().get_level_graph() || !ai().level_graph().has_spares() || !box.is_valid())
            return;
        if (!edited_only)
        {
            const float grow = terrain.Desc().voxel;
            add(box.vMin.x - grow, box.vMin.z - grow, box.vMax.x + grow, box.vMax.z + grow);
            return;
        }
        const vox_desc& desc = terrain.Desc();
        const float side = float(VOX_TILE) * desc.voxel;
        for (u32 z = 0; z < desc.size[1] / VOX_TILE; ++z)
            for (u32 x = 0; x < desc.size[0] / VOX_TILE; ++x)
                if (vox_tile_edited(terrain.Field(), x, z))
                {
                    const float x0 = desc.origin[0] + float(x) * side, z0 = desc.origin[2] + float(z) * side;
                    add(x0 - desc.voxel, z0 - desc.voxel, x0 + side, z0 + side);
                }
    }

    bool process(float budget)
    {
        if (m_pieces.empty() && m_covered == m_changed.size())
            return true;
        const CLevelGraph& graph = ai().level_graph();
        if (m_known.empty())
        {
            m_known.resize(graph.header().vertex_count());
            m_ground.resize(graph.header().vertex_count());
            m_open.resize(graph.header().vertex_count());
            m_barred.resize(graph.header().vertex_count());
        }
        CTimer timer;
        timer.Start();
        const bool all = budget == flt_max;
        const auto spent = [&] { return !all && timer.GetElapsed_sec() * 1000.f >= budget; };
        while (true)
        {
            if (m_covered < m_changed.size())
            {
                if (all)
                {
                    xr_parallel_for("ai: dug ground", TaskRange<size_t>(m_covered, m_changed.size()), [this](const TaskRange<size_t>& range) {
                        for (size_t i = range.begin(); i != range.end(); ++i)
                            m_covers[i] = cover(m_changed[i]);
                    });
                    m_covered = m_changed.size();
                }
                else
                    while (m_covered < m_changed.size())
                    {
                        m_covers[m_covered] = cover(m_changed[m_covered]);
                        ++m_covered;
                        if (spent())
                            return false;
                    }
                finish();
            }
            if (m_pieces.empty())
                return true;
            if (spent())
                return false;
            const auto it = m_pieces.begin();
            const Fbox2 rect = it->second;
            m_pieces.erase(it);
            look(rect);
            if (m_changed.empty())
                continue;
            m_changed_box.merge(rect);
            m_moved = true;
            m_covers.resize(m_changed.size());
        }
    }

    // The creatures with a path near what changed look for a new one.
    void repath()
    {
        if (!m_moved)
            return;
        m_moved = false;
        const Fbox2 box = m_changed_box;
        m_changed_box.invalidate();
        LevelRoads::changed(box);
        CObjectList& objects = g_pGameLevel->Objects;
        const float reach = g_navigation->path_reach;
        for (u32 i = 0; i < objects.o_count(); ++i)
        {
            CGameObject* object = smart_cast<CGameObject*>(objects.o_get_by_iterator(i));
            CCustomMonster* monster = object && !object->getDestroy() ? object->cast_custom_monster() : nullptr;
            if (!monster || !monster->g_Alive())
                continue;
            const Fvector& p = monster->Position();
            if (p.x > box.min.x - reach && p.x < box.max.x + reach && p.z > box.min.y - reach &&
                p.z < box.max.y + reach)
                monster->movement().on_restrictions_change();
        }
    }

private:
    void add(float x0, float z0, float x1, float z1)
    {
        for (int z = iFloor(z0 / kPiece); z <= iFloor(z1 / kPiece); ++z)
            for (int x = iFloor(x0 / kPiece); x <= iFloor(x1 / kPiece); ++x)
            {
                Fbox2 rect;
                rect.min.set(std::max(x0, float(x) * kPiece), std::max(z0, float(z) * kPiece));
                rect.max.set(std::min(x1, float(x + 1) * kPiece), std::min(z1, float(z + 1) * kPiece));
                const u64 key = u64(u32(x)) << 32 | u32(z);
                if (const auto [it, fresh] = m_pieces.try_emplace(key, rect); !fresh)
                    it->second.merge(rect);
            }
    }

    Cell cell_of(u32 id) const
    {
        Cell c;
        ai().level_graph().unpack_xz(ai().level_graph().vertex(id), c.x, c.z);
        return c;
    }

    // What level.ai says of a node, taken before anything changes it: on the terrain or on something built, whether one
    // can be there, and whether the ground is the reason when not.
    void know(u32 id)
    {
        if (m_known[id])
            return;
        m_known[id] = true;
        const CLevelGraph& graph = ai().level_graph();
        m_open[id] = !graph.closed(id);
        const Fvector p = graph.vertex_position(id);
        float floors[kFloors + 1];
        const vox_field* const built_on = voxel_terrain(*g_pGameLevel).Built();
        u32 count = vox_floors(built_on, p.x, p.z, 0.f, floors, kFloors);
        floors[count++] = vox_height_at(built_on, p.x, p.z); // a spare's, between two columns of a wall
        if (std::none_of(floors, floors + count, [&](float y) { return _abs(y - p.y) < g_navigation->on_ground; }))
            return;
        // A floor just over the ground is the floor's node.
        CDB::MODEL* model = g_pGameLevel->ObjectSpace.GetStaticModel();
        const float above = g_navigation->looks_from;
        m_xrc.ray_query(CDB::OPT_CULL, model, Fvector{p.x, p.y + above, p.z}, Fvector{0.f, -1.f, 0.f},
            above + g_navigation->on_ground);
        float ground = flt_max, built = flt_max;
        for (size_t i = 0; i < m_xrc.r_count(); ++i)
        {
            const CDB::RESULT& hit = m_xrc.r_begin()[i];
            float& nearest = u32(hit.id) < u32(model->get_tris_count()) ? built : ground;
            if (&nearest == &ground || solid(hit))
                nearest = std::min(nearest, hit.range);
        }
        m_ground[id] = !(built < ground);
        m_barred[id] = m_ground[id] && !m_open[id] && read(built_on, p, graph.header().cell_size() * 0.5f).open;
    }

    static bool solid(const CDB::RESULT& hit)
    {
        const SGameMtl* mtl = GMLib.GetMaterialByIdx(hit.face.material);
        return mtl && !mtl->Flags.test(SGameMtl::flPassable);
    }

    // The ground of a node's cell: the plane through the floors nearest to where the node was, raised to the highest.
    static Ground read(const vox_field* field, const Fvector& at, float half)
    {
        const vox_desc& desc = voxel_terrain(*g_pGameLevel).Desc();
        const auto first = [&](float v, u32 axis) { return iFloor((v - half - desc.origin[axis * 2]) / desc.voxel + 0.01f); };
        const auto last = [&](float v, u32 axis) { return iCeil((v + half - desc.origin[axis * 2]) / desc.voxel - 0.01f); };
        Fvector points[64];
        u32 count = 0, columns = 0;
        for (int z = first(at.z, 1); z <= last(at.z, 1); ++z)
            for (int x = first(at.x, 0); x <= last(at.x, 0) && count < std::size(points); ++x)
            {
                ++columns;
                const float wx = desc.origin[0] + float(x) * desc.voxel, wz = desc.origin[2] + float(z) * desc.voxel;
                float floors[kFloors];
                const u32 n = vox_floors(field, wx, wz, g_navigation->headroom, floors, kFloors);
                if (!n)
                    continue;
                const float y = *std::min_element(
                    floors, floors + n, [&](float a, float b) { return _abs(a - at.y) < _abs(b - at.y); });
                points[count++].set(wx - at.x, y, wz - at.z);
            }
        Ground ground{at.y, {0.f, 1.f, 0.f}, false};
        if (count < 3 || float(count) < g_navigation->ground_share * float(columns))
        {
            if (count)
                ground.y = points[0].y;
            return ground;
        }
        // least squares of y = a x + b z + c
        double sx = 0, sz = 0, sy = 0, sxx = 0, szz = 0, sxz = 0, sxy = 0, szy = 0;
        for (u32 i = 0; i < count; ++i)
        {
            const Fvector& p = points[i];
            sx += p.x, sz += p.z, sy += p.y, sxx += p.x * p.x, szz += p.z * p.z, sxz += p.x * p.z, sxy += p.x * p.y, szy += p.z * p.y;
        }
        const double inv = 1. / count;
        sxx -= sx * sx * inv, szz -= sz * sz * inv, sxz -= sx * sz * inv, sxy -= sx * sy * inv, szy -= sz * sy * inv;
        const double det = sxx * szz - sxz * sxz;
        const double a = _abs(det) > 1e-6 ? (sxy * szz - szy * sxz) / det : 0., b = _abs(det) > 1e-6 ? (szy * sxx - sxy * sxz) / det : 0.;
        const double c = (sy - a * sx - b * sz) * inv;
        double over = -1e9, under = 1e9;
        for (u32 i = 0; i < count; ++i)
        {
            const double off = points[i].y - (a * points[i].x + b * points[i].z + c);
            over = std::max(over, off), under = std::min(under, off);
        }
        ground.n.set(float(-a), 1.f, float(-b));
        ground.n.normalize();
        ground.y = float(c + std::max(over, 0.));
        ground.open = ground.n.y >= g_navigation->slope && over - under < g_navigation->rough * 2.f;
        return ground;
    }

    // Something built stands where a body would be.
    bool blocked(const Fvector& at)
    {
        CDB::MODEL* model = g_pGameLevel->ObjectSpace.GetStaticModel();
        m_xrc.box_query(CDB::OPT_FULL_TEST, model, Fvector{at.x, at.y + g_navigation->body_middle, at.z},
            g_navigation->body_half);
        for (size_t i = 0; i < m_xrc.r_count(); ++i)
            if (const CDB::RESULT& hit = m_xrc.r_begin()[i]; u32(hit.id) < u32(model->get_tris_count()) && solid(hit))
                return true;
        return false;
    }

    void look(const Fbox2& rect)
    {
        CLevelGraph& graph = const_cast<CLevelGraph&>(ai().level_graph());
        const float cell = graph.header().cell_size();
        const Fvector& low = graph.header().box().vMin;
        const int x0 = iFloor((rect.min.x - low.x) / cell), x1 = iCeil((rect.max.x - low.x) / cell);
        const int z0 = iFloor((rect.min.y - low.z) / cell), z1 = iCeil((rect.max.y - low.z) / cell);
        const vox_field* const field = voxel_terrain(*g_pGameLevel).Field();
        m_changed.clear();
        m_covered = 0;
        for (int x = x0; x <= x1; ++x)
            for (int z = z0; z <= z1; ++z)
            {
                for (const u32 id : graph.cell_vertices(x, z))
                {
                    know(id);
                    if (!m_ground[id])
                        continue;
                    const Fvector at = graph.vertex_position(id);
                    Ground ground = read(field, at, cell * 0.5f);
                    Fvector old;
                    pvDecompress(old, graph.vertex(id)->plane());
                    const bool lies = _abs(ground.y - at.y) < g_navigation->same_height &&
                        old.dotproduct(ground.n) > g_navigation->same_slope;
                    if (lies && (ground.open == m_open[id] || m_barred[id]))
                        continue;
                    ground.open = ground.open && !blocked({at.x, ground.y, at.z});
                    if (lies && ground.open == m_open[id])
                        continue;
                    m_barred[id] = false;
                    graph.set_vertex_ground(id, ground.y, ground.n);
                    m_open[id] = ground.open;
                    m_changed.push_back(id);
                }
            }
        for (const u32 id : m_changed)
            for (u32 side = 0; side < 4; ++side)
                link(graph, id, side);
    }

    float border(const CLevelGraph& graph, u32 id, u32 side) const
    {
        const float half = graph.header().cell_size() * 0.5f;
        Fvector p = graph.vertex_position(id);
        p.x += side == 0 ? -half : side == 2 ? half : 0.f;
        p.z += side == 1 ? half : side == 3 ? -half : 0.f;
        return graph.vertex_plane_y(id, p.x, p.z);
    }

    // Links go both ways, as the AI map builder's do between cells one walks from to the other and back.
    void link(CLevelGraph& graph, u32 id, u32 side)
    {
        const Cell c = cell_of(id);
        const u32 back = (side + 2) & 3;
        const auto others =
            graph.cell_vertices(c.x + (side == 2) - (side == 0), c.z + (side == 1) - (side == 3));
        const float edge = border(graph, id, side);
        u32 best = u32(-1);
        float least = g_navigation->step;
        if (m_open[id])
            for (const u32 other : others)
            {
                know(other);
                if (!m_open[other])
                    continue;
                if (const float step = _abs(border(graph, other, back) - edge); step <= least)
                    best = other, least = step;
            }
        graph.set_vertex_link(id, side, best);
        for (const u32 other : others)
        {
            const u32 to = graph.vertex(other)->link(back);
            if (other == best && !graph.valid_vertex_id(to))
                graph.set_vertex_link(other, back, id);
            else if (other != best && to == id)
                graph.set_vertex_link(other, back, u32(-1));
        }
    }

    struct Cover
    {
        u8 high[4], low[4];
    };

    // The open share of every side, standing and crouched: 15 is open, 0 is full cover.
    Cover cover(u32 id) const
    {
        Cover result;
        const Fvector at = ai().level_graph().vertex_position(id);
        CDB::COLLIDER xrc;
        CDB::MODEL* model = g_pGameLevel->ObjectSpace.GetStaticModel();
        for (u32 side = 0; side < 4; ++side)
            for (u32 low = 0; low < 2; ++low)
            {
                u32 open = 0;
                const int rays = g_navigation->cover_rays;
                for (int k = 0; k < rays; ++k)
                {
                    // 0: -x, 1: +z, 2: +x, 3: -z
                    const float angle = (float(side) + (float(k) - float(rays - 1) * 0.5f) / float(rays)) * PI_DIV_2;
                    const Fvector dir{-_cos(angle), 0.f, _sin(angle)};
                    const float height = low ? g_navigation->cover_low : g_navigation->cover_high;
                    xrc.ray_query(
                        CDB::OPT_ONLYFIRST, model, Fvector{at.x, at.y + height, at.z}, dir, g_navigation->cover_reach);
                    open += !xrc.r_count();
                }
                (low ? result.low : result.high)[side] = u8(open * 15 / rays);
            }
        return result;
    }

    void finish()
    {
        CLevelGraph& graph = const_cast<CLevelGraph&>(ai().level_graph());
        for (size_t i = 0; i < m_changed.size(); ++i)
            graph.set_vertex_cover(m_changed[i], m_covers[i].high, m_covers[i].low);
        // a cover point depends on the links of its cell's neighbours two cells away
        m_around.clear();
        for (const u32 id : m_changed)
        {
            const Cell c = cell_of(id);
            for (int x = -2; x <= 2; ++x)
                for (int z = -2; z <= 2; ++z)
                {
                    for (const u32 other : graph.cell_vertices(c.x + x, c.z + z))
                        m_around.push_back(other);
                }
        }
        std::sort(m_around.begin(), m_around.end());
        m_around.erase(std::unique(m_around.begin(), m_around.end()), m_around.end());
        ai().covers_to_change().update(m_around);
        m_changed.clear();
        m_covered = 0;
    }

    // a node: looked at before, on the terrain, one can be there, closed by level.ai for another reason than its ground
    xr_vector<bool> m_known, m_ground, m_open, m_barred;
    xr_unordered_map<u64, Fbox2> m_pieces;
    xr_vector<u32> m_changed, m_around;
    xr_vector<Cover> m_covers;
    size_t m_covered{};
    Fbox2 m_changed_box = [] { Fbox2 b; b.invalidate(); return b; }();
    bool m_moved{};
    CDB::COLLIDER m_xrc;
};

xr_unique_ptr<Navigation> s_navigation;
} // namespace

namespace VoxelGame::Nav
{
void Reset() { s_navigation.reset(); }

void Queue(const Fbox& box, bool edited_only)
{
    if (!s_navigation)
        s_navigation = xr_make_unique<Navigation>();
    s_navigation->queue(box, edited_only);
}

bool Process(float budget_milliseconds)
{
    if (!s_navigation)
        return true;
    const bool done = s_navigation->process(budget_milliseconds);
    if (ai().get_level_graph())
        ai().level_graph().refresh_pieces();
    if (done)
        s_navigation->repath();
    return done;
}

void Finish() { Process(flt_max); }
} // namespace VoxelGame::Nav
