////////////////////////////////////////////////////////////////////////////
//	Module 		: level_graph.cpp
//	Created 	: 02.10.2001
//  Modified 	: 11.11.2003
//	Author		: Oles Shihkovtsov, Dmitriy Iassenev
//	Description : Level graph
////////////////////////////////////////////////////////////////////////////

#include "pch.hpp"
#include "level_graph.h"
#include "path_query_log.h"
#include "xrCore/XMS/xms_core.h"
#include "xrCore/XMS/xms_level_edits.h"


CLevelGraph::CLevelGraph(const char* fileName)
    : m_level_id(GameGraph::_LEVEL_ID(-1))
{
    string_path filePath;
    strconcat(sizeof(filePath), filePath, fileName, LEVEL_GRAPH_NAME);
    Initialize(filePath);
}

CLevelGraph::CLevelGraph()
{
    string_path filePath;
    FS.update_path(filePath, "$level$", LEVEL_GRAPH_NAME);
    Initialize(filePath);
}

void CLevelGraph::Initialize(const char* filePath)
{
    m_reader = FS.r_open(filePath);
    R_ASSERT3(m_reader, "Please, compile AI for the level.", filePath);
    R_ASSERT3(m_reader->length() >= sizeof(CHeader), "The AI map has no header.", filePath);
    // m_header & data
    m_header = (CHeader*)m_reader->pointer();
    ASSERT_XRAI_VERSION_MATCH(header().version(), "Level graph");
    R_ASSERT3(header().vertex_count() < NodeCompressed::LINK_MASK, "The AI map's header is broken.", filePath);
    m_reader->advance(sizeof(CHeader));

    // XMS: module ai-map overlays append nodes after the base array. The
    // header and node array move to an owned heap copy with a bumped count.
    // AI edits change nodes in place, so they need the heap copy too: the
    // file's own array may be mapped read-only.
    xr_vector<u8> overlay_nodes;
    if (header().version() == XRAI_CURRENT_VERSION)
        xms_collect_aimap_overlays(filePath, overlay_nodes);
    string_path level_name{};
    xr_vector<XMS::AiEdit> ai_edits;
    if (XMS::Active() && xms_level_name(filePath, level_name))
        XMS::ReadAiEdits(level_name, ai_edits);
    string_path terrain_path;
    xr_strcpy(terrain_path, filePath);
    if (pstr file_part = strrchr(terrain_path, _DELIMITER))
    {
        file_part[1] = 0;
        m_spares = header().version() == XRAI_CURRENT_VERSION && XMS::LevelHasOwnTerrain(terrain_path);
    }
    if (!overlay_nodes.empty() || m_spares || (!ai_edits.empty() && header().version() == XRAI_CURRENT_VERSION))
    {
        const u32 base_count = header().vertex_count();
        const u32 extra_count = u32(overlay_nodes.size() / sizeof(CLevelVertex));
        const size_t total = size_t(base_count) + extra_count;
        // one block: header copy + nodes (+1 sentinel like the converters)
        m_xms_header_copy = *m_header;
        m_xms_header_copy.xms_set_vertex_count(u32(total));
        m_header = &m_xms_header_copy;
        auto* nodes = xr_alloc<CLevelVertex>(total + 1);
        CLevelGraphManager::copy_nodes(*m_reader, nodes, base_count);
        if (extra_count)
            memcpy(nodes + base_count, overlay_nodes.data(), overlay_nodes.size());
        memset(nodes + total, 0, sizeof(CLevelVertex));
        m_nodes = xr_new<CLevelGraphManager>(nodes, total);
        if (extra_count)
            Msg("* XMS: ai-map overlay: +%u node(s) on top of %u", extra_count, base_count);
    }
    else
        m_nodes = xr_new<CLevelGraphManager>(m_reader, header().vertex_count(), header().version());

    const auto& box = header().box();
    m_row_length = iFloor((box.vMax.z - box.vMin.z) / header().cell_size() + EPS_L + 1.5f);
    m_column_length = iFloor((box.vMax.x - box.vMin.x) / header().cell_size() + EPS_L + 1.5f);
    R_ASSERT3(s32(m_row_length) > 0 && s32(m_column_length) > 0 && u64(m_row_length) * m_column_length < u64(1) << 28,
        "The AI map's bounds are broken.", filePath);
    // A thread of the scheduler has a mask of its own by its number; the first is the main thread's.
    m_access_masks.resize(TaskScheduler ? TaskScheduler->GetThreadsCount() : 1);
    m_access_masks.front().open_all(header().vertex_count());
    unpack_xz(vertex_position(box.vMax), m_max_x, m_max_z);
    if (const u32 lost = m_cells.build(m_nodes->begin(), header().vertex_count(), m_column_length * m_row_length))
        Msg("! [ai map] %s: %u node(s) lie outside of the level's grid, nothing will find them", filePath, lost);
    if (!ai_edits.empty())
        xms_apply_ai_edits(level_name, ai_edits);
    if (level_name[0])
        xms_read_links(level_name);
    build_pieces();
}

const LevelGraph::CPieces& CLevelGraph::pieces() const
{
    m_pieces.refresh();
    return m_pieces;
}

// ".../levels/<name>/level.ai" -> the level's folder name
bool CLevelGraph::xms_level_name(pcstr level_ai_path, string_path& out)
{
    string_path buffer;
    xr_strcpy(buffer, level_ai_path);
    pstr file_part = strrchr(buffer, _DELIMITER);
    if (!file_part)
        return false;
    *file_part = 0;
    pcstr level_name = strrchr(buffer, _DELIMITER);
    xr_strcpy(out, level_name ? level_name + 1 : buffer);
    return out[0] != 0;
}

// overlay.aiedit: the node whose cell holds (x, z) and whose height is nearest `old y`, within 2 m,
// takes the new height and plane; a closed one loses its links both ways. No node is added,
// removed or moved in the array: the vertex ids saves keep stay what they were.
void CLevelGraph::xms_apply_ai_edits(pcstr level_name, const xr_vector<XMS::AiEdit>& edits)
{
    constexpr float max_height_gap = 2.f;
    constexpr u32 no_link = NodeCompressed::LINK_MASK;
    CLevelVertex* const nodes = m_nodes->begin();
    u32 moved = 0, closed = 0, skipped = 0;
    for (const XMS::AiEdit& edit : edits)
    {
        u32 best = u32(-1);
        float best_gap = max_height_gap;
        for (const u32 id : cell_vertices({edit.x, edit.old_y, edit.z}))
        {
            const float gap = _abs(vertex_position(nodes[id].position()).y - edit.old_y);
            if (gap < best_gap || (gap == best_gap && best == u32(-1)))
            {
                best_gap = gap;
                best = id;
            }
        }
        if (best == u32(-1))
        {
            ++skipped;
            continue;
        }

        // The packed node itself: CLevelVertex hides its setters behind the getters of the same names.
        NodeCompressed& node = nodes[best];
        int packed_y = iFloor(65535.f * (edit.new_y - header().box().vMin.y) / header().factor_y() + EPS_S);
        clamp(packed_y, 0, 65535);
        node.p.y(u16(packed_y));
        node.plane = pvCompress(edit.normal);
        ++moved;

        if (!(edit.flags & 1))
            continue;
        for (u8 k = 0; k < 4; ++k)
        {
            const u32 neighbour = node.link(k);
            if (valid_vertex_id(neighbour))
            {
                NodeCompressed& other = nodes[neighbour];
                for (u8 back = 0; back < 4; ++back)
                    if (other.link(back) == best)
                        other.link(back, no_link);
            }
            node.link(k, no_link);
        }
        ++closed;
    }
    Msg("* [ai edits] %s: %u node(s) moved, %u closed, %u skipped", level_name, moved, closed, skipped);
}

// gathers XAM1 overlay files of every applicable module for this level
void CLevelGraph::xms_collect_aimap_overlays(pcstr level_ai_path, xr_vector<u8>& out)
{
    if (!XMS::Active())
        return;
    string_path level_name;
    if (!xms_level_name(level_ai_path, level_name))
        return;

    for (const auto& m : XMS::Modules())
    {
        if (!XMS::ModuleApplies(m))
            continue;
        string_path path;
        xr_sprintf(path, "%slevels" DELIMITER "%s" DELIMITER "overlay.aimap", m.root.c_str(), level_name);
        FILE* f = fopen(path, "rb");
        if (!f)
            continue;
        u32 magic = 0, version = 0, count = 0;
        const bool header_ok = 1 == fread(&magic, 4, 1, f) && 1 == fread(&version, 4, 1, f) &&
            1 == fread(&count, 4, 1, f) && magic == 0x314D4158 /*XAM1*/ && version == 1;
        if (!header_ok || !count)
        {
            fclose(f);
            Msg("! XMS: bad aimap overlay [%s]", path);
            continue;
        }
        // The count is the file's word: no more nodes than its bytes are.
        const long nodes_at = ftell(f);
        fseek(f, 0, SEEK_END);
        const long file_size = ftell(f);
        fseek(f, nodes_at, SEEK_SET);
        count = u32(std::min<size_t>(count, size_t(std::max(file_size - nodes_at, 0l)) / sizeof(CLevelVertex)));
        const size_t offset = out.size();
        out.resize(offset + size_t(count) * sizeof(CLevelVertex));
        const size_t got = fread(out.data() + offset, sizeof(CLevelVertex), count, f);
        fclose(f);
        out.resize(offset + got * sizeof(CLevelVertex));
        Msg("* XMS: aimap overlay [%s]: %u node(s) (module %s)", level_name, count, m.id.c_str());
    }
}

CLevelGraph::~CLevelGraph()
{
    PathQueryLog::stop();
    xr_delete(m_nodes);
    FS.r_close(m_reader);
}

u32 CLevelGraph::nearest_vertex(const Fvector& position, u32 cells, float& distance_sqr) const
{
    distance_sqr = flt_max;
    u32 result;
    set_invalid_vertex(result);

    const float cell_size = header().cell_size();
    const Fvector& low = header().box().vMin;
    const int reach = int(_min(cells, u32(1) << 24));
    const int own_x = cell_along(position.x, low.x), own_z = cell_along(position.z, low.z);
    const int x0 = _max(own_x - reach, 0), x1 = _min(own_x + reach, int(m_column_length) - 1);
    const int z0 = _max(own_z - reach, 0), z1 = _min(own_z + reach, int(m_row_length) - 1);
    if (x0 > x1 || z0 > z1)
        return result;

    // The contour of a node is never nearer than its cell on the plan. The slack is above what rounding makes of it.
    const float half = cell_size * .5f + .01f;
    const auto gap_sqr = [cell_size, half](int cell, float from, float at) {
        const float gap = _abs(from + float(cell) * cell_size - at) - half;
        return gap > 0.f ? gap * gap : 0.f;
    };
    // False when no cell farther along can be nearer.
    const auto look = [&](u32 cell, int z, float gap_x) {
        if (gap_x + gap_sqr(z, low.z, position.z) > distance_sqr)
            return false;
        for (const u32 id : m_cells.vertices(cell))
        {
            if (spare(id))
                continue;
            if (const float distance = this->distance(id, position); distance < distance_sqr || (distance == distance_sqr && id < result))
            {
                distance_sqr = distance;
                result = id;
            }
        }
        return true;
    };
    // From the nearest cell of a column both ways, and from the nearest column both ways.
    const int start_x = clampr(own_x, x0, x1), start_z = clampr(own_z, z0, z1);
    const auto look_along = [&](int x) {
        const float gap_x = gap_sqr(x, low.x, position.x);
        if (gap_x > distance_sqr)
            return false;
        const u32 row = u32(x) * m_row_length, first = row + u32(z0), last = row + u32(z1);
        for (u32 cell = m_cells.next(row + u32(start_z), last); cell != m_cells.None && look(cell, int(cell - row), gap_x);)
            cell = m_cells.next(cell + 1, last);
        if (start_z > z0)
            for (u32 cell = m_cells.previous(row + u32(start_z) - 1, first); cell != m_cells.None && look(cell, int(cell - row), gap_x);)
                cell = cell > first ? m_cells.previous(cell - 1, first) : m_cells.None;
        return true;
    };
    bool right = true, left = start_x > x0;
    for (int step = 0; right || left; ++step)
    {
        right = right && start_x + step <= x1 && look_along(start_x + step);
        left = left && step < start_x - x0 && look_along(start_x - step - 1);
    }
    return result;
}

u32 CLevelGraph::VertexInternal(u32 current_node_id, const Fvector& position) const
{
    u32 id;
    if (valid_vertex_position(position))
    {
        // so, our position is inside the level graph bounding box
        if (valid_vertex_id(current_node_id) && inside(vertex(current_node_id), position) && !spare(current_node_id))
        {
            // so, our node corresponds to the position
            return (current_node_id);
        }

        // so, our node doesn't correspond to the position
        // try to search it with O(logN) time algorithm
        u32 _vertex_id = vertex_id(position);
        if (valid_vertex_id(_vertex_id))
        {
            // so, there is a node which corresponds with x and z to the position
            bool ok = true;
            if (valid_vertex_id(current_node_id))
            {
                {
                    CLevelVertex const& vertex = *this->vertex(current_node_id);
                    for (u32 i = 0; i < 4; ++i)
                    {
                        if (vertex.link(i) == _vertex_id)
                        {
                            return (_vertex_id);
                        }
                    }
                }
                {
                    CLevelVertex const& vertex = *this->vertex(_vertex_id);
                    for (u32 i = 0; i < 4; ++i)
                    {
                        if (vertex.link(i) == current_node_id)
                        {
                            return (_vertex_id);
                        }
                    }
                }

                float y0 = vertex_plane_y(current_node_id, position.x, position.z);
                float y1 = vertex_plane_y(_vertex_id, position.x, position.z);
                bool over0 = position.y > y0;
                bool over1 = position.y > y1;
                float y_dist0 = position.y - y0;
                float y_dist1 = position.y - y1;
                if (over0)
                {
                    if (over1)
                    {
                        if (y_dist1 - y_dist0 > 1.f)
                            ok = false;
                        else
                            ok = true;
                    }
                    else
                    {
                        if (y_dist0 - y_dist1 > 1.f)
                            ok = false;
                        else
                            ok = true;
                    }
                }
                else
                {
                    ok = true;
                }
            }
            if (ok)
            {
                return (_vertex_id);
            }
        }
    }

    if (!valid_vertex_id(current_node_id) || spare(current_node_id))
    {
        // so, we do not have a correct current node
        float distance_sqr;
        id = nearest_vertex(position, u32(-1), distance_sqr);
        VERIFY(valid_vertex_id(id));
        return (id);
    }

    u32 new_vertex_id = guess_vertex_id(current_node_id, position);
    if (new_vertex_id != current_node_id)
        return (new_vertex_id);

    // so, our position is outside the level graph bounding box
    // or
    // there is no node for the current position
    // try to search the nearest one iteratively
    SContour _contour;
    Fvector point;
    u32 best_vertex_id = current_node_id;
    contour(_contour, current_node_id);
    nearest(point, position, _contour);
    float best_distance_sqr = position.distance_to_sqr(point);
    const_iterator i, e;
    begin(current_node_id, i, e);
    for (; i != e; ++i)
    {
        u32 level_vertex_id = value(current_node_id, i);
        if (!valid_vertex_id(level_vertex_id))
            continue;

        contour(_contour, level_vertex_id);
        nearest(point, position, _contour);
        float distance_sqr = position.distance_to_sqr(point);
        if (best_distance_sqr > distance_sqr)
        {
            best_distance_sqr = distance_sqr;
            best_vertex_id = level_vertex_id;
        }
    }
    return (best_vertex_id);
}

u32 CLevelGraph::vertex(u32 current_node_id, const Fvector& position) const
{
    NodeTime.Begin();
    u32 result = VertexInternal(current_node_id, position);
    NodeTime.End();
    return result;
}

u32 CLevelGraph::vertex_id(const Fvector& position) const
{
    VERIFY2(valid_vertex_position(position),
        make_string("invalid position for CLevelGraph::vertex_id specified: [%f][%f][%f]", VPUSH(position)));

    // The highest floor under the position, or the lowest one when all are over it. A spare of a voxel terrain is no node
    // to whoever asks where one can stand.
    u32 best_vertex_id = u32(-1);
    float y = 0.f;
    for (const u32 new_vertex_id : cell_vertices(position))
    {
        if (spare(new_vertex_id))
            continue;
        const float _y = vertex_plane_y(new_vertex_id, position.x, position.z);
        const bool under = _y <= position.y, best_under = y <= position.y;
        if (!valid_vertex_id(best_vertex_id) || (under != best_under ? under : _abs(position.y - _y) < _abs(position.y - y)))
        {
            y = _y;
            best_vertex_id = new_vertex_id;
        }
    }
    return (best_vertex_id);
}

static const int max_guess_vertex_count = 4;

u32 CLevelGraph::guess_vertex_id(u32 const& current_vertex_id, Fvector const& position) const
{
    VERIFY(valid_vertex_id(current_vertex_id));

    CPosition vertex_position;
    if (valid_vertex_position(position))
        vertex_position = this->vertex_position(position);
    else
        vertex_position = vertex(current_vertex_id)->position();

    u32 x, z;
    unpack_xz(vertex_position, x, z);

    SContour vertex_contour;
    contour(vertex_contour, current_vertex_id);
    Fvector best_point;
    float result_distance = nearest(best_point, position, vertex_contour);
    u32 result_vertex_id = current_vertex_id;

    const int start_z = std::max(0, int(z) - max_guess_vertex_count);
    const int stop_z = std::min(int(max_z()), int(z) + max_guess_vertex_count);
    for (int i = std::max(0, int(x) - max_guess_vertex_count), n = std::min(int(max_x()), int(x) + max_guess_vertex_count); i <= n; ++i)
    {
        const u32 row = u32(i) * m_row_length, last = row + u32(stop_z);
        for (u32 cell = m_cells.next(row + u32(start_z), last); cell != m_cells.None; cell = m_cells.next(cell + 1, last))
        {
            u32 best_vertex_id = u32(-1);
            float best_distance = flt_max;
            for (const u32 vertex_id : m_cells.vertices(cell))
            {
                if (spare(vertex_id))
                    continue;
                Fvector point;
                contour(vertex_contour, vertex_id);
                float distance = nearest(point, position, vertex_contour);
                if (distance >= best_distance)
                    continue;

                best_point = point;
                best_distance = distance;
                best_vertex_id = vertex_id;
            }

            if (!valid_vertex_id(best_vertex_id))
                continue;

            if (_abs(best_point.y - position.y) >= 3.f)
                continue;

            if (result_distance <= best_distance)
                continue;

            result_distance = best_distance;
            result_vertex_id = best_vertex_id;
        }
    }

    return (result_vertex_id);
}
