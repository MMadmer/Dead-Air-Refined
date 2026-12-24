// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The nodes of the level a creature goes over, as they were found last, and the node it is to come to.
#pragma once

#include "xrCommon/xr_vector.h"

class CLevelPathManager
{
    friend class CMovementManager;

    xr_vector<u32> m_path;
    u32 m_dest_vertex_id{u32(-1)};
    u32 m_intermediate_index{u32(-1)}; // the node the creature's line leads to: the last one, or where a link begins
    bool m_actuality{};
    bool m_failed{};
    u32 m_changes{}; // by these who searches knows whether the way is still the one that is wanted

public:
    void reinit() { *this = {}; }

    const xr_vector<u32>& path() const { return m_path; }
    u32 dest_vertex_id() const { return m_dest_vertex_id; }
    void set_dest_vertex(u32 vertex_id)
    {
        if (m_dest_vertex_id != vertex_id)
            make_inactual();
        m_dest_vertex_id = vertex_id;
    }

    bool actual() const { return m_actuality; }
    void make_inactual()
    {
        m_actuality = false;
        ++m_changes;
    }
    u32 changes() const { return m_changes; }
    bool failed() const { return m_failed; }
    void reset() { m_failed = false; }

    bool completed() const { return m_intermediate_index == u32(m_path.size()) - 1; }
    u32 intermediate_index() const { return m_intermediate_index; }

    // What a search came to; the nodes it had are left in `path`. `wanted`: nothing has changed since it was done.
    void adopt(xr_vector<u32>& path, bool found, bool wanted)
    {
        m_path.swap(path);
        set_found(found, wanted);
    }
    void set_found(bool found, bool wanted)
    {
        m_failed = !found;
        m_actuality = found && wanted;
        m_intermediate_index = found ? u32(m_path.size()) - 1 : u32(-1);
    }
    void set_intermediate_index(u32 index) { m_intermediate_index = index; }
};
