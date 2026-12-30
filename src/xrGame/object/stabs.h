// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The wounds a blade leaves in a body and how they bleed (docs/dead-air/MODDING.md, "The blood of a stab"). The blade holds
// the blood back while it is in; then it comes in the beats of the heart, for as long as there is any pressure, and goes on
// out of the same place when the man has fallen.
#pragma once

#include "xrCore/xrCore.h"
#include "xrEffects/Play/Handle.h"

class CPhysicsShellHolder;
class IKinematics;

namespace gore
{
struct Stab
{
    u16 bone{BI_NONE};
    Fvector at{}, out{}; // on the skin, in the space of the bone
    float flow{1.f}; // of what an artery gives
};

class Stabs
{
public:
    explicit Stabs(CPhysicsShellHolder& body) : m_body(body) {}
    ~Stabs();
    Stabs(const Stabs&) = delete;
    Stabs& operator=(const Stabs&) = delete;

    void strike(const Stab& stab);
    // The blade leaves, that way in the world.
    void open(const Stab& stab, const Fvector& pull);
    void update();
    // It has another model.
    void forget();

private:
    struct Open
    {
        Stab stab, jet; // on the clothes, and the way it comes from there
        effects::Handle effect;
        float since, soaks_at;
        u32 soaked{};
        bool pooled{};
    };

    // Of a wound in the world; none when the bone is gone.
    std::optional<Fmatrix> place_of(const Stab& stab) const;
    Stab jet_of(const Stab& stab, const Fmatrix& place, const Fvector& pull) const;
    void soak(const Fmatrix& place, float size, float lower = 0.f) const;

    CPhysicsShellHolder& m_body;
    xr_vector<Open> m_open;
};
} // namespace gore
