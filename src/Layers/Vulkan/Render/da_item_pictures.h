// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The models of the inventory's items drawn into pictures for the interface (docs/dead-air/VULKAN_RENDERER.md, "Item
// pictures"): each look once, at the pixels it takes on the screen.
#pragma once

struct UIModelPicture;

namespace xray::render
{
class dxUIShader;

// The interface asks for a model's picture of w x h pixels: its shader, or null while it is being made and for a model
// no picture can show.
const dxUIShader* da_item_picture(const UIModelPicture& model, u32 w, u32 h);
// CRenderBase::Begin: a few of the pictures asked for are drawn, the forgotten ones go.
void da_item_pictures_frame();
// Before the device resets or goes away: every picture, model and target.
void da_item_pictures_destroy();
} // namespace xray::render
