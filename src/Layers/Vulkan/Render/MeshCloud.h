// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Many of one model, drawn at once: a part of the model is a visual of the scene's graph, and its instances lie in a buffer
// the video card has written. The vertex shaders that read the records of draws (shaders/r3/da_draw_record.h) read them,
// in every view.
#pragma once

#include "FBasicVisual.h"
#include "R_Backend_draws.h"

namespace xray::render
{
// As da_draw_record.h and da_mesh_instance.h have it.
struct MeshInstance
{
    Fvector4 world[3]; // rows
    Fvector4 before[3]; // the frame before
    u32 light[4]; // of the sky from the right, above and ahead, then the whole of it; from the left, below and behind, then the sun; wet
};
static_assert(sizeof(MeshInstance) == 112);

// What a part of a model draws: whole triangles of its finest level. False for one this does not know.
bool mesh_window(dxRender_Visual& part, VisualDraw& draw);

class MeshCloud final : public dxRender_Visual
{
    dxRender_Visual* m_part = nullptr; // of a model that outlives this

public:
    MeshInstances instances{};
    u32 count = 0;
    gvk::Buffer* args = nullptr; // when the video card knows how many there are
    u32 args_offset = 0;
    // One by one for a shader that does not read the records: the place of an instance. Null when nobody knows it but the video card.
    std::function<Fmatrix(u32)> place;

    MeshCloud() { Type = MT_PARTICLE_EFFECT; }
    void show(dxRender_Visual& part);
    dxRender_Visual* part() const { return m_part; }

    void Render(CBackend& cmd_list, float lod, bool use_fast_geo) override;
};
} // namespace xray::render
