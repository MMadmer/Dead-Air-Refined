////////////////////////////////////////////////////////////////////////////
//	Module 		: level_graph.h
//	Created 	: 02.10.2001
//  Modified 	: 11.11.2003
//	Author		: Oles Shihkovtsov, Dmitriy Iassenev
//	Description : Level graph
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/LevelStructure.hpp"
#include "xrAICore/Navigation/level_graph_space.h"
#include "xrAICore/Navigation/level_graph_cells.h"
#include "xrAICore/Navigation/level_graph_links.h"
#include "xrAICore/Navigation/level_graph_mask.h"
#include "xrAICore/Navigation/ground_pieces.h"
#include "xrAICore/Navigation/game_graph_space.h"
#include "xrAICore/Navigation/level_graph_manager.h"
#include "xrCore/_plane.h"
#include "xrCore/Tuning.h"
#include "xrCore/Threading/TaskManager.hpp"

namespace LevelGraph
{
class CHeader;
class CLevelVertex;
struct SSegment;
struct SContour;

enum ELineIntersections
{
    eLineIntersectionNone = u32(0),
    eLineIntersectionCollinear = u32(0),
    eLineIntersectionIntersect = u32(1),
    eLineIntersectionEqual = u32(2)
};

// configs\engine\ground_ways.ltx.
struct SNodeRules
{
    float corner;
    int guess_around;
    float guess_height, floor_apart, ahead, link_height, patrol_lift, edit_height;

    void Read(const Tuning::Section& in)
    {
        in(corner, "corner");
        in(guess_around, "guess_around", 0, 1024);
        in(guess_height, "guess_height");
        in(floor_apart, "floor_apart");
        in(ahead, "ahead");
        in(link_height, "link_height");
        in(patrol_lift, "patrol_lift");
        in(edit_height, "edit_height");
    }
};
inline const Tuning::Table<SNodeRules> g_node_rules{"engine_ground_nodes"};
};

class CCoverPoint;

namespace XMS
{
struct AiEdit;
}

class CLevelGraph
{
private:
    friend class CRenumbererConverter;

public:
    using CPosition = LevelGraph::CPosition;
    using CHeader = LevelGraph::CHeader;
    using CLevelVertex = LevelGraph::CLevelVertex;
    using SSegment = LevelGraph::SSegment;
    using SContour = LevelGraph::SContour;
    using ELineIntersections = LevelGraph::ELineIntersections;

    using CLevelGraphManager = LevelGraph::CLevelGraphManager;

private:
    IReader* m_reader; // level graph virtual storage
    CHeader* m_header; // level graph header
    CHeader m_xms_header_copy{}; // owned header when ai-map overlays bump the count
    CLevelGraphManager* m_nodes; // contains nodes array
    void xms_collect_aimap_overlays(pcstr level_ai_path, xr_vector<u8>& out);
    static bool xms_level_name(pcstr level_ai_path, string_path& out);
    void xms_apply_ai_edits(pcstr level_name, const xr_vector<XMS::AiEdit>& edits);
    void xms_read_links(pcstr level_name);
    bool m_spares{}; // a level with a voxel terrain: a node without links is a cell nobody can stand in
    // One mask per task worker, filled on first use. Path builds of different objects run at once,
    // and each masks its own borders around its own search: a shared mask let them clear each
    // other's bits and see each other's borders.
    mutable xr_vector<LevelGraph::CNodeMask> m_access_masks;
    GameGraph::_LEVEL_ID m_level_id; // unique level identifier
    u32 m_row_length;
    u32 m_column_length;
    u32 m_max_x;
    u32 m_max_z;
    LevelGraph::CCellIndex m_cells;
    LevelGraph::CLinks m_links;
    LevelGraph::CPieces m_pieces;

public:
    mutable CStatTimer NodeTime;

private:
    // The index of a coordinate's cell along an axis of the grid; not finite, or far off the grid, it is still off it.
    IC int cell_along(float at, float low) const;
    u32 guess_vertex_id(u32 const& current_vertex_id, Fvector const& position) const;

public:
    // A voxel terrain's level: the nodes follow the ground (level_graph_terrain.cpp). The main thread's, between
    // the path searches.
    bool has_spares() const { return m_spares; }
    bool spare(u32 id) const { return m_spares && closed(id); }
    ICF bool closed(u32 id) const;
    void set_vertex_ground(u32 id, float y, const Fvector& normal);
    void set_vertex_link(u32 id, u32 side, u32 to); // an invalid `to` takes the link away
    void set_vertex_cover(u32 id, const u8 (&high)[4], const u8 (&low)[4]);

    const LevelGraph::CLinks& links() const { return m_links; }
    // All of the level's links; one that names no node is left out. The main thread's, between the path searches.
    void set_links(xr_vector<LevelGraph::SLink> links);
    // Where in a way the ground under `begin` ends: its last node, or the one a link leads on from.
    u32 stretch_end(std::span<const u32> way, u32 begin, u32 links) const;

    // What the ways too long to be found node by node are found over.
    const LevelGraph::CPieces& pieces() const { return m_pieces; }
    // Takes in the links that changed. The main thread's, after set_vertex_link and before the next path search.
    void refresh_pieces() { m_pieces.refresh(); }
    // All of them anew, for who measures.
    void build_pieces() { m_pieces.build(*this); }

    using const_iterator = u32;
    using const_spawn_iterator = u32;
    using const_death_iterator = u32;

private:
    void Initialize(const char* filePath);

public:
    CLevelGraph();
    // for ai compiler
    CLevelGraph(const char* fileName);
    virtual ~CLevelGraph();
    IC void set_mask(const xr_vector<u32>& mask);
    IC void set_mask_no_check(const xr_vector<u32>& mask);

    IC void set_mask(u32 vertex_id);
    IC void set_mask_no_check(u32 vertex_id);

    IC void clear_mask(const xr_vector<u32>& mask);
    IC void clear_mask_no_check(const xr_vector<u32>& mask);

    IC void clear_mask(u32 vertex_id);
    IC void clear_mask_no_check(u32 vertex_id);

    IC bool is_accessible(const u32 vertex_id) const;
    // The calling worker's mask of the vertices a path may use: a search looks it up once.
    IC LevelGraph::CNodeMask& access_mask() const;
    IC void level_id(const GameGraph::_LEVEL_ID& level_id);
    IC u32 max_x() const;
    IC u32 max_z() const;
    IC void begin(const CLevelVertex& vertex, const_iterator& begin, const_iterator& end) const;
    IC void begin(const CLevelVertex* vertex, const_iterator& begin, const_iterator& end) const;
    IC void begin(u32 vertex_id, const_iterator& begin, const_iterator& end) const;
    IC u32 value(const CLevelVertex& vertex, const_iterator i) const;
    IC u32 value(const CLevelVertex* vertex, const_iterator i) const;
    IC u32 value(const u32 vertex_id, const_iterator i) const;
    IC const CHeader& header() const;
    ICF bool valid_vertex_id(u32 vertex_id) const;
    IC GameGraph::_LEVEL_ID level_id() const;
    IC void unpack_xz(const CLevelGraph::CPosition& vertex_position, u32& x, u32& z) const;
    IC void unpack_xz(const CLevelGraph::CPosition& vertex_position, int& x, int& z) const;
    IC void unpack_xz(const CLevelGraph::CPosition& vertex_position, float& x, float& z) const;
    template <typename T>
    IC void unpack_xz(const CLevelGraph::CLevelVertex& vertex, T& x, T& z) const;
    template <typename T>
    IC void unpack_xz(const CLevelGraph::CLevelVertex* vertex, T& x, T& z) const;
    ICF CLevelVertex* vertex(u32 vertex_id) const;
    ICF u32 vertex(const CLevelVertex* vertex_p) const;
    ICF u32 vertex(const CLevelVertex& vertex_r) const;
    IC const Fvector vertex_position(const CLevelGraph::CPosition& source_position) const;
    IC const Fvector& vertex_position(Fvector& dest_position, const CLevelGraph::CPosition& source_position) const;
    IC const CLevelGraph::CPosition& vertex_position(
        CLevelGraph::CPosition& dest_position, const Fvector& source_position) const;
    IC const CLevelGraph::CPosition vertex_position(const Fvector& position) const;
    IC const Fvector vertex_position(u32 vertex_id) const;
    IC const Fvector vertex_position(const CLevelVertex& vertex) const;
    IC const Fvector vertex_position(const CLevelVertex* vertex) const;
    IC float vertex_plane_y(const CLevelVertex& vertex, const float X, const float Z) const;
    IC float vertex_plane_y(const CLevelVertex* vertex, const float X, const float Z) const;
    IC float vertex_plane_y(const u32 vertex_id, const float X, const float Z) const;
    IC float vertex_plane_y(const CLevelVertex& vertex) const;
    IC float vertex_plane_y(const CLevelVertex* vertex) const;
    IC float vertex_plane_y(const u32 vertex_id) const;
    IC bool inside(const CLevelVertex& vertex, const CLevelGraph::CPosition& vertex_position) const;
    IC bool inside(const CLevelVertex& vertex, const Fvector& vertex_position) const;
    IC bool inside(const CLevelVertex* vertex, const CLevelGraph::CPosition& vertex_position) const;
    IC bool inside(const CLevelVertex* vertex, const Fvector& vertex_position) const;
    IC bool inside(const u32 vertex_id, const CLevelGraph::CPosition& vertex_position) const;
    IC bool inside(const u32 vertex_id, const Fvector& position) const;
    IC bool inside(const u32 vertex_id, const Fvector2& position) const;
    IC bool inside(const CLevelVertex& vertex, const CLevelGraph::CPosition& vertex_position, const float epsilon) const;
    IC bool inside(const CLevelVertex& vertex, const Fvector& vertex_position, const float epsilon) const;
    IC bool inside(const CLevelVertex* vertex, const CLevelGraph::CPosition& vertex_position, const float epsilon) const;
    IC bool inside(const CLevelVertex* vertex, const Fvector& vertex_position, const float epsilon) const;
    IC bool inside(const u32 vertex_id, const CLevelGraph::CPosition& vertex_position, const float epsilon) const;
    IC bool inside(const u32 vertex_id, const Fvector& position, const float epsilon) const;
    IC void project_point(const Fplane& plane, Fvector& point) const;
    IC u32 row_length() const;
    IC u32 column_length() const;
    float distance(const Fvector& position, const CLevelVertex* vertex) const;
    float distance(const Fvector& position, const u32 vertex_id) const;
    float distance(const u32 vertex_id, const Fvector& position) const;
    IC float distance(const Fvector& position, const Fvector& point0, const Fvector& point1) const;
    IC float distance(u32 vertex_id0, u32 vertex_id1) const;
    IC float distance(const CLevelVertex* tpNode0, u32 vertex_id1) const;
    IC float distance(u32 vertex_id0, const CLevelVertex* vertex) const;
    IC float distance(const CLevelVertex* node0, const CLevelVertex* node1) const;
    IC float distance(const u32 vertex_id, const CPosition& position) const;
    IC float distance(const CPosition& position, const u32 vertex_id) const;
    IC ELineIntersections intersect(
        float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4, float* x, float* y) const;
    IC ELineIntersections intersect_no_check(
        float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4, float* x, float* y) const;
    IC bool similar(const Fvector& point0, const Fvector& point1) const;
    IC bool inside(const Fvector& point, const SContour& contour) const;
    IC void intersect(SSegment& segment, const SContour& contour0, const SContour& contour1) const;
    IC float nearest(Fvector& destination, const Fvector& position, const Fvector& point0, const Fvector& point1) const;
    IC void contour(SContour& contour, u32 vertex_id) const;
    IC void contour(SContour& contour, const CLevelVertex* vertex) const;
    IC float nearest(Fvector& destination, const Fvector& position, const SContour& contour) const;
    IC bool intersect(
        Fvector& destination, const Fvector& v1, const Fvector& v2, const Fvector& v3, const Fvector& v4) const;
    IC float square(float a1, float b1, float alpha = PI_DIV_2) const;
    IC float compute_square(float angle, float AOV, float b0, float b1, float b2, float b3) const;
    IC float compute_high_square(float angle, float AOV, const CLevelVertex* vertex) const;
    IC float compute_low_square(float angle, float AOV, const CLevelVertex* vertex) const;
    IC float compute_high_square(float angle, float AOV, u32 dwNodeID) const;
    IC float compute_low_square(float angle, float AOV, u32 dwNodeID) const;
    IC float vertex_high_cover(const CLevelGraph::CLevelVertex* vertex) const;
    IC float vertex_low_cover(const CLevelGraph::CLevelVertex* vertex) const;
    IC float vertex_high_cover(const u32 vertex_id) const;
    IC float vertex_low_cover(const u32 vertex_id) const;
    float cover_in_direction(float angle, float b0, float b1, float b2, float b3) const;
    IC float high_cover_in_direction(float angle, const CLevelVertex* vertex) const;
    IC float low_cover_in_direction(float angle, const CLevelVertex* vertex) const;
    IC float high_cover_in_direction(float angle, u32 vertex_id) const;
    IC float low_cover_in_direction(float angle, u32 vertex_id) const;

    template <class _predicate>
    IC float vertex_high_cover_angle(u32 vertex_id, float inc_angle, _predicate compare_predicate) const;
    template <class _predicate>
    IC float vertex_low_cover_angle(u32 vertex_id, float inc_angle, _predicate compare_predicate) const;
    IC void set_invalid_vertex(u32& vertex_id, CLevelVertex** vertex = nullptr) const;
    IC u32 vertex_id(const CLevelGraph::CLevelVertex* vertex) const;
    u32 vertex_id(const Fvector& position) const;

    // The nodes of the cell; none off the grid.
    IC LevelGraph::CCellVertices cell_vertices(int x, int z) const;
    IC LevelGraph::CCellVertices cell_vertices(const Fvector& position) const;
    // The node whose contour is nearest to the position, the lowest id of equal ones, among the cells within `cells` of
    // the position's own along both axes; an invalid id when they hold none. Spares are no nodes to it.
    u32 nearest_vertex(const Fvector& position, u32 cells, float& distance_sqr) const;

private:
    IC u32 VertexInternal(u32 current_vertex_id, const Fvector& position) const;

public:
    u32 vertex(u32 current_vertex_id, const Fvector& position) const;
    void choose_point(const Fvector& start_point, const Fvector& finish_point, const SContour& contour, int vertex_id,
        Fvector& temp_point, int& saved_index) const;
    IC bool check_vertex_in_direction(u32 start_vertex_id, const Fvector& start_position, u32 finish_vertex_id) const;
    IC u32 check_position_in_direction(
        u32 start_vertex_id, const Fvector& start_position, const Fvector& finish_position) const;
    float mark_nodes_in_direction(u32 start_vertex_id, const Fvector& start_position, u32 finish_node,
        xr_vector<u32>& vertex_stack, xr_vector<bool>* vertex_marks) const;
    float mark_nodes_in_direction(u32 start_vertex_id, const Fvector& start_position, const Fvector& finish_point,
        xr_vector<u32>& vertex_stack, xr_vector<bool>* vertex_marks) const;
    float farthest_vertex_in_direction(u32 start_vertex_id, const Fvector& start_point, const Fvector& finish_point,
        u32& finish_vertex_id, xr_vector<bool>* tpaMarks, bool check_accessability = false) const;
    bool create_straight_path(u32 start_vertex_id, const Fvector& start_point, const Fvector& finish_point,
        xr_vector<Fvector>& tpaOutputPoints, xr_vector<u32>& tpaOutputNodes, bool bAddFirstPoint,
        bool bClearPath = true) const;
    bool create_straight_path(u32 start_vertex_id, const Fvector2& start_point, const Fvector2& finish_point,
        xr_vector<Fvector>& tpaOutputPoints, xr_vector<u32>& tpaOutputNodes, bool bAddFirstPoint,
        bool bClearPath = true) const;
    template <bool bAssignY, typename T>
    IC bool create_straight_path(u32 start_vertex_id, const Fvector2& start_point, const Fvector2& finish_point,
        xr_vector<T>& tpaOutputPoints, const T& example, bool bAddFirstPoint, bool bClearPath = true) const;
    template <typename T>
    IC void assign_y_values(xr_vector<T>& path);
    // Calls the predicate with every node a box may touch, in the order of cells and ids; the box has no height.
    template <typename P>
    IC void iterate_vertices(const Fvector& min_position, const Fvector& max_position, const P& predicate) const;
    IC bool check_vertex_in_direction(u32 start_vertex_id, const Fvector2& start_position, u32 finish_vertex_id) const;
    IC u32 check_position_in_direction(
        u32 start_vertex_id, const Fvector2& start_position, const Fvector2& finish_position) const;
    bool check_vertex_in_direction_slow(
        u32 start_vertex_id, const Fvector2& start_position, u32 finish_vertex_id) const;
    u32 check_position_in_direction_slow(
        u32 start_vertex_id, const Fvector2& start_position, const Fvector2& finish_position) const;
    IC Fvector v3d(const Fvector2& vector2d) const;
    IC Fvector2 v2d(const Fvector& vector3d) const;
    IC bool valid_vertex_position(const Fvector& position) const;
    bool neighbour_in_direction(const Fvector& direction, u32 start_vertex_id) const;
};

#include "xrAICore/Navigation/level_graph_inline.h"
#include "xrAICore/Navigation/level_graph_vertex_inline.h"
