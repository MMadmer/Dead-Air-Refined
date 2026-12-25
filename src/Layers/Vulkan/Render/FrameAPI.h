// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the scene asks of the frame that draws it: declared here, where it is asked, and defined there (Deferred/da_rt.cpp,
// da_rt_scene.cpp, da_vrs.cpp), as xrEngine/EngineAPI.h has it with the engine and the game.
#pragma once

class IRenderable;
class IRenderVisual;

namespace xray::render
{
class CBackend;

// ---- ray tracing (Deferred/da_rt.h) ----

// The `da_rt` shader constant: x reflections, y sun shadows, z AO live this frame (0/1), w quality.
Fvector4 da_rt_constants();
// The `da_rt_gi` shader constant: x the traced global illumination this frame (0/1), y the share of the stock ambient's
// shortfall of sky it takes away, z the least share it leaves, w the gain of its bounced light.
Fvector4 da_rt_gi_constants();

// Level lifetime (r2_loader.cpp): from the end of the load the visuals may be walked - there when an
// effect is on, else on the first frame that wants one (a level played without RT is never walked);
// freed first on unload.
void da_rt_level_load();
void da_rt_level_unload();

// Textures were reloaded with new views (CResourceManager::SyncTextureSeason, main thread between
// frames): the scene's bindless tables move to the new views now, while the replaced ones are still
// alive, so no slot holds a released view.
void da_rt_textures_replaced();

// What of the sun's shadows the rays draw this frame.
bool da_rt_skip_static_casters(); // the near and middle cascades leave static casters to the rays
// The moving objects the sun's rays trace this frame, and the player's first-person shadow model.
bool da_rt_traces_moving(IRenderable* root);
// A visual the last top level traced for its object (its own model or what it carries; da_rt_traces_moving's objects).
bool da_rt_traced_visual(IRenderVisual* visual);
bool da_rt_traces_actor();

// ---- variable rate shading (Deferred/da_vrs.h) ----

// The full rate while in scope, for work that is no part of the frame (a simulation's volumes, targets of
// another size): a pass's rate and its rate image mean nothing there. The rate there was comes back after it.
struct da_vrs_pause
{
    explicit da_vrs_pause(CBackend& cmd_list);
    ~da_vrs_pause();
    da_vrs_pause(const da_vrs_pause&) = delete;
    da_vrs_pause& operator=(const da_vrs_pause&) = delete;

private:
    CBackend& m_cmd_list;
    gvk::Texture2D* m_image{};
    u8 m_base{};
    u8 m_combiner{};
    bool m_held{};
};
} // namespace xray::render
