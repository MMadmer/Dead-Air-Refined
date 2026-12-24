#include "stdafx.h"

#include "r_constants.h"
#include "ResourceManager.h"

//.#include "xrCore/xrPool.h"

namespace xray::render
{
// pool
//.static	poolSS<R_constant,512>			g_constant_allocator;

R_constant_table::~R_constant_table()
{
    RImplementation.Resources->_DeleteConstantTable(this);
}

void R_constant_table::fatal(LPCSTR S)
{
    FATAL(S);
}

ref_constant R_constant_table::get(pcstr S, u16 type /*= u16(-1)*/) const
{
    // assumption - sorted by name
    c_table::const_iterator it;
    if (type == u16(-1))
    {
        it = std::lower_bound(table.cbegin(), table.cend(), S, [](const ref_constant& C, cpcstr S)
        {
            return xr_strcmp(C->name.c_str(), S) < 0;
        });
    }
    else
    {
        it = std::find_if(table.cbegin(), table.cend(), [&](const ref_constant& constant)
        {
            return 0 == xr_strcmp(constant->name.c_str(), S) && constant->type == type;
        });
    }

    if (it == table.cend() || (0 != xr_strcmp((*it)->name.c_str(), S)))
        return nullptr;
    return *it;
}

void R_constant_table::merge(R_constant_table* T)
{
    if (!T)
        return;

    // Real merge
    xr_vector<ref_constant> table_tmp;
    table_tmp.reserve(table.size());
    for (u32 it = 0; it < T->table.size(); it++)
    {
        ref_constant src = T->table[it];
        ref_constant C = get(src->name.c_str());
        if (!C)
        {
            C = xr_new<R_constant>(src->name); //.g_constant_allocator.create();
            C->destination = src->destination;
            C->type = src->type;
            C->ps = src->ps;
            C->vs = src->vs;
            C->gs = src->gs;
            C->hs = src->hs;
            C->ds = src->ds;
            C->cs = src->cs;
            C->samp = src->samp;
            C->handler = src->handler;
            table_tmp.push_back(C);
        }
        else
        {
            C->destination |= src->destination;
            VERIFY(C->type == src->type);
            C->get_load(src->destination) = src->get_load(src->destination);
        }
    }

    if (!table_tmp.empty())
    {
        // Append
        std::move(table_tmp.begin(), table_tmp.end(), std::back_inserter(table));

        // Sort
        std::sort(table.begin(), table.end(), [](const ref_constant& C1, const ref_constant& C2)
        {
            return xr_strcmp(C1->name, C2->name) < 0;
        });
    }

    //	TODO: Implement merge with validity check
    m_CBTable.insert(m_CBTable.end(), T->m_CBTable.begin(), T->m_CBTable.end());
    rebuildConstantBufferBindings();
    refresh_cached_lookups();
}

void R_constant_table::clear()
{
    //.
    for (u32 it = 0; it < table.size(); it++)
        table[it] = nullptr; //.g_constant_allocator.destroy(table[it]);
    table.clear();
    refresh_cached_lookups();
    m_CBTable.clear();
    rebuildConstantBufferBindings();
}

void R_constant_table::collect_setups()
{
    u32 first[ConstantLayout::kBuffers + 1]{};
    for (size_t i = 0; i < m_buffers.size(); ++i)
        first[i + 1] = first[i] + ConstantValues::member_words(m_buffers[i]->Members());
    for (Setups& setups : m_setups)
    {
        setups.constants.clear();
        setups.members.assign(first[m_buffers.size()], 0);
    }

    for (const ref_constant& C : table)
    {
        if (!C->handler)
            continue;
        Setups& setups = m_setups[u32(C->handler->rate)];
        setups.constants.push_back(C._get());
        C->each_place([&](gvk::Stage stage, u32 slot, const R_constant_load& L) {
            const u8 buffer = m_layout.index[u32(stage)][slot];
            if (buffer != ConstantLayout::kNone)
                setups.members[first[buffer] + L.member / 64] |= u64(1) << L.member % 64;
        });
    }
}

void R_constant_table::refresh_cached_lookups()
{
    m_names.build(u32(table.size()), [&](u32 i) { return table[i]->key; }, [&](u32 kept, u32 other) {
        if (xr_strcmp(table[kept]->name, table[other]->name))
            fatal(make_string("two constants with one number: '%s', '%s'", table[kept]->name.c_str(),
                table[other]->name.c_str()).c_str());
    });
    m_base_constant = find("s_base");
}

void R_constant_table::rebuildConstantBufferBindings()
{
    CConstantBuffer* bound[ConstantLayout::kStages][ConstantLayout::kSlots]{};
    for (const cb_table_record& record : m_CBTable)
    {
        VERIFY(record.at.slot < ConstantLayout::kSlots);
        bound[u32(record.at.stage)][record.at.slot] = record.buffer._get();
    }
    m_buffers = m_layout.build(bound);
    R_ASSERT2(m_buffers.size() < ConstantLayout::kBuffers, "too many constant buffers in one pass");
}

BOOL R_constant_table::equal(R_constant_table& C)
{
    if (table.size() != C.table.size())
        return FALSE;
    const size_t size = table.size();
    for (size_t it = 0; it < size; it++)
    {
        if (!table[it]->equal(*C.table[it]))
            return FALSE;
    }

    // Buffers of one name and layout are one object: constants of the same names and places may lie in others.
    return m_buffers == C.m_buffers && 0 == memcmp(m_layout.index, C.m_layout.index, sizeof(m_layout.index));
}
} // namespace xray::render
