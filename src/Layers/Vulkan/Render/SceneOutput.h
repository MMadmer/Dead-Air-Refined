// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Layers/Vulkan/Core/gvk_types.h"

#include <string_view>

namespace xray::render
{
class CResourceManager;
class R_constant_setup;

// The scene's targets hold linear light at the frame's exposure (docs/dead-air/OUTPUT_TRANSFORM.md). A pixel shader
// that states "#pragma hlsl 2021" writes that light itself; one that does not - the original game's, a mod's - writes
// the colour a display shows, and its result is taken into the scene as the light the output transform makes the same
// colour of (da_scene_output.h).
namespace scene_output
{
// The source of a shader that writes a display's colour, its result passed through da_scene_output. False, and `out` is
// left as it is, for a shader that writes light or whose entry is not a function of one colour.
bool wrap(std::string_view source, xr_string& out);

// Whether a blend multiplies what the target holds by the colour: such a colour is a share, not light.
constexpr bool takes_share(u32 source, u32 destination)
{
    return source == gvk::LEGACY_BLEND_ZERO || source == gvk::LEGACY_BLEND_DESTCOLOR ||
        source == gvk::LEGACY_BLEND_INVDESTCOLOR || destination == gvk::LEGACY_BLEND_SRCCOLOR ||
        destination == gvk::LEGACY_BLEND_INVSRCCOLOR;
}

void register_constants(CResourceManager& resources);
// The setup of da_scene_out for a pass whose blend takes_share.
R_constant_setup* share_setup();

// The part of the frame that draws into the scene's linear targets.
class Stage
{
public:
    explicit Stage(CBackend& cmd_list);
    ~Stage();
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

private:
    CBackend& m_cmd_list;
};
} // namespace scene_output
} // namespace xray::render
