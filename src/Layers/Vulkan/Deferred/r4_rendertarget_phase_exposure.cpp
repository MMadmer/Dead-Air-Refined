// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The exposure meter (docs/dead-air/BLOOM_MOTION_BLUR.md, "The exposure meter"): the exposed light of the opaque scene and
// of the air reduced to a 256x256 picture and the mean luminance of its blocks, the next frame's exposure made of that
// mean, and the picture blurred on the frames whose final pass shows it: distortions that blur what is behind them.

#include "stdafx.h"

#include "Layers/Vulkan/Render/blenders/blender_da_exposure.h"
#include "xrCore/Tuning.h"
#include "xrEngine/NightVision.h"
#include "xrPhoto/Look.h"

namespace xray::render
{
namespace
{
constexpr u32 kPicture = 256; // DA_METER_PICTURE of da_exposure_meter.cs
constexpr u32 kGroup = 8;
constexpr u32 kBlocks = kPicture / kGroup;
constexpr int kBlurReach = 14; // texels to each side, DA_BLUR_REACH of da_exposure_blur.cs

struct ExposureBlur
{
    float gain{}; // what each of the two Gaussians of an axis sums to
    float narrower{}; // how many times the second one is narrower

    void Read(const Tuning::Section& in)
    {
        in(gain, "gain");
        in(narrower, "narrower", 1.f);
    }
};
const Tuning::Table<ExposureBlur> g_exposure_blur{"engine_blurred_picture"};

// A wide Gaussian and a narrower one. sigma: the wide one's, in texels.
void blur_kernel(float sigma, float (&weights)[16])
{
    std::fill(std::begin(weights), std::end(weights), 0.f);
    for (const float s : {sigma, sigma / g_exposure_blur->narrower})
    {
        const auto gauss = [s](int i) { return std::exp(-float(i * i) / (2.f * s * s)); };
        float sum = 1.f;
        for (int i = 1; i <= kBlurReach; ++i)
            sum += 2.f * gauss(i);
        for (int i = 0; i <= kBlurReach; ++i)
            weights[i] += g_exposure_blur->gain * gauss(i) / sum;
    }
}
} // namespace

void CRenderTarget::da_exposure_create()
{
    const Flags32 uav{CRT::CreateUAV};
    rt_Bloom_1.create(r2_RT_bloom1, kPicture, kPicture, gvk::FMT_A8R8G8B8, 1, uav);
    rt_Bloom_2.create(r2_RT_bloom2, kPicture, kPicture, gvk::FMT_A8R8G8B8, 1, uav);
    rt_da_meter.create(da_meter_luma_rt, kBlocks, kBlocks, gvk::FMT_R32F, 1, uav);

    CBlender_da_exposure blender;
    s_da_exposure.create(&blender, "r2" DELIMITER "da_exposure");

    t_LUM_src.create(r2_RT_luminance_src);
    t_LUM_dest.create(r2_RT_luminance_cur);
    for (u32 it = 0; it < std::size(rt_LUM_pool); it++)
    {
        if (rt_LUM_pool[it])
            continue;
        string256 name;
        xr_sprintf(name, "%s_%d", r2_RT_luminance_pool, it);
        rt_LUM_pool[it].create(name, 1, 1, gvk::FMT_R32F, 1, uav);
        RCache.ClearRT(rt_LUM_pool[it], 0x7f7f7f7f);
    }
    u_setrt(RCache, Device.dwWidth, Device.dwHeight, get_base_rt(), nullptr, nullptr, get_base_zb());
}

void CRenderTarget::da_exposure_forget()
{
    for (ref_rt& adapted : rt_LUM_pool)
        adapted.destroy();
    m_nv_gain = 1.f;
}

void CRenderTarget::begin_exposure()
{
    t_LUM_src->surface_set(rt_LUM_pool[0]->pSurface);
    t_LUM_dest->surface_set(rt_LUM_pool[1]->pSurface);
}

void CRenderTarget::phase_exposure(bool blurred)
{
    GPU_MARK(phase_exposure);

    // The scene's pass ends here: the exposure is compute work.
    for (u32 i = 0; i < 4; ++i)
        RCache.set_RT(nullptr, i);
    RCache.set_ZB(nullptr);
    RCache.end_pass();

    auto* context = HW.get_context(RCache.context_id);
    const auto dispatch = [&](u32 element, const ref_rt& first, const ref_rt& second, u32 groups, const auto& constants) {
        RCache.set_Element(s_da_exposure->E[element]);
        constants();
        gvk::UnorderedAccessView* targets[2] = {first->pUAView, second ? second->pUAView : nullptr};
        const u32 counts[2] = {~0u, ~0u};
        context->CSSetUnorderedAccessViews(0, 2, targets, counts);
        RCache.Compute(groups, groups, 1);
        gvk::UnorderedAccessView* none[2] = {};
        context->CSSetUnorderedAccessViews(0, 2, none, counts);
    };

    dispatch(da_exposure_e_meter, rt_Bloom_1, rt_da_meter, kBlocks,
        [this] { RCache.set_c("da_meter", ps_r2_ls_bloom_threshold, m_bHasActiveVolumetric ? 1.f : 0.f, 0.f, 0.f); });

    dispatch(da_exposure_e_adapt, rt_LUM_pool[1], ref_rt{}, 1, [] {
        // The share of the way to the new exposure this frame covers: 1 - exp(-dt * rate) is the same adaptation at any
        // frame rate and never overshoots on a hitch.
        const float adapt = 1.f - std::exp(-std::min(photo::g_look.Seconds(Device.fTimeDelta, Device.fTimeDeltaUnscaled), 0.25f) * ps_r2_tonemap_adaptation);
        const float amount = ps_r2_ls_flags.test(R2FLAG_TONEMAP) ? ps_r2_tonemap_amount : 0.f;
        Fvector3 grey;
        grey.lerp({1.f, 0.f, 1.f}, {ps_r2_tonemap_middlegray, 1.f, ps_r2_tonemap_low_lum}, amount);
        RCache.set_c("MiddleGray", grey.x, grey.y, grey.z, adapt);
        const float gain = g_night_vision.Current().gain;
        RCache.set_c("da_nv_gain", gain, gain / m_nv_gain, 0.f, 0.f);
        m_nv_gain = gain;
    });

    if (blurred)
    {
        const auto blur = [&](u32 element, const ref_rt& target, float sigma, bool vertical) {
            dispatch(element, target, ref_rt{}, kBlocks, [sigma, vertical] {
                float weights[16];
                blur_kernel(sigma, weights);
                weights[15] = vertical ? 1.f : 0.f;
                for (u32 i = 0; i < 4; ++i)
                    RCache.set_ca("da_blur_kernel", i, weights[4 * i], weights[4 * i + 1], weights[4 * i + 2], weights[4 * i + 3]);
            });
        };
        // The command's radius counts pairs of texels.
        const float sigma = 2.f * ps_r2_ls_bloom_kernel_g;
        blur(da_exposure_e_blur_h, rt_Bloom_2, sigma, false);
        blur(da_exposure_e_blur_v, rt_Bloom_1, sigma * float(Device.dwRenderHeight) / float(Device.dwRenderWidth), true);
    }

    RCache.set_Stencil(FALSE);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_ColorWriteEnable();
    RCache.set_Z(true);
}
} // namespace xray::render
