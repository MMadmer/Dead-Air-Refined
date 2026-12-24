// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Layers/Vulkan/Core/gvk_types.h"

namespace gvk
{
class RenderTargetView;
}

namespace xray::render
{
class CBackend;
class CResourceManager;
class R_constant_setup;

// The scene's targets hold linear light at the frame's exposure (docs/dead-air/OUTPUT_TRANSFORM.md). The result of a pixel
// shader that writes a display's colour is taken into them (gvk_shader_display.h) while the scene is drawn: these are the
// constants that say so, and the pictures of the scene that such a shader reads.
namespace scene_output
{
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

// The part of the frame that draws the scene's linear light into `scene`. One is open at a time.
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

// What a pass can read the scene from. A pixel shader that expects a display's colour there reads another target in the
// place of each, in which the same picture is toned, graded and held to 1 (CBlender_Compile::r_SceneTexture,
// CRenderTarget::show_scene).
enum class Picture : u32
{
    Scene,    // for the filters and the final pass
    Upscaled, // the same after an upscaler
    Opaque,   // for the water and the puddles
    Traced,   // the ray traced reflections, multiplied by their confidence
    Count     // no picture of the scene
};
Picture picture_of(pcstr target);
pcstr light_name(Picture picture);
pcstr shown_name(Picture picture);

// Whether some material reads the shown picture: the frame draws none that nobody reads.
void ask_shown(Picture picture);
bool shown_asked(Picture picture);
} // namespace scene_output
} // namespace xray::render
