// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// NVIDIA's features on a card that is not NVIDIA's: asked for as the program asks, they are refused, and the device is
// made all the same.
#include "Layers/Vulkan/Render/stdafx.h"

#include "Layers/Vulkan/Deferred/da_streamline.h"

#include "tests/check.h"
#include "tests/render_device.h"

using namespace xray::render;

TEST(nvidia, another_card_is_refused_and_runs)
{
    constexpr u32 nvidia = 0x10de;
    for (const gvk::AdapterDesc& adapter : gvk::Adapters())
    {
        if (adapter.VendorId == nvidia)
            return tests::skip("a card of NVIDIA is here");
    }
    tests::start_file_system();
    gvk::AdapterDesc card{};
    card.VendorId = nvidia;
    da_streamline_init(card);

    const tests::RenderDevice device([](gvk::DeviceCreateInfo& info) {
        info.externalRequirements = &da_streamline_vk_requirements;
        info.instanceCreated = &da_streamline_vk_instance_created;
        info.deviceExtensions = &da_streamline_vk_device_extensions;
        info.deviceCreated = &da_streamline_vk_device_created;
        info.deviceProc = &da_streamline_vk_device_proc;
    });
    if (!HW.pDevice)
        return tests::skip("no adapter here runs the renderer");
    CHECK(!da_streamline_dlss());
    CHECK(!da_streamline_dlssg());
    CHECK(!da_streamline_reflex());
    da_streamline_shutdown();
}
