// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "LampVisibility.h"

#include "da_hzb.h"
#include "da_snow_gpu.h"
#include "light.h"

namespace xray::render
{
struct LampVisibility::Gpu
{
    da_snow_gpu::Compute pass;
    da_snow_gpu::Buffer lamps;
    gvk::Buffer* seen{};
    gvk::UnorderedAccessView* seen_uav{};
    gvk::Buffer* answers[Flights]{};

    bool make()
    {
        gvk::BufferDesc desc{};
        desc.ByteWidth = Capacity * sizeof(u32);
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = gvk::BIND_UNORDERED_ACCESS;
        desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        gvk::UnorderedAccessViewDesc view{};
        view.Format = gvk::FORMAT_R32_TYPELESS;
        view.ViewDimension = gvk::UAV_DIMENSION_BUFFER;
        view.Buffer.NumElements = Capacity;
        view.Buffer.Flags = gvk::BUFFER_UAV_FLAG_RAW;
        if (!pass.create("da_lamp_seen", { { "s_depth_copy", r2_RT_depth_copy } }) ||
            !lamps.reserve(Capacity, sizeof(Record), false) || FAILED(HW.pDevice->CreateBuffer(&desc, nullptr, &seen)) ||
            FAILED(HW.pDevice->CreateUnorderedAccessView(seen, &view, &seen_uav)))
            return false;
        desc.Usage = gvk::USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = gvk::CPU_ACCESS_READ;
        desc.MiscFlags = 0;
        return std::ranges::all_of(answers,
            [&](gvk::Buffer*& buffer) { return SUCCEEDED(HW.pDevice->CreateBuffer(&desc, nullptr, &buffer)); });
    }

    ~Gpu()
    {
        for (gvk::Buffer*& buffer : answers)
            _RELEASE(buffer);
        _RELEASE(seen_uav);
        _RELEASE(seen);
        lamps.destroy();
        pass.destroy();
    }
};

LampVisibility::LampVisibility() = default;
LampVisibility::~LampVisibility() = default;

void LampVisibility::create()
{
    // A multisampled depth has no pyramid.
    if (RImplementation.o.msaa)
        return;
    auto gpu = xr_make_unique<Gpu>();
    if (gpu->make())
        m_gpu = std::move(gpu);
    else
        Msg("! [lamps] the test of what they show could not be made: every lamp of the view is lit");
}

void LampVisibility::destroy()
{
    for (Flight& flight : m_flights)
        flight.under_way = false;
    m_records.clear();
    m_gpu.reset();
}

void LampVisibility::take_answers()
{
    gvk::Context* context = HW.get_context(CHW::IMM_CTX_ID);
    for (u32 i = 0; i < Flights; ++i)
    {
        const u32 at = (m_next + i) % Flights;
        Flight& flight = m_flights[at];
        if (!flight.under_way)
            continue;
        gvk::Buffer* answers = m_gpu->answers[at];
        gvk::MappedSubresource mapped{};
        const HRESULT result = context->Map(answers, 0, gvk::MAP_READ, gvk::MAP_FLAG_DO_NOT_WAIT, &mapped);
        if (result == gvk::ERR_WAS_STILL_DRAWING)
            break;
        flight.under_way = false;
        if (FAILED(result))
            continue;
        const u32* seen = static_cast<const u32*>(mapped.pData);
        for (size_t k = 0; k < flight.lamps.size(); ++k)
        {
            const auto& [lamp, ball] = flight.lamps[k];
            if (lamp)
                lamp->sight.answer(seen[k] != 0, flight.eye, ball, flight.frame);
        }
        context->Unmap(answers, 0);
    }
}

void LampVisibility::cull(light_Package& package, bool (*lights_air)(const light&))
{
    take_answers();
    m_asked.clear();
    m_records.clear();
    const u32 width = Device.dwRenderWidth ? Device.dwRenderWidth : Device.dwWidth;
    const u32 height = Device.dwRenderHeight ? Device.dwRenderHeight : Device.dwHeight;
    const auto out_of_sight = [&](light* lamp) {
        const bool exempt = lamp->flags.bShadow && ps_r2_ls_flags.test(R2FLAG_EXP_DONT_TEST_SHADOWED);
        const LampVolume volume = lamp->volume();
        LampOutline outline;
        if (exempt || m_records.size() == Capacity ||
            !lamp_outline(volume, Device.mView, Device.mProject, width, height, LampSight::Grow, outline))
        {
            lamp->sight.misses = 0;
            return false;
        }
        Fvector centre;
        Device.mView.transform_tiny(centre, volume.ball.P);
        m_records.push_back({ outline.x0 | outline.y0 << 16, outline.x1 | outline.y1 << 16, outline.nearest,
            u32(lights_air(*lamp)), { centre.x, centre.y, centre.z, volume.ball.R + LampSight::Grow } });
        m_asked.push_back({ lamp, volume.ball });
        return lamp->sight.hidden(Device.vCameraPosition, volume.ball, Device.dwFrame);
    };
    size_t hidden = 0;
    for (xr_vector<light*>* lamps : { &package.v_point, &package.v_spot, &package.v_shadowed })
        hidden += std::erase_if(*lamps, out_of_sight);
    RImplementation.BasicStats.LampsTested = u32(m_records.size());
    RImplementation.BasicStats.LampsHidden = u32(hidden);
}

void LampVisibility::test(CBackend& cmd)
{
    Flight& flight = m_flights[m_next];
    // With every flight under way the card is frames behind, and the lamps show.
    if (!m_gpu || m_records.empty() || flight.under_way || !da_hzb_build_stage(cmd))
        return;
    const u32 count = u32(m_records.size());
    m_gpu->lamps.upload(cmd, m_records.data(), count);
    da_snow_gpu::dispatch(cmd, m_gpu->pass, (count + 7) / 8, 1, 1, { { 0, m_gpu->lamps.srv } }, { m_gpu->seen_uav }, [&] {
        cmd.set_c("da_lamp_seen", float(count), 0.f, 0.f, 0.f);
        da_hzb_bind(cmd, 1, true);
    });
    da_hzb_unbind(cmd, 1);
    HW.get_context(cmd.context_id)->CopyResource(m_gpu->answers[m_next], m_gpu->seen);
    flight.lamps.swap(m_asked);
    flight.eye = Device.vCameraPosition;
    flight.frame = Device.dwFrame;
    flight.under_way = true;
    m_next = (m_next + 1) % Flights;
}

void LampVisibility::forget(const light* lamp)
{
    const auto drop = [lamp](xr_vector<Asked>& lamps) {
        for (Asked& asked : lamps)
            if (asked.lamp == lamp)
                asked.lamp = nullptr;
    };
    drop(m_asked);
    for (Flight& flight : m_flights)
        drop(flight.lamps);
}
} // namespace xray::render
