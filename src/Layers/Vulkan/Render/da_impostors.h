// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The impostors (docs/dead-air/CLUSTERS.md, "Impostors"): a dense model that moves as one piece is, far enough away, a
// card with pictures of it, taken once from its own mesh by its own shaders and lit where it stands. The last step of
// its automatic chain (da_autolod.h).
#pragma once

#include "FBasicVisual.h"
#include "da_impostor_shape.h"

#include <atomic>
#include <memory>

namespace xray::render
{
class CBackend;
class CKinematics;
class CSkeletonX;

// Of a model, for all its instances (ModelBase). The walk of the main view and the game thread between the walks change
// it; any other view reads it.
struct Impostor
{
    enum State : u8
    {
        Unknown, // the chains of the model's parts may not be there yet
        Refused, // it is its mesh from any distance
        Known, // its shape is
        Asked, // its pictures are to be taken this frame or one of the next
        Ready,
    };
    std::atomic<State> state{Unknown};
    std::atomic<u32> used{}; // the frame a view last drew the card or was close to it
    ImpostorShape shape;
    u32 parts{};
    int place{-1}; // in the atlas
    bool stale{}; // its textures are others since its pictures were taken
};

// Of an instance, made when it is first nearly small enough.
class ImpostorCard final : public dxRender_Visual
{
    CSkeletonX& m_part; // whose bone it stands on
    const Impostor& m_of;

public:
    VisFade fade; // from the mesh to the card
    std::atomic<bool> stands{}; // for the model, by the main view's word
    std::atomic<u32> judged{u32(-1)}; // the frame of that word

    ImpostorCard(const dxRender_Visual& model, CSkeletonX& part, const Impostor& of);
    void Render(CBackend& cmd, float lod, bool use_fast_geo) override;
};

// For a model that has just been read and may have one: its parts are rigid and ride one bone, no other model stands for it
// far away, and its user data do not refuse it ([lod] impostor = off). None for any other.
std::unique_ptr<Impostor> da_impostor_begin(dxRender_Visual* visual);

// The model's card when a view may draw it: the main view judges the size and asks for the pictures, any other one
// follows it. centre: of the model where it stands.
ImpostorCard* da_impostor_card(CKinematics& model, const Fmatrix& place, const Fvector& centre, bool main_view);

// The game thread's, when the main view has been walked and nothing is drawn yet: takes the pictures of a model that
// waits for them.
void da_impostors_frame(CBackend& cmd);
// A model goes.
void da_impostors_forget(Impostor& of);
// The textures change their files with the season: all pictures are taken anew, and the old ones shown until then.
void da_impostors_season();
void da_impostors_destroy();
// r__impostors_stats (QA)
void da_impostors_stats();
} // namespace xray::render
