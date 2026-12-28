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

struct ItemPictureAnswer
{
    const dxUIShader* shader{}; // null: there is no picture
    u32 number{};               // of the picture, from one
    bool coming{};              // it is being made; else no picture can show the model
};
// The interface asks for a model's picture of w x h pixels.
ItemPictureAnswer da_item_picture(const UIModelPicture& model, u32 w, u32 h);
// A surface of the interface shows the picture without asking for it: it is not forgotten while one holds it.
void da_item_picture_hold(u32 number, bool hold);
// CRenderBase::Begin: a few of the pictures asked for are drawn, the forgotten ones go.
void da_item_pictures_frame();
// Before the device goes away: every picture, model and target.
void da_item_pictures_destroy();
} // namespace xray::render
