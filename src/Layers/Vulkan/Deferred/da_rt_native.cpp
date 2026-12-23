// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The RT lane's GPU objects (da_rt_device.h): native buffers and acceleration structures, their builds,
// compacting copies and compacted sizes, bindless slots and upload memory - xrVulkan's RT buffers and
// acceleration structures, recorded on the immediate context; what the passes read by address or through the bindless set is ordered by
// full barriers, as the layer cannot see it.

#include "stdafx.h"

#include "da_rt_device.h"

namespace xray::render
{
struct DaRtSizeQuery
{
    gvk::AccelSizeQuery* query{};
    xr_vector<gvk::Accel*> built; // the structure of each entry, written after the barrier
    u32 count{};
};

namespace
{
gvk::Buffer* native(const DaRtBuffer* b) { return reinterpret_cast<gvk::Buffer*>(const_cast<DaRtBuffer*>(b)); }
gvk::Accel* native(const DaRtAccel* a) { return reinterpret_cast<gvk::Accel*>(const_cast<DaRtAccel*>(a)); }

void triangles_of(const DaRtTriangles* geometry, u32 count, xr_vector<gvk::AccelTriangles>& out)
{
    out.resize(geometry ? count : 0);
    for (u32 i = 0; geometry && i < count; ++i)
    {
        const DaRtTriangles& t = geometry[i];
        gvk::AccelTriangles& v = out[i];
        v.vertexAddress = t.vb;
        v.vertexStride = t.stride;
        v.vertexCount = t.vertex_count;
        v.indexAddress = t.ib;
        v.indexCount = t.index_count;
        v.opaque = !t.alpha;
        v.snorm16 = t.snorm16;
    }
}
} // namespace

// ---- objects ----------------------------------------------------------------------------------------------

bool da_rt_sizes(const DaRtTriangles* geometry, u32 count, u32 flags, DaRtSizes& out)
{
    out = {};
    xr_vector<gvk::AccelTriangles> meshes;
    triangles_of(geometry, count, meshes);
    gvk::AccelSizes sizes;
    if (!gvk::AccelBuildSizes(HW.pDevice, geometry ? meshes.data() : nullptr, count, flags, sizes))
        return false;
    out = {sizes.result, sizes.build, sizes.update};
    return true;
}

DaRtBuffer* da_rt_buffer_create(u64 size, pcstr name)
{
    gvk::Buffer* buffer = nullptr;
    if (FAILED(gvk::CreateRtBuffer(HW.pDevice, size, nullptr, name, &buffer)))
        return nullptr;
    return reinterpret_cast<DaRtBuffer*>(buffer);
}

DaRtBuffer* da_rt_buffer_create(u64 size, gvk::UnorderedAccessView*& view)
{
    view = nullptr;
    gvk::BufferDesc desc{};
    desc.ByteWidth = UINT(size);
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_UNORDERED_ACCESS;
    desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    gvk::Buffer* buffer = nullptr;
    if (FAILED(HW.pDevice->CreateBuffer(&desc, nullptr, &buffer)))
        return nullptr;
    gvk::UnorderedAccessViewDesc vd{};
    vd.Format = gvk::FORMAT_R32_TYPELESS;
    vd.ViewDimension = gvk::UAV_DIMENSION_BUFFER;
    vd.Buffer.NumElements = UINT(size / 4);
    vd.Buffer.Flags = gvk::BUFFER_UAV_FLAG_RAW;
    if (FAILED(HW.pDevice->CreateUnorderedAccessView(buffer, &vd, &view)))
        _RELEASE(buffer);
    return reinterpret_cast<DaRtBuffer*>(buffer);
}

DaRtAddress da_rt_address(const DaRtBuffer* buffer)
{
    if (!buffer)
        return 0;
    return gvk::BufferAddress(native(buffer));
}

u32 da_rt_bindless_raw(DaRtBuffer* buffer, u64 size)
{
    if (!buffer)
        return da_rt_bindless_invalid;
    const u32 index = da_rt_bindless_alloc(1);
    if (index == da_rt_bindless_invalid)
        return index;
    UNUSED(size);
    gvk::WriteBindlessBuffer(HW.pDevice, index, native(buffer));
    return index;
}

DaRtAccel* da_rt_accel_create(u64 size, bool top, pcstr name)
{
    return reinterpret_cast<DaRtAccel*>(gvk::CreateAccel(HW.pDevice, top, size, name));
}

DaRtAddress da_rt_address(const DaRtAccel* accel)
{
    if (!accel)
        return 0;
    return gvk::AccelAddress(native(accel));
}

gvk::ShaderResourceView* da_rt_accel_view(DaRtAccel* accel)
{
    gvk::ShaderResourceView* view = nullptr;
    if (!accel || FAILED(gvk::CreateAccelView(native(accel), &view)))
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
        gvk::ReleaseAccel(native(accel));
    }
    accel = nullptr;
}

DaRtSizeQuery* da_rt_size_query(u32 count)
{
    if (!count)
        return nullptr;
    auto* query = xr_new<DaRtSizeQuery>();
    query->count = count;
    query->query = gvk::CreateAccelSizeQuery(HW.pDevice, count);
    query->built.assign(count, nullptr);
    if (!query->query)
        da_rt_release(query);
    return query;
}

void da_rt_release(DaRtSizeQuery*& query)
{
    if (!query)
        return;
    gvk::ReleaseAccelSizeQuery(query->query);
    xr_delete(query);
}

bool da_rt_read_sizes(DaRtSizeQuery* query, u64* sizes, u32 count)
{
    if (!query || !sizes || count > query->count)
        return false;
    return gvk::ReadCompactedSizes(query->query, sizes, count);
}

DaRtAddress da_rt_engine_address(gvk::Buffer* buffer, bool* tracked)
{
    if (tracked)
        *tracked = false;
    if (!buffer)
        return 0;
    return gvk::BufferAddress(buffer);
}

u32 da_rt_bindless_alloc(u32 count)
{
    const u32 index = gvk::AllocateBindless(HW.pDevice, count);
    return index == gvk::kBindlessInvalid ? da_rt_bindless_invalid : index;
}

void da_rt_bindless_texture(u32 index, gvk::ShaderResourceView* view)
{
    gvk::WriteBindless(HW.pDevice, index, view);
}

void da_rt_bindless_buffer(u32 index, gvk::Buffer* buffer)
{
    gvk::WriteBindlessBuffer(HW.pDevice, index, buffer);
}

void da_rt_bindless_free(u32 index, u32 count)
{
    if (index == da_rt_bindless_invalid || !count)
        return;
    gvk::FreeBindless(HW.pDevice, index, count);
}

u64 da_rt_texture_generation()
{
    return gvk::TextureWriteGeneration(HW.pDevice);
}

bool da_rt_video_memory(u64& budget, u64& usage)
{
    UINT64 b = 0, u = 0;
    const bool ok = gvk::QueryVideoMemory(HW.pDevice, b, u);
    budget = b;
    usage = u;
    return ok;
}

void da_rt_flush_wait()
{
    gvk::Context* context = HW.get_context(CHW::IMM_CTX_ID);
    gvk::Flush(context, true);
}

// ---- the section's native work ------------------------------------------------------------------------------

DaRtBuffer* DaRtSection::upload_buffer(const void* data, u64 size, pcstr name)
{
    if (!m_open || !size)
        return nullptr;
    // Filled through the layer's creation uploads, which the next submission waits for.
    gvk::Buffer* buffer = nullptr;
    if (FAILED(gvk::CreateRtBuffer(HW.pDevice, size, data, name, &buffer)))
        return nullptr;
    return reinterpret_cast<DaRtBuffer*>(buffer);
}

DaRtUpload DaRtSection::upload(u64 size, u64 alignment)
{
    if (!m_open)
        return {};
    const gvk::UploadSpan span = gvk::AllocateUpload(m_context, size, alignment);
    return {span.cpu, span.address};
}

void DaRtSection::build(const DaRtBuild& b)
{
    if (!m_open || !b.dst)
        return;
    xr_vector<gvk::AccelTriangles> meshes;
    triangles_of(b.geometry, b.count, meshes);
    gvk::AccelBuild build;
    build.dst = native(b.dst);
    build.src = native(b.src);
    build.geometry = b.geometry ? meshes.data() : nullptr;
    build.count = b.count;
    build.instances = b.instances;
    build.flags = b.flags;
    build.update = b.update;
    build.scratch = b.scratch;
    gvk::BuildAccel(m_context, build);
    if (b.sizes && b.size_index < b.sizes->count)
        b.sizes->built[b.size_index] = native(b.dst);
}

void DaRtSection::build(const DaRtBuild* builds, u32 count)
{
    if (!m_open || !count)
        return;
    xr_vector<xr_vector<gvk::AccelTriangles>> meshes(count);
    xr_vector<gvk::AccelBuild> natives(count);
    for (u32 i = 0; i < count; ++i)
    {
        const DaRtBuild& b = builds[i];
        triangles_of(b.geometry, b.count, meshes[i]);
        gvk::AccelBuild& build = natives[i];
        build.dst = native(b.dst);
        build.src = native(b.src);
        build.geometry = b.geometry ? meshes[i].data() : nullptr;
        build.count = b.count;
        build.instances = b.instances;
        build.flags = b.flags;
        build.update = b.update;
        build.scratch = b.scratch;
    }
    gvk::BuildAccels(m_context, natives.data(), count);
    for (u32 i = 0; i < count; ++i)
    {
        const DaRtBuild& b = builds[i];
        if (b.sizes && b.size_index < b.sizes->count)
            b.sizes->built[b.size_index] = native(b.dst);
    }
}

void DaRtSection::compact(DaRtAccel* dst, DaRtAccel* src)
{
    if (!m_open || !dst || !src)
        return;
    gvk::CopyAccelCompact(m_context, native(dst), native(src));
}

void DaRtSection::accel_barrier(DaRtAccel* accel)
{
    if (!m_open)
        return;
    UNUSED(accel);
    gvk::AccelBarrier(m_context);
}

void DaRtSection::scratch_barrier(DaRtBuffer* scratch)
{
    if (!m_open)
        return;
    UNUSED(scratch);
    gvk::AccelBarrier(m_context);
}

void DaRtSection::written(DaRtBuffer* buffer)
{
    if (!m_open || !buffer)
        return;
    gvk::AccelBarrier(m_context);
}

void DaRtSection::copy_sizes(DaRtSizeQuery* query, u32 count)
{
    if (!m_open || !query || count > query->count)
        return;
    gvk::WriteCompactedSizes(m_context, query->query, query->built.data(), 0, count);
}

void DaRtSection::require_read(gvk::Resource* const* resources, u32 count)
{
    if (!m_open || !resources || !count)
        return;
    gvk::RequireRead(m_context, resources, count);
}
} // namespace xray::render
