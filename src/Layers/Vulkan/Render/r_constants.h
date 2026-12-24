#pragma once

#include "xrCore/xr_resource.h"

#include "Layers/Vulkan/Backend/ConstantBuffer.h"
#include "Layers/Vulkan/Backend/ConstantNames.h"

namespace gvk::shader
{
struct ConstantBuffer;
struct Reflection;
}

namespace xray::render
{
class CBackend;
class R_constant_setup;

enum
{
    RC_float = 0,
    RC_int = 1,
    RC_bool = 2,
    RC_sampler = 99, // a sampler state
    RC_dx11texture = 100, // a texture, a resource apart from its sampler
    RC_dx11UAV = 101
};
enum
{
    RC_1x1 = 0, // vector1, or scalar
    RC_1x4, // vector4
    RC_1x3, // vector3
    RC_1x2, // vector2
    RC_2x4, // 4x2 matrix, transpose
    RC_3x4, // 4x3 matrix, transpose
    RC_4x4, // 4x4 matrix, transpose
    RC_1x4a, // array: vector4
    RC_3x4a, // array: 4x3 matrix, transpose
    RC_4x4a // array: 4x4 matrix, transpose
};
enum
{
    //  Don't change this since some code relies on magic numbers
    RC_dest_pixel = (1 << 0),
    RC_dest_vertex = (1 << 1),
    RC_dest_sampler = (1 << 2), //  either sampler or texture
    RC_dest_geometry = (1 << 3),
    RC_dest_hull = (1 << 4),
    RC_dest_domain = (1 << 5),
    RC_dest_compute = (1 << 6),
    RC_dest_all = (1 << 7), // OpenGL only
    RC_dest_compute_cb_index_mask = 0xF0000000, // Buffer index == 0..14
    RC_dest_compute_cb_index_shift = 28,
    RC_dest_domain_cb_index_mask = 0x0F000000, // Buffer index == 0..14
    RC_dest_domain_cb_index_shift = 24,
    RC_dest_hull_cb_index_mask = 0x00F00000, // Buffer index == 0..14
    RC_dest_hull_cb_index_shift = 20,
    RC_dest_pixel_cb_index_mask = 0x000F0000, // Buffer index == 0..14
    RC_dest_pixel_cb_index_shift = 16,
    RC_dest_vertex_cb_index_mask = 0x0000F000, // Buffer index == 0..14
    RC_dest_vertex_cb_index_shift = 12,
    RC_dest_geometry_cb_index_mask = 0x00000F00, // Buffer index == 0..14
    RC_dest_geometry_cb_index_shift = 8,
};

struct R_constant_load
{
    u16 index; // linear index (pixel)
    u16 cls; // element class

    R_constant_load() : index(u16(-1)), cls(u16(-1)) {};

    BOOL equal(R_constant_load& C)
    {
        return (index == C.index) && (cls == C.cls);
    }
};

struct R_constant : public xr_resource
{
    shared_str name; // HLSL-name
    ConstantName key; // the same as a number
    u16 type; // float=0/integer=1/boolean=2
    u32 destination; // pixel/vertex/(or both)/sampler

    R_constant_load ps;
    R_constant_load vs;
    R_constant_load gs;
    R_constant_load hs;
    R_constant_load ds;
    R_constant_load cs;

    R_constant_load samp;
    R_constant_setup* handler;

    explicit R_constant(const shared_str& _name)
        : name(_name), key(ConstantName::of(_name.c_str())), type(u16(-1)), destination(0), handler(nullptr){};

    R_constant_load& get_load(u32 destination)
    {
        static R_constant_load fake;
        switch (destination & 0xFF)
        {
        case RC_dest_vertex: return vs;
        case RC_dest_pixel: return ps;
        case RC_dest_sampler: return samp;
        case RC_dest_geometry: return gs;
        case RC_dest_hull: return hs;
        case RC_dest_domain: return ds;
        case RC_dest_compute: return cs;
        default: FATAL("invalid enumeration for shader");
        }
        return fake;
    }

    BOOL equal(R_constant& C)
    {
        return !xr_strcmp(name, C.name)
            && type == C.type
            && destination == C.destination
            && ps.equal(C.ps)
            && vs.equal(C.vs)
            && gs.equal(C.gs)
            && hs.equal(C.hs)
            && ds.equal(C.ds)
            && cs.equal(C.cs)
            && samp.equal(C.samp)
            && handler == C.handler;
    }
};
using ref_constant = resptr_core<R_constant, resptr_base<R_constant>>;

// Automatic constant setup
class XR_NOVTABLE R_constant_setup
{
public:
    R_constant_setup() = default;
    virtual void setup(CBackend& cmd_list, R_constant* C) = 0;
    virtual ~R_constant_setup() = default;
};

class R_constant_table : public xr_resource_flagged
{
public:
    using c_table = xr_vector<ref_constant>;
    c_table table;

    struct cb_table_record
    {
        ConstantLayout::Slot at;
        ref_cbuffer buffer;
    };
    xr_vector<cb_table_record> m_CBTable;

private:
    ConstantNames m_names;
    R_constant* m_base_constant{};
    xr_vector<R_constant*> m_handlers;

    void fatal(LPCSTR s);
    void refresh_cached_lookups();

    ConstantLayout m_layout;
    xr_vector<CConstantBuffer*> m_buffers; // in the order of the layout's

    void rebuildConstantBufferBindings();
    BOOL parseConstants(const gvk::shader::ConstantBuffer& buffer, u32 destination);
    BOOL parseResources(const gvk::shader::Reflection& reflection, u32 destination);

public:
    // Another one for every table of the resource manager: an address can come back with another table.
    u32 id{};

    R_constant_table() = default;
    ~R_constant_table();

    // Two answers set_Constants used to work out from scratch on every constant-table
    // switch, which is the hottest state change the backend has: "s_base" by name (a
    // string search through the table) and which constants carry a setup handler (a walk
    // of the whole table, one refcounted handle per entry, to read a field that is almost
    // always null). Both depend only on the table.
    R_constant* get_base_constant() const { return m_base_constant; }
    const xr_vector<R_constant*>& get_handlers() const { return m_handlers; }

    // Rebuilt wherever the table changes: clear(), parse(), merge() and r_Constant() are
    // all of them, and all of them run while shaders load. Filling these on first use
    // instead would fill them from several render tasks at once - the sun cascades run
    // set_Constants on task workers against one shared table.
    void refresh_handlers();

    void clear();
    // The reflection of a container v2 (gvk_shader.h).
    BOOL parse(const gvk::shader::Reflection& reflection, u32 destination);
    void merge(R_constant_table* C);
    const ConstantLayout& get_layout() const { return m_layout; }
    CConstantBuffer* get_buffer(u32 i) const { return m_buffers[i]; }
    // By its text, while shaders load.
    ref_constant get(pcstr name, u16 type = u16(-1)) const;
    // By its name, while a frame is drawn. Null: the shaders of the pass do not read it.
    ICF R_constant* find(ConstantName name) const
    {
        const u32 i = m_names.find(name, [&](u32 at) { return table[at]->key; });
        return i == ConstantNames::kNone ? nullptr : table[i]._get();
    }

    BOOL equal(R_constant_table& C);
    BOOL equal(R_constant_table* C) { return equal(*C); }
    BOOL empty() { return 0 == table.size(); }
private:
};
using ref_ctable = resptr_core<R_constant_table, resptr_base<R_constant_table>>;
} // namespace xray::render

#include "../Backend/ConstantBuffer_impl.h"
