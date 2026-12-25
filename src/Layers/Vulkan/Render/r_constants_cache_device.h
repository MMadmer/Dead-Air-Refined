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

    // run(C) for every constant of the table in use whose setup has to give it the value of the epoch: a buffer is filled
    // once in an epoch, whatever tables name it.
    template <typename Run>
    ICF void fill(const R_constant_table& table, ConstantRate rate, u64 epoch, Run&& run)
    {
        const R_constant_table::Setups& setups = table.get_setups(rate);
        if (m_cache.keeps_all(rate, epoch, setups.members.data()))
            return;
        for (R_constant* C : setups.constants)
        {
            bool kept = true;
            each_stage(*C, [&](ConstantValues& values, R_constant_load& L) { kept &= values.keeps(rate, epoch, L.member); });
            if (kept)
                continue;
            run(C);
            each_stage(*C, [&](ConstantValues& values, R_constant_load& L) { values.keep(rate, epoch, L.member); });
        }
    }

    // fp, non-array versions
    template <typename... Args>
    ICF void set(R_constant* C, const Args&... args)
    {
        each_stage(*C, [&](ConstantValues& values, R_constant_load& L) {
            values.overwrite(L.member);
            CConstantBuffer::set(values, C, L, args...);
        });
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
        each_stage(*C, [&](ConstantValues& values, R_constant_load& L) {
            values.overwrite(L.member);
            CConstantBuffer::seta(values, C, L, e, args...);
        });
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
                m_cache.change(stage, C->destination >> shift & 0xF, [&](ConstantValues& values) {
                    values.overwrite(L.member);
                    *data = values.access(L.index, DataSize);
                });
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
        C.each_place([&](gvk::Stage stage, u32 slot, R_constant_load& L) {
            m_cache.change(stage, slot, [&](ConstantValues& values) { fn(values, L); });
        });
    }
};
} // namespace xray::render
