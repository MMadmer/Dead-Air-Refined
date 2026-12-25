// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The providers of this build, whose list AMD leaves out of the sources.
#include "../source/framegeneration/fsr3/include/ffx_provider_fsr3framegeneration.h"
#include "../source/framegeneration/fsr3/include/ffx_provider_fsr3framegenerationswapchain.h"
#include "../source/upscalers/fsr3/include/ffx_provider_fsr3upscale.h"

#include <array>

namespace
{
std::span<ffxProvider* const> Providers()
{
    static const std::array<ffxProvider*, 3> all{
        &ffxProvider_FSR3Upscale::GetInstance(),
        &ffxProvider_Fsr3FrameGeneration::GetInstance(),
        &ffxProvider_Fsr3FrameGenerationSwapChain::GetInstance(),
    };
    return all;
}
} // namespace

ffxProvider* GetProvider(const ffxStructType_t descType, const uint64_t overrideId, void* const device,
    std::optional<ffxProviderExternal>& extProviderSlot)
{
    return GetProvider(descType, overrideId, device, extProviderSlot, Providers());
}

uint64_t GetProviderVersions(const ffxStructType_t descType, void* const device, const uint64_t capacity,
    uint64_t* const versionIds, const char** const versionNames, std::optional<ffxProviderExternal>& extProviderSlot)
{
    return GetProviderVersions(descType, device, capacity, versionIds, versionNames, extProviderSlot, Providers());
}
