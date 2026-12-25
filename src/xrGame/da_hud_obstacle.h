// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Animation/Bone.hpp"
#include "xrEngine/Feel_Touch.h"

class InHands;
class IGameObject;
class IKinematics;
struct attachable_hud_item;

// hud_wall_reaction: 0 off, 1 on (the console and the Game tab of the options).
extern int g_hud_wall_reaction;

// What a firearm in the first-person view does in front of an obstacle: the grip goes back, then the barrel turns up
// about the grip, so that the muzzle stays about where the obstacle is. One object per hud item. The room the weapon
// needs is read from the weapon as it was placed the last frame, without this offset; the wall_* keys of the hud
// section only override it (docs/dead-air/MODDING.md).
class hud_obstacle
{
public:
    void load(const shared_str& hud_sect, IKinematics& model);
    void reset();

    // Whether the item gets the motion. The hud field of view does not change near a wall for such an item.
    [[nodiscard]]
    bool serves(const InHands& item) const;

    // view is the hud matrix before the additions of the item, trans the one after them: the offset goes into trans.
    // aim is 0 at the hip and 1 in the sights, where the offset is gone.
    void apply(const attachable_hud_item& item, const Fmatrix& view, float aim, Fmatrix& trans);

    // Takes a world point of the drawn weapon to where it would be without the offset.
    void undo(Fvector& point) const;

private:
    bool measure(const attachable_hud_item& item);
    [[nodiscard]]
    float overhang(const Fmatrix& view, IGameObject* holder);
    void step(float target, float rate);
    [[nodiscard]]
    bool offset(float depth, Fmatrix& result) const;

    // The keys of the section; a negative one is derived from the weapon.
    bool m_enabled{ true };
    float m_reach_key{ -1.f };
    float m_push_key{ -1.f };
    float m_turn_limit{};
    u16 m_silencer{ BI_NONE };

    // The weapon in the space the hud additions act in: x to the side, y up, z forward from the eye.
    Fvector m_grip{};
    Fvector m_muzzle{};
    float m_reach{};

    // The hud matrix of the last frame without the offset and with it.
    Fmatrix m_free{ Fidentity };
    Fmatrix m_placed{ Fidentity };
    bool m_known{};
    bool m_moved{};

    bool m_contact{};
    u32 m_corner{};
    float m_shot_hold{};

    // The spring: how far the muzzle would be inside the obstacle, and how fast that changes.
    float m_depth{};
    float m_speed{};
};
