// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "limb_holds.h"
#include "seats/ControlPace.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/xrCore.h"
#include "xrCore/xrstring.h"
#include "xrEngine/Feel_Touch.h"

class CInifile;

enum class SeatRole : u8
{
    Driver, // moves the object, where its host drives
    Gunner, // aims and fires a weapon of it
    Passenger,
};
pcstr word_of(SeatRole role); // in a section and for scripts

// What a seat is, as its section says it (docs/dead-air/MODDING.md, "Seats"). The class of the object and its model
// give the values first, the section has the last word.
struct SeatDef
{
    enum View : u8
    {
        First, // through the eyes of the one who sits
        Chase, // from behind, turning with the object
        Free, // around the object
        Views,
    };

    SeatRole role{SeatRole::Passenger};
    shared_str turret; // the weapon of a gunner, a section of the object's `turrets`; empty: the first nobody names

    // Where one sits: a bone of the model, or its origin, and the place from there. Without a place he stays where he
    // stands.
    bool placed{};
    shared_str bone;
    Fvector offset{};
    Fvector angle{}; // heading, pitch, bank, radians
    bool shown{true}; // the one who sits is seen from the outside
    // Motions of a body in the seat: of each list the first one its model has. The sides are for controls that turn.
    enum Pose : u8
    {
        Straight,
        Left,
        Right,
        Poses,
    };
    xr_vector<shared_str> poses[Poses];

    // Where a hand or a foot is whatever the motion says: its bone in the frame of a bone of the object, of the steering
    // wheel or of a pedal, and it goes with that one. Without a bone it is where the motion has it.
    struct Anchor
    {
        shared_str bone;
        Fvector offset{};
        Fvector angle{}; // heading, pitch, bank, radians
        bool turned{}; // the angle is said; else the limb is turned as the motion has it
    };
    Anchor anchors[LimbHolds::Limbs];

    ControlPace pace;
    float damage_share{1.f}; // so much of a hit on the one who sits comes through to him

    bool allow_weapon{}; // the hands stay free for what they carry
    bool hands_in_view{}; // the first view is that of his head: what comes into his hands even so, the PDA, is seen there
    bool lock_enter{};
    bool lock_exit{};
    shared_str hint; // what the player is told when he looks at the object

    shared_str cameras[Views]; // the sections of the views there are; one that is empty is not offered
    shared_str camera_bone; // the point the views are made around lies in the frame of this bone, else of the object
    Fvector camera_pos{};
    Fvector camera_angle{};
    bool view_lags{}; // the first view follows a turn of the object smoothly

    xr_vector<Fvector> exits; // where one gets out, in the frame of the object, the best first

    void read(const CInifile& config, pcstr section);

    // Whether he sees his hands in the first view.
    [[nodiscard]] bool shows_hands() const { return allow_weapon || hands_in_view; }
};
