// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the first-person hands hold and show: an item of the inventory (CHudItem), or a thing that is none, like the PDA.
// The hands (player_hud) know it by these words alone.
#pragma once

#include "base/actor_defs.h"

class CActor;

class CHudItem;
class IPlayer;
class IRenderable;

class InHands
{
public:
    // The section of its model, of its seat in the hands and of its motions.
    virtual const shared_str& HudSection() const = 0;
    // The item of the inventory it is.
    virtual CHudItem* cast_hud_item() { return nullptr; }
    // Whose hands they are; null when they are not a player's.
    virtual IPlayer* HoldingActor() const = 0;
    // Who hears that its model was drawn in those hands.
    virtual IRenderable& DrawnAs(IRenderable& hands) { return hands; }

    virtual void on_a_hud_attach() {}
    virtual void on_b_hud_detach() {}
    // The hands stand as somebody else has left them: at rest it lays its idle on them again. A clip on the way to the
    // idle is cut for it, or goes on.
    virtual void RestHands(bool cut_clip) = 0;
    virtual void OnMovementChanged(ACTOR_DEFS::EMoveCommand cmd) = 0;

    // Which of the offsets of its section moves the hands: 0 - none, 1 - the aim's, 2 - the grenade launcher's.
    virtual u8 GetCurrentHudOffsetIdx() { return 0; }
    virtual void UpdateHudAdditonal(Fmatrix& /*hands*/) {}
    // 0 at the hip, 1 raised to aim (a weapon's zoom rotation); what fades the lean offset out.
    virtual float GetHudAimFactor() const { return 0.f; }
    // The hands come after a turn of the view, by the hip's numbers at 1 and by the aim's at 0.
    virtual bool HudInertion() const { return true; }
    virtual float GetInertionFactor() { return 1.f; }
    virtual float GetInertionPowerFactor() { return 1.f; }
    // Whether an obstacle in front of the eye pushes the item back and turns it (da_hud_obstacle.h): firearms.
    virtual bool HudMeetsObstacles() const { return false; }
    // The item fires now, so its muzzle has to stay near the line of fire.
    virtual bool HudShoots() const { return false; }

    virtual bool need_renderable() { return true; }
    virtual bool render_item_3d_ui_query() { return false; }
    virtual void render_item_3d_ui() {}

protected:
    ~InHands() = default;
};
