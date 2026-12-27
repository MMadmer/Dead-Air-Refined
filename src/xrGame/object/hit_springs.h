// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The body of a living creature gives way where it is struck: every bone from the struck one up to the spine is pushed by
// the blow, by what hangs on it, and swings back. A weapon goes with the body: a blow to an arm that holds it throws the
// shoulders, so both hands stay on it and the barrel leaves the target.
#pragma once

#include "xrCore/Animation/PoseLayers.h"
#include "xrCore/Animation/Springs.h"
#include "xrCore/FixedVector.h"

class CEntityAlive;
class IKinematics;
struct SHit;

class hit_springs
{
public:
    // `armed`: there is something in its hands.
    void strike(CEntityAlive& creature, const SHit& hit, bool armed);
    // Every frame; without a blow that still swings it does nothing.
    void update(IKinematics& model, float seconds);
    void stop(IKinematics& model);

private:
    enum class Part : u8
    {
        Trunk,
        Limb,
        Aiming // an arm that holds a weapon
    };

    struct Bone
    {
        u16 bone{};
        Part part{Part::Trunk};
        springs::State<Fvector> turn; // radians, about the axes of the model
        poses::LayerId layer{};
    };

    Bone* swinging(IKinematics& model, u16 bone);
    // The bones the weapon is held by.
    void take_weapon(CEntityAlive& creature, IKinematics& model);

    static constexpr size_t most_bones = 12;

    svector<Bone, most_bones> m_bones;
    float m_frequency{};
    u16 m_hands[2]{};
    u16 m_shoulders{}; // the bone both of them hang on
};
