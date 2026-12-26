// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Skinning (docs/dead-air/VULKAN_RENDERER.md, "Skinning"). A skeleton's bones are copied once a frame, and every part of
// a model that hangs on more than one bone is skinned once a frame by a compute pass: the G-buffer, the shadow maps, the
// motion vectors and the rays all take the vertices it wrote. A part asks for its place when a view lists it, on any
// thread; what was asked for is skinned before the first list or draw that uses it.
#pragma once

#include <atomic>

#include "xrCore/xrCore.h"

namespace xray::render
{
class CKinematics;

// The bones a skeleton is drawn with this frame and the ones it was drawn with on the previous one.
struct SkinPose
{
    std::atomic<u64> stamp{}; // the frame of `bones` and its ticket; 0: the skeleton moved since
    u32 frame{u32(-1)}; // -1: never
    bool still{}; // no previous frame to move from: `previous` is `bones`
    xr_vector<Fmatrix> bones, previous;
    u32 palette{}, palette_previous{}; // their rows for the skinning pass (Skinning.cpp)

    void invalidate() { stamp.store(0, std::memory_order_release); }
};

// A part of a model instance: its bind pose on the device and its place among the frame's skinned vertices.
struct SkinPart
{
    gvk::Buffer* source{}; // SkinVertex; held by the part's visual
    u32 first{}, vertices{};
    std::atomic<u64> place{}; // the ticket of the pose it was skinned with, the chunk, the first vertex
};

struct SkinPlace
{
    gvk::Buffer* vertices{}; // SkinnedVertex
    gvk::Buffer* history{}; // skinning_history_stride() bytes a vertex
    u32 base{}; // the part's first vertex in both
};

void skinning_create();
void skinning_destroy();

// The part's vertices of this frame, skinned by the next flush when nobody asked for them yet. False: there is no room
// for them, and the part is not drawn. Any thread.
bool skinning_place(CKinematics& skeleton, SkinPart& part, SkinPlace& place);
// The skeleton's bones of the previous frame. Any thread; valid until the next frame.
const xr_vector<Fmatrix>& skinning_previous_bones(CKinematics& skeleton);
// A pose no skeleton stands in: its bones for this frame, then the parts that take it, with the first of their vertices.
// Whoever asks keeps the places: nobody else knows of them. It moves from nowhere.
u32 skinning_pose(const xr_vector<Fmatrix>& bones);
bool skinning_place(u32 pose, const SkinPart& part, u32 vertices, SkinPlace& place);
// Skins what was asked for since the last flush. The immediate context's thread: before a list is executed, before a
// draw, before the rays build their structures.
void skinning_flush();

// The second vertex stream of a skinned part: the previous frame's position and the bind pose's, and with a skin.h that
// unpacks its inputs (CRender::m_hq_skinning is false) the position and the texture coordinates it unpacks.
u32 skinning_history_stride();
} // namespace xray::render
