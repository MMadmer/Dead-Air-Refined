// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What is left of the will of a body that dies: its joints go on with the motions it was in, weaker and weaker, so it
// sinks out of the pose it was seen in and is no doll at once. The wound tells what gives way first and how soon.
#pragma once

#include "Include/xrRender/KinematicsAnimated.h"
#include "xrCore/Tuning.h"
#include "xrCore/xrCore.h"

#include <array>
#include <span>

class CPhysicsShell;
struct SHit;

class dying_muscles
{
public:
    // Remembers the pose the creature is seen in, its motions and its wound, null for a death without one. It comes
    // before any of them is changed.
    void look(IKinematicsAnimated& model, const SHit* hit);
    bool looked() const { return !m_bones.empty(); }

    // The bodies stand in that pose, and the muscles begin to hold them.
    void hold(CPhysicsShell& shell);
    // The same, and every body moves on as it did, the creature itself having gone `way` metres a second.
    void fall(CPhysicsShell& shell, const Fvector& way);
    void update(CPhysicsShell& shell);
    void stop();

private:
    enum class Limb : u8
    {
        Trunk,
        Neck,
        LeftLeg,
        RightLeg,
        LeftArm,
        RightArm
    };

    // A motion that went on in a part of the model.
    struct Motion
    {
        MotionID id;
        float at{}, speed{}, last{}; // seconds of the motion, and how fast they go
        bool stops{}, in_place{};

        float moment(float passed) const;
        bool turned_over(float passed) const { return !stops && at + speed * passed >= last; }
    };

    struct Bone
    {
        u16 bone{BI_NONE}, parent{BI_NONE};
        u8 part{u8(-1)};
        Limb limb{Limb::Trunk};
        // From the place the motion gives the bone in its parent to the one it was seen at; without a motion that place.
        Fmatrix from_motion{Fidentity};
    };

    // How the muscles give way: seconds until nothing is left of those of the trunk, and Hz they hold with at first.
    struct Giving
    {
        float lasts, trunk, limbs;
    };
    // configs\engine\dying_muscles.ltx
    struct Data;
    static const Tuning::Table<Data> nature;

    static Motion playing(IKinematicsAnimated& model, u32 part);
    static float torque_of(Limb limb);
    float lasts(Limb limb) const;
    // The pose of the model so many seconds after it was seen.
    void pose(float passed, std::span<Fmatrix> places) const;

    IKinematicsAnimated* m_model{};
    std::array<Motion, MAX_PARTS> m_motions;
    xr_vector<Bone> m_bones; // the parents before what hangs on them
    Fvector m_root{}; // where the root was seen
    Limb m_struck{Limb::Trunk};
    bool m_at_once{};
    const Giving* m_giving{}; // while they hold
    float m_since{}, m_weight{};
};
