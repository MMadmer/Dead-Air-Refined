// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Models that the scripts of modules hang on an object: a picture alone, with no body, no mass and no place in the save. They
// go with the object.
#pragma once

#include "xrCore/Tuning.h"
#include "xrCore/_matrix.h"
#include "xrCore/xrstring.h"

class CGameObject;
class IRenderVisual;
class SceneParts;

// What a script may ask for (configs\engine\hung_models.ltx).
struct HungModels
{
    u32 most; // on one object
    float farthest, smallest, largest;

    void Read(const Tuning::Section& in)
    {
        in(most, "most");
        in(farthest, "farthest", 0.f);
        in(smallest, "smallest", EPS_L);
        in(largest, "largest", smallest);
    }
};
inline const Tuning::Table<HungModels> g_hung_models{"engine_hung_models"};

class AttachedVisuals
{
public:
    struct Look
    {
        shared_str visual; // of $game_meshes$, which has it
        shared_str bone; // none: it hangs on the object itself
        Fmatrix offset{Fidentity}; // from the bone
        bool shadow{true};
    };

    AttachedVisuals() = default;
    AttachedVisuals(const AttachedVisuals&) = delete;
    AttachedVisuals& operator=(const AttachedVisuals&) = delete;
    ~AttachedVisuals();

    // Its number, by which it is taken off. Zero: there are as many as there may be.
    u32 Hang(const shared_str& owner, const Look& look);
    bool Remove(u32 id);
    void RemoveOf(const shared_str& owner);

    // Where the bones are this frame; one of a bone the model has not, or hides, is not shown.
    void Show(CGameObject& object, SceneParts& parts, u32 flags, bool casters_alone = false) const;

private:
    struct Hung
    {
        u32 id;
        shared_str owner;
        shared_str bone;
        Fmatrix offset;
        IRenderVisual* visual;
        bool shadow;
    };
    // What was told to the picture of this frame is drawn in it yet.
    struct Gone
    {
        IRenderVisual* visual;
        u32 frame;
    };

    void Drop(const Hung& one);
    void DeleteGone();

    xr_vector<Hung> m_hung;
    xr_vector<Gone> m_gone;
};
