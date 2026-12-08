// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The RT lane's GPU objects on either API (da_rt_device.h): native buffers and acceleration structures, their
// builds, compacting copies and compacted sizes, bindless slots and upload memory. DirectX 12: xrD3D12's native
// resources, recorded on the section's command list. Vulkan: xrVulkan's RT buffers and acceleration structures,
// recorded on the immediate context; what the passes read by address or through the bindless set is ordered by
// full barriers, as the layer cannot see it.

#include "stdafx.h"

#include "da_rt_device.h"

namespace xray::render::RENDER_NAMESPACE
{
#if defined(DA_RT_LANE)
struct DaRtSizeQuery
{
    xrvk::AccelSizeQuery* query{};
    xr_vector<xrvk::Accel*> built; // the structure of each entry, written after the barrier
    u32 count{};
};

namespace
{
ID3D11Buffer* native(const DaRtBuffer* b) { return reinterpret_cast<ID3D11Buffer*>(const_cast<DaRtBuffer*>(b)); }
xrvk::Accel* native(const DaRtAccel* a) { return reinterpret_cast<xrvk::Accel*>(const_cast<DaRtAccel*>(a)); }

void triangles_of(const DaRtTriangles* geometry, u32 count, xr_vector<xrvk::AccelTriangles>& out)
{
    out.resize(geometry ? count : 0);
    for (u32 i = 0; geometry && i < count; ++i)
    {
        const DaRtTriangles& t = geometry[i];
        xrvk::AccelTriangles& v = out[i];
        v.vertexAddress = t.vb;
        v.vertexStride = t.stride;
        v.vertexCount = t.vertex_count;
        v.indexAddress = t.ib;
        v.indexCount = t.index_count;
        v.opaque = !t.alpha;
    }
}
} // namespace

// ---- objects ----------------------------------------------------------------------------------------------

bool da_rt_sizes(const DaRtTriangles* geometry, u32 count, u32 flags, DaRtSizes& out)
{
    out = {};
    xr_vector<xrvk::AccelTriangles> meshes;
    triangles_of(geometry, count, meshes);
    xrvk::AccelSizes sizes;
    if (!xrvk::AccelBuildSizes(HW.pDevice, geometry ? meshes.data() : nullptr, count, flags, sizes))
        return false;
    out = {sizes.result, sizes.build, sizes.update};
    return true;
}

DaRtBuffer* da_rt_buffer_create(u64 size, pcstr name)
{
    ID3D11Buffer* buffer = nullptr;
    if (FAILED(xrvk::CreateRtBuffer(HW.pDevice, size, nullptr, name, &buffer)))
        return nullptr;
    return reinterpret_cast<DaRtBuffer*>(buffer);
}

DaRtAddress da_rt_address(const DaRtBuffer* buffer)
{
    if (!buffer)
        return 0;
    return xrvk::BufferAddress(native(buffer));
}

u32 da_rt_bindless_raw(DaRtBuffer* buffer, u64 size)
{
    if (!buffer)
        return da_rt_bindless_invalid;
    const u32 index = da_rt_bindless_alloc(1);
    if (index == da_rt_bindless_invalid)
        return index;
    UNUSED(size);
    xrvk::WriteBindlessBuffer(HW.pDevice, index, native(buffer));
    return index;
}

DaRtAccel* da_rt_accel_create(u64 size, bool top, pcstr name)
{
    return reinterpret_cast<DaRtAccel*>(xrvk::CreateAccel(HW.pDevice, top, size, name));
}

DaRtAddress da_rt_address(const DaRtAccel* accel)
{
    if (!accel)
        return 0;
    return xrvk::AccelAddress(native(accel));
}

ID3D11ShaderResourceView* da_rt_accel_view(DaRtAccel* accel)
{
    ID3D11ShaderResourceView* view = nullptr;
    if (!accel || FAILED(xrvk::CreateAccelView(native(accel), &view)))
        return nullptr;
    return view;
}

void da_rt_release(DaRtBuffer*& buffer)
{
    if (buffer)
    {
        // The layer keeps the memory until the GPU is done with it.
        native(buffer)->Release();
    }
    buffer = nullptr;
}

void da_rt_release(DaRtAccel*& accel)
{
    if (accel)
    {
        xrvk::ReleaseAccel(native(accel));
    }
    accel = nullptr;
}

DaRtSizeQuery* da_rt_size_query(u32 count)
{
    if (!count)
        return nullptr;
    auto* query = xr_new<DaRtSizeQuery>();
    query->count = count;
    query->query = xrvk::CreateAccelSizeQuery(HW.pDevice, count);
    query->built.assign(count, nullptr);
    if (!query->query)
        da_rt_release(query);
    return query;
}

void da_rt_release(DaRtSizeQuery*& query)
{
    if (!query)
        return;
    xrvk::ReleaseAccelSizeQuery(query->query);
    xr_delete(query);
}

bool da_rt_read_sizes(DaRtSizeQuery* query, u64* sizes, u32 count)
{
    if (!query || !sizes || count > query->count)
        return false;
    return xrvk::ReadCompactedSizes(query->query, sizes, count);
}

DaRtAddress da_rt_engine_address(ID3D11Buffer* buffer, bool* tracked)
{
    if (tracked)
        *tracked = false;
    if (!buffer)
        return 0;
    return xrvk::BufferAddress(buffer);
}

u32 da_rt_bindless_alloc(u32 count)
{
    const u32 index = xrvk::AllocateBindless(HW.pDevice, count);
    return index == xrvk::kBindlessInvalid ? da_rt_bindless_invalid : index;
}

void da_rt_bindless_texture(u32 index, ID3D11ShaderResourceView* view)
{
    xrvk::WriteBindless(HW.pDevice, index, view);
}

void da_rt_bindless_buffer(u32 index, ID3D11Buffer* buffer)
{
    xrvk::WriteBindlessBuffer(HW.pDevice, index, buffer);
}

void da_rt_bindless_free(u32 index, u32 count)
{
    if (index == da_rt_bindless_invalid || !count)
        return;
    xrvk::FreeBindless(HW.pDevice, index, count);
}

u64 da_rt_texture_generation()
{
    return xrvk::TextureWriteGeneration(HW.pDevice);
}

bool da_rt_video_memory(u64& budget, u64& usage)
{
    UINT64 b = 0, u = 0;
    const bool ok = xrvk::QueryVideoMemory(HW.pDevice, b, u);
    budget = b;
    usage = u;
    return ok;
}

void da_rt_flush_wait()
{
    ID3D11DeviceContext* context = HW.get_context(CHW::IMM_CTX_ID);
    xrvk::Flush(context, true);
}

// ---- the section's native work ------------------------------------------------------------------------------

DaRtBuffer* DaRtSection::upload_buffer(const void* data, u64 size, pcstr name)
{
    if (!m_open || !size)
        return nullptr;
    // Filled through the layer's creation uploads, which the next submission waits for.
    ID3D11Buffer* buffer = nullptr;
    if (FAILED(xrvk::CreateRtBuffer(HW.pDevice, size, data, name, &buffer)))
        return nullptr;
    return reinterpret_cast<DaRtBuffer*>(buffer);
}

DaRtUpload DaRtSection::upload(u64 size, u64 alignment)
{
    if (!m_open)
        return {};
    const xrvk::UploadSpan span = xrvk::AllocateUpload(m_context, size, alignment);
    return {span.cpu, span.address};
}

void DaRtSection::build(const DaRtBuild& b)
{
    if (!m_open || !b.dst)
        return;
    xr_vector<xrvk::AccelTriangles> meshes;
    triangles_of(b.geometry, b.count, meshes);
    xrvk::AccelBuild build;
    build.dst = native(b.dst);
    build.src = native(b.src);
    build.geometry = b.geometry ? meshes.data() : nullptr;
    build.count = b.count;
    build.instances = b.instances;
    build.flags = b.flags;
    build.update = b.update;
    build.scratch = b.scratch;
    xrvk::BuildAccel(m_context, build);
    if (b.sizes && b.size_index < b.sizes->count)
        b.sizes->built[b.size_index] = native(b.dst);
}

void DaRtSection::compact(DaRtAccel* dst, DaRtAccel* src)
{
    if (!m_open || !dst || !src)
        return;
    xrvk::CopyAccelCompact(m_context, native(dst), native(src));
}

void DaRtSection::accel_barrier(DaRtAccel* accel)
{
    if (!m_open)
        return;
    UNUSED(accel);
    xrvk::AccelBarrier(m_context);
}

void DaRtSection::scratch_barrier(DaRtBuffer* scratch)
{
    if (!m_open)
        return;
    UNUSED(scratch);
    xrvk::AccelBarrier(m_context);
}

void DaRtSection::written(DaRtBuffer* buffer)
{
    if (!m_open || !buffer)
        return;
    xrvk::AccelBarrier(m_context);
}

void DaRtSection::copy_sizes(DaRtSizeQuery* query, u32 count)
{
    if (!m_open || !query || count > query->count)
        return;
    xrvk::WriteCompactedSizes(m_context, query->query, query->built.data(), 0, count);
}

void DaRtSection::require_read(ID3D11Resource* const* resources, u32 count)
{
    if (!m_open || !resources || !count)
        return;
    xrvk::RequireRead(m_context, resources, count);
}
#endif
} // namespace xray::render::RENDER_NAMESPACE
