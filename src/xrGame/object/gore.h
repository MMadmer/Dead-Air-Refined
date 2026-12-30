// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The dead come apart (docs/dead-air/MODDING.md, "Dismemberment"). Every blow strains the joint next to it; what a limb
// has borne within a moment tears it off once the creature is dead, a corpse as well as one who dies of that blow. The
// limb goes on as an object of its own, which is saved, may be shot and comes apart further.
#pragma once

#include "alife/save_components.h"
#include "Common/world/HitType.h"
#include "object/stabs.h"
#include "xrCore/BoneSet.h"
#include "xrCore/xrCore.h"
#include "xrSound/Sound.h"

#include <array>
#include <functional>

class CPhysicsShell;
class CPhysicsShellHolder;
class CInifile;
class IKinematics;
struct SHit;

// The player's option.
extern int g_gore;

namespace gore
{
// What a blow throws: the momentum a unit of its force has, N s, as that of a bullet and of a charge of buckshot is, and the
// speed no limb goes beyond, m/s.
inline constexpr float MOMENTUM = 4.f, THROWN = 5.f;

// [gore] of the game's configuration.
struct Rules
{
    float strength{4.f}; // the force that tears off a limb of 100 cm2 across
    float heaviest{0.35f}; // the share of a body beyond which a limb of it is a half
    float halves{}; // the strength of what holds the halves against that of a limb as thick; at nought they stay together
    float memory{0.4f}; // seconds in which the living forget half of what a limb has borne
    float volley{1.f}; // how much more tears what strikes a limb in the same instant as something else
    float blast_reach{1.2f}; // metres from the place a blast struck to where half of it is left
    float bleeds{6.f}; // seconds
    u32 pieces{32}; // on a level
    std::array<float, ALife::eHitTypeMax> share{}; // of the power of a hit that goes into tearing, by its type
    // By a part of the name of the bone: what comes off a limb without a joint of its own, and what of it may be several
    // fingers on one bone.
    xr_vector<shared_str> ends, fingers;
    xr_vector<shared_str> bursts, spurts, sounds;
    // The wounds of a blade: the effect of the blood, how long it comes, how much of it out of anything but an artery, and
    // the parts of the names of the bones that have one.
    shared_str stab;
    float stab_bleeds{6.f}; // seconds

    Rules() = default;
    explicit Rules(const CInifile& settings);
};

// What comes off: a bone with all that hangs on it, or, of the fingers that the bone moves together, one.
struct Cut
{
    u16 bone;
    u16 finger{}; // from one; nought for all of the bone

    bool operator==(const Cut&) const = default;
    u16 number() const { return u16(bone | finger << 8); }
    static Cut of(const u16 number) { return {u16(number & 0xff), u16(number >> 8)}; }
};

// Everything that hangs on the bone, and the bone.
BoneSet branch(const IKinematics& model, u16 bone);

// What may come off a body, and how much each limb has borne of late.
class Limbs
{
public:
    struct Limb
    {
        Cut cut;
        u16 on{BI_NONE}; // the limb it hangs on, none for one of the trunk
        bool half{}; // it is a half of the body
        Fvector root{}; // where it begins, in the space of its bone
        std::optional<Fbox> form; // what it takes up there, when it has no joint of its own
        float area; // cm2 where it breaks
        float strength{}; // the force it does not stand
        float borne{};
        float struck_at{-1.f};
        Fvector push{}; // where the blows drove it, each by its force
        float gave_at{-flt_max}; // when it bore too much
        bool gives{}; // that was the death of the body or after it: it waits to be let go

        // The skeleton takes a dying body over some frames after the blow that kills it.
        bool just_gave(const float now) const { return now < gave_at + 0.7f; }
    };

    // A piece of a body has no halves.
    void find(IKinematics& model, const Rules& rules, float toughness, bool halves);
    bool empty() const { return m_limbs.empty(); }
    const xr_vector<Limb>& all() const { return m_limbs; }

    // `at` is the place it struck, in the space of the model as it stands; `luck` gives a number from 0 to 1. A limb of
    // the living forgets what it has borne, one of the dead keeps it.
    void strike(const IKinematics& model, const Rules& rules, const SHit& hit, const Fvector& at, float now, bool alive,
        const std::function<float()>& luck);
    // Whether any limb of a dead body has borne too much. What it bore well before it died is forgotten.
    bool any_gives(float now);
    void forget(const IKinematics& model, const Cut& cut);
    // The limb the bone is a part of, none for one of the trunk.
    const Limb* holding(const IKinematics& model, u16 bone) const;

private:
    void settle(const Rules& rules, float now, bool alive);

    xr_vector<Limb> m_limbs;
    float m_at{};
    bool m_alive{true}; // at m_at
};

// One body, or a piece of one: where it has been cut and what it bears.
class Body final : public SaveComponents::State
{
public:
    Body(CPhysicsShellHolder& object, bool creature);
    ~Body();
    Body(const Body&) = delete;
    Body& operator=(const Body&) = delete;

    // It is flesh: a creature or what has come off one. Any other broken thing is not.
    bool flesh() const { return m_creature || !m_cuts.empty(); }
    // A strong enough blow tears it.
    bool comes_apart();

    void strike(const SHit& hit);
    // Of the impulse of a hit, which is meant for a whole body, what a limb of its weight takes.
    float kick(CPhysicsShell& shell, const SHit& hit);
    // Whether something is to come off now.
    bool gives();
    // Breaks the joints of the limbs that give, but for one that has to wait. True when the shell has anything to split.
    bool tear(CPhysicsShell& shell, const std::function<bool(u16)>& waits = {});
    // That limb has become the piece.
    void part(const Cut& cut, Body& piece);
    // The model is drawn as it is cut.
    void show();
    void bleed();
    Stabs& stabs() { return m_stabs; }
    // It has another model, a whole one.
    void forget();

    void save_state(SaveComponents::Writer& record) const override;
    void load_state(SaveComponents::Reader& record, u16 version) override;

private:
    struct Stump
    {
        Fvector at, out;
        float size; // one for an arm, less for a finger
    };
    struct Parting
    {
        Cut cut;
        Fvector push;
    };

    Stump stump_of(const Cut& cut) const; // in the world
    void open_wound();
    void burst(const Stump& stump, bool loud);
    void stain(const Stump& stump);
    void spurt(const Stump& stump, const xr_vector<shared_str>& effects);
    IKinematics* model() const;

    CPhysicsShellHolder& m_object;
    const bool m_creature;
    float m_toughness{1.f}; // [section] gore_strength of the creature it is or was; nothing tears it at zero
    xr_vector<Cut> m_cuts; // what has come off; of a piece the one of its own first bone is the piece itself
    Limbs m_limbs;
    xr_vector<Parting> m_partings;
    Stabs m_stabs;
    std::optional<float> m_bleeds_until;
    float m_drips_at{};
    float m_kicked{}, m_kicked_at{-1.f}; // the speed the hits of that instant have given to limbs, m/s
};

// What a level keeps of it.
class Scene
{
public:
    Scene();
    ~Scene();

    const Rules& rules() const { return m_rules; }
    ref_sound& sound();
    void add(u16 piece);
    void remove(u16 piece) { std::erase(m_pieces, piece); }
    // Whether a pool has a place of its own there; it takes it.
    bool pools(const Fvector& at);

private:
    Rules m_rules;
    xr_vector<ref_sound> m_sounds;
    xr_vector<u16> m_pieces;
    std::array<Fvector, 16> m_pools;
    size_t m_pooled{}; // ever, the last ones are known
};
} // namespace gore
