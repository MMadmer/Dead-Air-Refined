// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Layers/Vulkan/Deferred/da_streamline.h"
#include "Layers/Vulkan/Render/xrRender_console.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <array>

namespace xray::render
{
// configs\engine\upscaling.ltx
struct DlssModels
{
    std::array<u32, 6> older_cards{};

    void Read(const Tuning::Section& in) { in(older_cards, "older_cards", 0, 3); }
};
inline const Tuning::Table<DlssModels> g_dlss_models{"engine_upscaling_models"};

// The neural network a mode of r__dlss is drawn with, as r__dlss_model counts them: the player's, or the one the card is
// better off with, or 0, NVIDIA's default for the mode, which follows the library's updates.
inline u32 da_dlss_model(const int quality)
{
    if (ps_r__dlss_model)
        return ps_r__dlss_model;
    const u32 older = g_dlss_models->older_cards[std::clamp(quality, 0, 5)];
    return older && da_streamline_rtx_20_or_30() ? older : 0;
}
} // namespace xray::render
