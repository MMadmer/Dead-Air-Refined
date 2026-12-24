// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Layers/Vulkan/Core/gvk_types.h"

#include <string_view>

namespace gvk
{
class RenderTargetView;
}

namespace xray::render
{
class CBackend;
class CResourceManager;
class R_constant_setup;

// The scene's targets hold linear light at the frame's exposure (docs/dead-air/OUTPUT_TRANSFORM.md). A pixel shader
// that states "#pragma hlsl 2021" writes that light itself; one that does not - the original game's, a mod's - writes
// the colour a display shows, and its result is taken into the scene as the light the output transform makes the same
// colour of (da_scene_output.h).
namespace scene_output
{
// The source of a shader that writes a display's colour, its result passed through da_scene_output - or through
// da_scene_output_light, where the shader takes that result from the engine's tonemap(), which gives light. False, and
// `out` is left as it is, for a shader that states the scene's light or whose entry is not a function of one colour.
bool wrap(std::string_view source, xr_string& out);

// Whether a blend multiplies what the target holds by the colour: such a colour is a share, not light.
constexpr bool takes_share(u32 source, u32 destination)
{
    return source == gvk::LEGACY_BLEND_ZERO || source == gvk::LEGACY_BLEND_DESTCOLOR ||
        source == gvk::LEGACY_BLEND_INVDESTCOLOR || destination == gvk::LEGACY_BLEND_SRCCOLOR ||
        destination == gvk::LEGACY_BLEND_INVSRCCOLOR;
}

// Whether a pass draws into the scene: its first target is `scene`, the target of the stage that is open (null: none
// is). What a pass of the stage draws into a target of its own - the ray data of a volume of smoke - stays as written.
constexpr bool into_scene(const gvk::RenderTargetView* target, const gvk::RenderTargetView* scene)
{
    return scene && target == scene;
}

void register_constants(CResourceManager& resources);
// The setup of da_scene_out for a pass whose blend takes_share.
R_constant_setup* share_setup();
// The first target of a command list is another one: the table of constants in place is told.
void target_changed(CBackend& cmd_list);

// The part of the frame that draws the scene's linear light into `scene`.
class Stage
{
public:
    Stage(CBackend& cmd_list, const gvk::RenderTargetView* scene);
    ~Stage();
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

private:
    CBackend& m_cmd_list;
};
} // namespace scene_output
} // namespace xray::render
