// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#pragma hdrstop

#include "ParticleEffect.h"
#include "da_snow_gpu.h"

#include "xrCore/Threading/ParallelFor.hpp"

#include <bit>

namespace xray::render
{
struct ParticleQuads::Gpu
{
    static constexpr u32 sprite_bytes = 4 * sizeof(FVF::LIT_FLIP);
    static constexpr u32 sprites_in_group = 64; // [numthreads] of da_particle_quads.cs

    da_snow_gpu::Compute pass;
    da_snow_gpu::Buffer effects, records;
    gvk::Buffer* vertices{};
    gvk::UnorderedAccessView* vertices_uav{};
    u32 capacity{}; // of `vertices`, sprites
    ref_geom geometry;

    ~Gpu()
    {
        drop_vertices();
        effects.destroy();
        records.destroy();
        pass.destroy();
    }

    void drop_vertices()
    {
        geometry.destroy();
        da_snow_gpu::release(vertices_uav);
        da_snow_gpu::release(vertices);
        capacity = 0;
    }

    bool reserve(u32 effect_count, u32 sprites)
    {
        if (sprites > capacity)
        {
            drop_vertices();
            const u32 grown = std::bit_ceil(std::max(sprites, 4096u));
            gvk::BufferDesc desc{};
            desc.ByteWidth = grown * sprite_bytes;
            desc.Usage = gvk::USAGE_DEFAULT;
            desc.BindFlags = gvk::BIND_UNORDERED_ACCESS | gvk::BIND_VERTEX_BUFFER;
            desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
            gvk::UnorderedAccessViewDesc view{};
            view.Format = gvk::FORMAT_R32_TYPELESS;
            view.ViewDimension = gvk::UAV_DIMENSION_BUFFER;
            view.Buffer.Flags = gvk::BUFFER_UAV_FLAG_RAW;
            view.Buffer.NumElements = desc.ByteWidth / 4;
            if (FAILED(HW.pDevice->CreateBuffer(&desc, nullptr, &vertices)) || !vertices ||
                FAILED(HW.pDevice->CreateUnorderedAccessView(vertices, &view, &vertices_uav)))
            {
                drop_vertices();
                return false;
            }
            geometry.create(FVF::F_LIT_FLIP, vertices, RImplementation.QuadIB);
            capacity = grown;
        }
        const auto room = [](da_snow_gpu::Buffer& buffer, u32 count, u32 stride) {
            return count <= buffer.capacity || buffer.reserve(std::bit_ceil(count), stride, false);
        };
        if (room(effects, effect_count, sizeof(ParticleQuadEffect)) && room(records, sprites, sizeof(ParticleQuadRecord)))
            return true;
        drop_vertices();
        return false;
    }
};

void ParticleQuads::Create()
{
    m_gpu = xr_new<Gpu>();
    if (!m_gpu->pass.create("da_particle_quads", {}))
    {
        Msg("! Particles are not drawn: the shader da_particle_quads.cs is missing or does not compile");
        Destroy();
    }
}

void ParticleQuads::Destroy() { xr_delete(m_gpu); }

SGeometry* ParticleQuads::Geometry() const { return m_gpu ? m_gpu->geometry._get() : nullptr; }

void ParticleQuads::Add(PS::CParticleEffect& effect)
{
    ScopeLock lock{&m_lock};
    m_waiting.push_back(&effect);
}

void ParticleQuads::Write()
{
    ++m_stage;
    m_uploaded = false;
    m_effect_count = u32(m_waiting.size());
    m_count = 0;
    for (PS::CParticleEffect* effect : m_waiting)
        m_count += effect->PlaceQuads(m_stage, m_count);
    // The buffers grow here: the drawing threads only read them.
    if (!m_gpu || !m_count || !m_gpu->reserve(m_effect_count, m_count))
        m_count = 0;
    else
    {
        if (m_effects.size() < m_effect_count)
            m_effects.resize(m_effect_count);
        if (m_records.size() < m_count)
            m_records.resize(m_count);
        xr_parallel_for(TaskRange<u32>(0, m_effect_count, 8), [this](const TaskRange<u32>& range) {
            const Prof::Zone zone("particles: quads");
            for (u32 i = range.begin(); i != range.end(); ++i)
                m_waiting[i]->WriteQuads(i, m_effects[i], m_records);
        });
    }
    m_waiting.clear();
}

void ParticleQuads::Expand(CBackend& cmd_list)
{
    if (!m_count)
        return;
    Gpu& gpu = *m_gpu;
    if (!m_uploaded)
    {
        gpu.effects.upload(cmd_list, m_effects.data(), m_effect_count);
        gpu.records.upload(cmd_list, m_records.data(), m_count);
        m_uploaded = true;
    }
    da_snow_gpu::dispatch(cmd_list, gpu.pass, (m_count + Gpu::sprites_in_group - 1) / Gpu::sprites_in_group, 1, 1,
        {{0, gpu.effects.srv}, {1, gpu.records.srv}}, {gpu.vertices_uav}, [&] {
            const Fvector &top = Device.vCameraTop, &right = Device.vCameraRight, &way = Device.vCameraDirection;
            cmd_list.set_c("da_particle_camera_top", top.x, top.y, top.z, float(m_count));
            cmd_list.set_c("da_particle_camera_right", right.x, right.y, right.z, 0.f);
            cmd_list.set_c("da_particle_camera_way", way.x, way.y, way.z, 0.f);
        });
}
} // namespace xray::render
