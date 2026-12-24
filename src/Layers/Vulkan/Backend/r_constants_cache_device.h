#pragma once

namespace xray::render
{
// The constants of a backend, found by R_constant.
class R_constants
{
    ConstantCache m_cache;

public:
    // The table of the pass; null: a pass without constants.
    void set_table(const R_constant_table* table, u32 context_id)
    {
        m_cache.use(table ? &table->get_layout() : nullptr,
            [&](u32 i) { return &table->get_buffer(i)->Values(context_id); });
    }
    void forget() { m_cache.forget(); }
    ICF void flush(gvk::Context& context) { m_cache.flush(context); }

    // fp, non-array versions
    template <typename... Args>
    ICF void set(R_constant* C, const Args&... args)
    {
        each_stage(*C, [&](ConstantValues& values, R_constant_load& L) { CConstantBuffer::set(values, C, L, args...); });
    }

    // scalars, non-array versions
    ICF void set(R_constant* C, float x, float y, float z, float w)
    {
        Fvector4 data;
        data.set(x, y, z, w);
        set(C, data);
    }

    // fp, array versions
    template <typename... Args>
    ICF void seta(R_constant* C, u32 e, const Args&... args)
    {
        each_stage(*C, [&](ConstantValues& values, R_constant_load& L) { CConstantBuffer::seta(values, C, L, e, args...); });
    }

    // scalars, array versions
    ICF void seta(R_constant* C, u32 e, float x, float y, float z, float w)
    {
        Fvector4 data;
        data.set(x, y, z, w);
        seta(C, e, data);
    }

    // Where a stage does not read the constant, or it is shorter than DataSize, the answer is null.
    ICF void access_direct(R_constant* C, size_t DataSize, void** ppVData, void** ppGData, void** ppPData)
    {
        const auto access = [&](void** data, u32 destination, gvk::Stage stage, u32 shift, const R_constant_load& L) {
            if (!data)
                return;
            *data = nullptr;
            if (C->destination & destination)
                m_cache.change(stage, C->destination >> shift & 0xF,
                    [&](ConstantValues& values) { *data = values.access(L.index, DataSize); });
        };
        access(ppPData, RC_dest_pixel, gvk::Stage::PS, RC_dest_pixel_cb_index_shift, C->ps);
        access(ppVData, RC_dest_vertex, gvk::Stage::VS, RC_dest_vertex_cb_index_shift, C->vs);
        access(ppGData, RC_dest_geometry, gvk::Stage::GS, RC_dest_geometry_cb_index_shift, C->gs);
    }

private:
    // fn(values, L) for each stage that reads the constant.
    template <typename Fn>
    ICF void each_stage(R_constant& C, Fn&& fn)
    {
        const u32 destination = C.destination;
        const auto apply = [&](u32 bit, gvk::Stage stage, u32 shift, R_constant_load& L) {
            if (destination & bit)
                m_cache.change(stage, destination >> shift & 0xF, [&](ConstantValues& values) { fn(values, L); });
        };
        apply(RC_dest_pixel, gvk::Stage::PS, RC_dest_pixel_cb_index_shift, C.ps);
        apply(RC_dest_vertex, gvk::Stage::VS, RC_dest_vertex_cb_index_shift, C.vs);
        apply(RC_dest_geometry, gvk::Stage::GS, RC_dest_geometry_cb_index_shift, C.gs);
        apply(RC_dest_hull, gvk::Stage::HS, RC_dest_hull_cb_index_shift, C.hs);
        apply(RC_dest_domain, gvk::Stage::DS, RC_dest_domain_cb_index_shift, C.ds);
        apply(RC_dest_compute, gvk::Stage::CS, RC_dest_compute_cb_index_shift, C.cs);
    }
};
} // namespace xray::render
