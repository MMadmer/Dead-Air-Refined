// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a person is seen to hold and where it points. He looks at a point; the barrel is brought to it by the turns of the
// sight, and until the shown one is there he does not fire.
#pragma once

#include "base/combat/WeaponMount.h"
#include "creature/barrel.h"

class CAI_Stalker;
class CInventoryItem;
class CWeapon;

class PersonArms
{
public:
    explicit PersonArms(CAI_Stalker& owner) : m_owner(owner) {}

    void reset();

    // How far from the eyes the point he looks at is.
    void looks_at(float distance) { m_distance = distance; }

    // On the thread of the game, before the turns of the sight of a frame are made: the shown pose is held against the look it
    // was made for. `turns`: the sight turns his body for the look, and takes turn() on top of it.
    void follow(float seconds, bool turns);

    // Whatever he fires may be fired from the shown pose. What has no barrel is led by the eyes, and what a clip of a scene or
    // of a cover holds by the clip.
    [[nodiscard]] bool ready() const { return m_ready; }
    // The line of a round along the shown barrel, brought to the point he looks at. False when the eyes lead instead.
    bool line(combat::Line& round) const;

    // What is thrown leaves the hand in this frame, or has been due to.
    [[nodiscard]] bool lets_go() const { return m_lets_go; }
    [[nodiscard]] Fvector hand() const;

    // The barrel does not come to the point by the turns alone.
    [[nodiscard]] bool aims_in_vain() const { return m_hold == Hold::Barrel && m_patience.lost(); }
    // Something stands in the way of the muzzle for so long that he has to take another place or another pose.
    [[nodiscard]] bool hindered() const { return m_hindered > .7f; }
    [[nodiscard]] const barrel::Angles& turn() const { return m_laying.turn(); }

    // He is hit, as hard as a share of what he stands on his feet; and how much of his hold of the weapon that has taken.
    void struck(float force) { m_shake.struck(force); }
    [[nodiscard]] float shaken() const { return m_shake.share(); }

    // A clip of a script, of a cover or of a seat holds the whole body.
    [[nodiscard]] bool staged() const;
    // On the thread of the game: whether a round gets through between two points. Who stands there does not count: that is the
    // matter of those that ask whom he would hit.
    [[nodiscard]] bool free_way(const Fvector& from, const Fvector& to) const;

private:
    enum class Hold : u8
    {
        Eyes, // nothing with a barrel, or one no clip brings to the point
        Scene, // the clip of a scene aims
        Down, // a weapon on the back, on its way there or from there, or in the middle of a reload
        Barrel,
    };
    struct Shown
    {
        Fvector muzzle, grip, along;
    };

    [[nodiscard]] Hold hold_of(CWeapon* weapon) const;
    [[nodiscard]] static Shown shown_by(const CWeapon& weapon);
    [[nodiscard]] Fvector sighted() const;
    [[nodiscard]] bool wants_to_fire(bool& aims) const;
    // Whom he would not hurt stands where the barrel points.
    [[nodiscard]] bool friend_ahead(const Shown& shown) const;
    void note_shake(float off, float cone, float seconds);
    void watch_muzzle(const Shown& shown, const Fvector& wanted, float seconds);
    void follow_throw(CInventoryItem* item, float seconds);

    CAI_Stalker& m_owner;
    barrel::Laying m_laying;
    barrel::Patience m_patience;
    barrel::Swing m_swing;
    barrel::Shake m_shake;
    // Since he was struck: how far the barrel has gone from the point, for how long it has been off it.
    float m_thrown{}, m_astray{};
    float m_distance{1000.f};
    float m_reach{barrel::still_reach};
    float m_frame{}; // the seconds of the last frame: those between the last two poses
    float m_next_watch{};
    float m_hindered{}; // seconds
    u16 m_item{u16(-1)};
    Hold m_hold{Hold::Eyes};
    bool m_ready{};
    bool m_lets_go{};
    bool m_walled{}; // between the chest and the muzzle
    bool m_covered{}; // right before the muzzle
};
