// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What swings on a creature: the tail and the ears of a beast, the pouch on the belt of a man. It is found by the structure
// of the skeleton and by what the user data of the model says of it. A model without such bones costs nothing.
#pragma once

#include "xrCore/Animation/Dangling.h"
#include "xrCore/Animation/PoseLayers.h"
#include "xrCore/xrCore.h"

#include <span>

class CBoneData;
class CEntityAlive;
class CInifile;
class IKinematics;
class IRenderVisual;

namespace dangling
{
struct Part
{
    u16 bone{}, parent{};
    Link link; // `over` is the number of the part it hangs on
};

// The bones by their numbers. `told` is the user data of the model, or nothing. Its section [dangling] holds
//     find = false                       ; nothing is looked for, only the bones below swing
//     <bone> = false                     ; the bone does not swing, nor does what hangs on it
//     <bone> =                           ; the bone swings, as one that was found
//     <bone> = 2.5, 0.3, 20              ; so many swings a second, the damping, the greatest angle in degrees
xr_vector<Part> find_parts(std::span<CBoneData* const> bones, const CInifile* told, pcstr model);
} // namespace dangling

class DanglingParts
{
public:
    // Once a frame on the thread of the game, when the body stands where the frame has it and before the poses are made.
    void update(CEntityAlive& body);

private:
    struct Hung
    {
        u16 bone, parent;
        poses::LayerId layer{};
        Fmatrix bound;
        Fmatrix given{Fidentity}; // the turn the last pose was made with
    };

    void take(IRenderVisual* visual, const shared_str& name);
    void declare(IKinematics& model);
    void rest(IKinematics& model);

    const IRenderVisual* m_taken{};
    shared_str m_name;
    u32 m_shown_bones{};
    u32 m_frame{};
    bool m_swinging{};
    xr_vector<Hung> m_parts;
    xr_vector<dangling::Shown> m_shown;
    dangling::Swings m_swings;
};
