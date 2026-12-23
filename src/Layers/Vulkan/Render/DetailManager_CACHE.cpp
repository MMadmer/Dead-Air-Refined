#include "stdafx.h"
#include "DetailManager.h"

namespace xray::render
{
void CDetailManager::cache_Initialize()
{
    // Centroid
    cache_cx = 0;
    cache_cz = 0;

    for (u32 z = 0; z < dm_cache_line; ++z)
        for (u32 x = 0; x < dm_cache_line; ++x)
        {
            Slot* const slot = &m_slots[size_t(z) * dm_cache_line + x];
            cell(x, z) = slot;
            cache_Task(x, z, slot);
        }
    VERIFY(cache_Validate());
}

CDetailManager::Slot* CDetailManager::cache_Query(int r_x, int r_z)
{
    int gx = w2cg_X(r_x + cache_cx);
    VERIFY(gx >= 0 && gx < static_cast<int>(dm_cache_line));
    int gz = w2cg_Z(r_z + cache_cz);
    VERIFY(gz >= 0 && gz < static_cast<int>(dm_cache_line));
    return cell(gx, gz);
}

void CDetailManager::cache_Task(int gx, int gz, Slot* D)
{
    int sx = cg2w_X(gx);
    int sz = cg2w_Z(gz);
    DetailSlot& DS = QueryDB(sx, sz);

    D->empty = (DS.id0 == DetailSlot::ID_Empty) && (DS.id1 == DetailSlot::ID_Empty) &&
        (DS.id2 == DetailSlot::ID_Empty) && (DS.id3 == DetailSlot::ID_Empty);

    // Unpacking
    u32 old_type = D->type;
    D->type = stPending;
    D->sx = sx;
    D->sz = sz;

    D->vis.box.vMin.set(sx * dm_slot_size, DS.r_ybase(), sz * dm_slot_size);
    D->vis.box.vMax.set(D->vis.box.vMin.x + dm_slot_size, DS.r_ybase() + DS.r_yheight(), D->vis.box.vMin.z + dm_slot_size);
    D->vis.box.grow(EPS_L);

    for (u32 i = 0; i < dm_obj_in_slot; i++)
    {
        SlotPart& part = D->G[i];
        part.id = DS.r_id(i);
        part.items.clear();
        // The rows are those of the old place: drawn until the next refresh, they put grass of the far edge into
        // the new one.
        for (InstanceRowVec& rows : part.r_rows)
            rows.clear();
        // The mesh path's GPU copy of the old place goes too.
        ++part.gen;
        ms_Release(part);
    }
    // Refresh at the first visibility pass instead of the old place's schedule.
    D->frame = 0;
    D->drawn = 0;

    if (old_type != stPending)
    {
        VERIFY(stPending == D->type);
        cache_task.push_back(D);
    }
}

BOOL CDetailManager::cache_Validate()
{
    for (u32 z = 0; z < dm_cache_line; z++)
    {
        for (u32 x = 0; x < dm_cache_line; x++)
        {
            int w_x = cg2w_X(x);
            int w_z = cg2w_Z(z);
            Slot* D = cell(x, z);

            if (D->sx != w_x)
                return FALSE;
            if (D->sz != w_z)
                return FALSE;
        }
    }
    return TRUE;
}

void CDetailManager::cache_Update(int v_x, int v_z, Fvector& view)
{
    bool bNeedMegaUpdate = (cache_cx != v_x) || (cache_cz != v_z);
    // ***** Cache shift
    while (cache_cx != v_x)
    {
        if (v_x > cache_cx)
        {
            // shift matrix to left
            cache_cx++;
            for (u32 z = 0; z < dm_cache_line; z++)
            {
                Slot* S = cell(0, z);
                for (u32 x = 1; x < dm_cache_line; x++)
                    cell(x - 1, z) = cell(x, z);
                cell(dm_cache_line - 1, z) = S;
                cache_Task(dm_cache_line - 1, z, S);
            }
        }
        else
        {
            // shift matrix to right
            cache_cx--;
            for (u32 z = 0; z < dm_cache_line; z++)
            {
                Slot* S = cell(dm_cache_line - 1, z);
                for (u32 x = dm_cache_line - 1; x > 0; x--)
                    cell(x, z) = cell(x - 1, z);
                cell(0, z) = S;
                cache_Task(0, z, S);
            }
        }
    }
    while (cache_cz != v_z)
    {
        if (v_z > cache_cz)
        {
            // shift matrix down a bit
            cache_cz++;
            for (u32 x = 0; x < dm_cache_line; x++)
            {
                Slot* S = cell(x, dm_cache_line - 1);
                for (u32 z = dm_cache_line - 1; z > 0; z--)
                    cell(x, z) = cell(x, z - 1);
                cell(x, 0) = S;
                cache_Task(x, 0, S);
            }
        }
        else
        {
            // shift matrix up
            cache_cz--;
            for (u32 x = 0; x < dm_cache_line; x++)
            {
                Slot* S = cell(x, 0);
                for (u32 z = 1; z < dm_cache_line; z++)
                    cell(x, z - 1) = cell(x, z);
                cell(x, dm_cache_line - 1) = S;
                cache_Task(x, dm_cache_line - 1, S);
            }
        }
    }

    if (m_dug.is_valid())
        for (u32 z = 0; z < dm_cache_line; ++z)
            for (u32 x = 0; x < dm_cache_line; ++x)
            {
                Slot* slot = cell(x, z);
                const Fbox& box = slot->vis.box;
                if (slot->type == stReady && box.vMin.x <= m_dug.vMax.x && box.vMax.x >= m_dug.vMin.x &&
                    box.vMin.z <= m_dug.vMax.z && box.vMax.z >= m_dug.vMin.z)
                    cache_Task(int(x), int(z), slot);
            }

    // Task performer
    if (cache_task.size() == dm_cache_size) // full unpack, first time
    {
        while (!cache_task.empty())
        {
            // Decompress and remove task
            const u32 bestId = u32(cache_task.size()) - 1;
            cache_Decompress(cache_task[bestId]);
            cache_task.pop_back();
        }
    }
    else
    {
        const u32 invalidIndex = u32(-1);
        u32 bestIndexes[dm_max_decompress];
        std::fill_n(bestIndexes, dm_max_decompress, invalidIndex);

        float bestDistances[dm_max_decompress];
        std::fill_n(bestDistances, dm_max_decompress, flt_max);

        auto bestDistancesBegin = std::begin(bestDistances);
        auto bestDistancesEnd = std::end(bestDistances);
        ptrdiff_t maxIdx = 0;

        for (u32 i = 0, size = u32(cache_task.size()); i < size; ++i)
        {
            // Gain access to data
            Slot* S = cache_task[i];
            VERIFY(stPending == S->type);

            // Estimate
            Fvector C;
            S->vis.box.getcenter(C);
            float D = view.distance_to_sqr(C);

            // Select
            if (D < bestDistances[maxIdx])
            {
                bestDistances[maxIdx] = D;
                bestIndexes[maxIdx] = i;

                const auto maxIt = std::max_element(bestDistancesBegin, bestDistancesEnd);
                maxIdx = std::distance(bestDistancesBegin, maxIt);
            }
        }

        // Descending indexes keep swap-removal from moving an unprocessed selection.
        std::sort(bestIndexes, bestIndexes + dm_max_decompress);

        for (int i = dm_max_decompress - 1; i >= 0; --i)
        {
            const u32 bestId = bestIndexes[i];

            if (bestId != invalidIndex)
            {
                // Decompress and remove task
                cache_Decompress(cache_task[bestId]);
                cache_task[bestId] = cache_task.back();
                cache_task.pop_back();
            }
        }
    }

    if (bNeedMegaUpdate)
    {
        const u32 across = dm_cache1_line;
        for (u32 group = 0; group < across * across; ++group)
        {
            SlotGroup& cells = m_groups[group];
            cells.empty = true;
            cells.vis.clear();
            for (u32 i = 0; i < dm_cache1_count * dm_cache1_count; ++i)
            {
                const Slot& slot = *cell(group % across * dm_cache1_count + i % dm_cache1_count,
                    group / across * dm_cache1_count + i / dm_cache1_count);
                cells.vis.box.merge(slot.vis.box);
                cells.empty &= slot.empty;
            }
            cells.vis.box.getsphere(cells.vis.sphere.P, cells.vis.sphere.R);
        }
    }
}

DetailSlot& CDetailManager::QueryDB(int sx, int sz)
{
    int db_x = sx + dtH.x_offs();
    int db_z = sz + dtH.z_offs();
    if ((db_x >= 0) && (db_x < int(dtH.x_size())) && (db_z >= 0) && (db_z < int(dtH.z_size())))
    {
        u32 linear_id = db_z * dtH.x_size() + db_x;
        return dtSlots[linear_id];
    }
    else
    {
        // Empty slot
        DS_empty.w_id(0, DetailSlot::ID_Empty);
        DS_empty.w_id(1, DetailSlot::ID_Empty);
        DS_empty.w_id(2, DetailSlot::ID_Empty);
        DS_empty.w_id(3, DetailSlot::ID_Empty);
        return DS_empty;
    }
}
} // namespace xray::render
