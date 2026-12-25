// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "FrameMemory.h"

#include "Layers/Vulkan/Backend/TextureUtils.h"
#include "Layers/Vulkan/Core/gvk_commands.h"
#include "Layers/Vulkan/Core/gvk_memory.h"

namespace xray::render
{
FrameMemory::FrameMemory(const FrameSetup& setup) : m_setup(setup)
{
    u32 targets = 0;
    u64 apart = 0, together = 0;
    for (u32 i = 0; i < frame_target_count; ++i)
    {
        FrameShape shape;
        if (!frame_target_shape(FrameTarget(i), setup, shape))
            continue;
        // The texture CRT::create makes of such a target.
        gvk::Texture2DDesc desc{};
        desc.Width = shape.width;
        desc.Height = shape.height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = TextureUtils::ConvertTextureFormat(shape.format);
        desc.SampleDesc.Count = 1;
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_RENDER_TARGET;
        if (shape.storage && HW.CheckFormatSupport(desc.Format, gvk::FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW))
            desc.BindFlags |= gvk::BIND_UNORDERED_ACCESS;

        gvk::TransientNeeds asked;
        if (!gvk::QueryTransientNeeds(HW.pDevice, desc, asked))
            continue;
        m_needs[i] = {asked.size, asked.alignment, asked.typeBits, asked.alone};
        if (!asked.alone)
        {
            ++targets;
            apart += asked.size;
        }
    }

    m_plan = plan_frame_memory(setup.options, m_needs);
    constexpr double mb = 1024. * 1024.;
    for (const FramePlan::Heap& heap : m_plan.heaps)
    {
        m_heaps.push_back(gvk::CreateTransientHeap(HW.pDevice, heap.size, heap.memory_types));
        together += heap.size;
        if (!m_heaps.back())
            Msg("! [targets] no room for %.0f MB of shared memory: its targets take memory of their own", double(heap.size) / mb);
    }
    Msg("* [targets] %u targets of parts of the frame share %.0f MB in %zu heaps, %.0f MB each on its own", targets,
        double(together) / mb, m_heaps.size(), double(apart) / mb);
}

FrameMemory::~FrameMemory()
{
    for (gvk::TransientHeap* heap : m_heaps)
        gvk::ReleaseTransientHeap(heap);
}

bool FrameMemory::place(FrameTarget target, FrameShape& shape, TargetPlace& place) const
{
    const FramePlace& planned = m_plan.places[u32(target)];
    place = {};
    if (planned.heap != FramePlace::own)
        place = {m_heaps[planned.heap], planned.offset, frame_target_life(target, m_setup.options)};
    return frame_target_shape(target, m_setup, shape);
}

void FrameMemory::report() const
{
    constexpr double mb = 1024. * 1024.;
    for (u32 i = 0; i < frame_target_count; ++i)
    {
        if (!m_needs[i].size)
            continue;
        const u32 life = frame_target_life(FrameTarget(i), m_setup.options);
        string512 passes = "";
        for (u32 pass = 0; pass < u32(FramePass::Count); ++pass)
        {
            if (!(life >> pass & 1u))
                continue;
            u32 last = pass;
            while (life >> (last + 1) & 1u)
                ++last;
            xr_strcat(passes, *passes ? ", " : "");
            xr_strcat(passes, frame_pass_name(FramePass(pass)));
            if (last != pass)
            {
                xr_strcat(passes, " - ");
                xr_strcat(passes, frame_pass_name(FramePass(last)));
            }
            pass = last;
        }
        const FramePlace& place = m_plan.places[i];
        const double size = double(m_needs[i].size) / mb;
        if (place.heap == FramePlace::own)
            Msg("* [targets] %s: %.1f MB of its own; %s", frame_target_name(FrameTarget(i)), size, passes);
        else
        {
            Msg("* [targets] %s: %.1f MB at %.1f of heap %u; %s", frame_target_name(FrameTarget(i)), size,
                double(place.offset) / mb, place.heap, passes);
        }
    }
}

void enter_frame_pass(FramePass pass)
{
    gvk::SetFramePass(HW.get_context(CHW::IMM_CTX_ID), u32(pass), pass == FramePass::Count ? nullptr : frame_pass_name(pass));
}
} // namespace xray::render
