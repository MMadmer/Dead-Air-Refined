// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The video memory of the targets a frame needs for a part of itself only (FrameTargets.h): a few heaps in which targets
// that no pass needs together lie over one another. Which of them holds the bytes follows from their use
// (gvk::TransientHeap). It lives as long as the renderer's set of targets, whose sizes it is planned for.
#pragma once

#include "FrameTargets.h"
#include "SH_RT.h"
#include "Layers/Vulkan/Core/gvk_memory.h"

namespace xray::render
{
class FrameMemory
{
public:
    explicit FrameMemory(const FrameSetup& setup);
    ~FrameMemory(); // a heap stays until the last target in it is gone
    FrameMemory(const FrameMemory&) = delete;
    FrameMemory& operator=(const FrameMemory&) = delete;

    u32 options() const { return m_setup.options; } // FrameOption
    // False where a renderer of this setup has no such target.
    bool place(FrameTarget target, FrameShape& shape, TargetPlace& place) const;
    // Every target with its place and the passes it is there for, into the log.
    void report() const;

private:
    FrameSetup m_setup;
    FrameNeeds m_needs[frame_target_count]{};
    FramePlan m_plan;
    // The plan's heaps. Null for one the card had no room for: its targets take memory of their own.
    xr_vector<gvk::TransientHeap*> m_heaps;
};

// What the immediate context is given from here on is the work of this pass, and of the targets it uses those the table has
// for it (FrameTargets.cpp): the log names any other. Count: the frame is over.
void enter_frame_pass(FramePass pass);
} // namespace xray::render
