#pragma once

// The game's one renderer, Vulkan (docs/dead-air/VULKAN_RENDERER.md), as the engine meets it.
namespace xray::render
{
// Whether the adapter runs Vulkan 1.3 with what the renderer needs, and its shaders are there: the start ends in a
// window that says why otherwise. Fills the renderer's part of GEnv.
void Install();

// The first thing of a start: what the renderer can already do beside it.
void Prepare();
} // namespace xray::render
