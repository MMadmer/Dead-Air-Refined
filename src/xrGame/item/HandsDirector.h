// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Whose the player's hands are. What lies in the slots of the inventory has them whenever nobody else asks. Whoever else
// wants them - a ladder, a seat, a scene of the scripts, the PDA, a beast at his throat - asks for them and is given a
// ticket. Of all who ask for a hand the strongest has it; the others wait behind with all that is theirs and have it back
// when the stronger one has gone, in whatever order they came and go.
//
// To ask is also to say which slots stay shut meanwhile. Nothing is taken out of a slot for that: the inventory lowers what
// it holds up and raises it again by itself (CInventory::FollowHands), and so does the item of the left hand.
#pragma once

#include "xrCommon/xr_vector.h"

namespace hands
{
// From the weakest to the strongest; of two alike the one who came later.
enum class Owner : u8
{
    Items, // what lies in the slots: it never asks
    Script, // a script keeps the weapon away
    Load, // something is dragged along
    Ladder,
    Seat,
    Held, // a scene that stands until it is ended
    Pda,
    Scene, // a scene with an end of its own
    Beast, // a creature has got hold of the player
    Parkour, // on the edge he climbs over
    Roll, // over the ground after a fall
    Faint, // he loses consciousness, or dies
    Count,
};
pcstr name_of(Owner owner);

enum Hand : u8
{
    None = 0,
    Right = 1,
    Left = 2,
    Both = Right | Left,
};

constexpr u16 every_slot = u16(-1);

// Somebody who shows something in the hands, and so has to know when they are his. He may ask and yield in answer.
class Guest
{
public:
    virtual void hands_given() = 0;
    virtual void hands_taken() = 0;

protected:
    ~Guest() = default;
};

struct Request
{
    Owner owner{Owner::Script};
    u8 hands{Both}; // None: the hands stay with whoever has them, only slots are shut
    u16 slots{every_slot}; // a bit for each slot that stays shut
    bool left_item{}; // what is held in the left hand goes away as well
    bool at_once{}; // there is no time to lower anything
    Guest* guest{};
};

class Director
{
public:
    // Tickets are never given twice, 0 is none. One that is not known any more changes nothing.
    u32 ask(const Request& request);
    void yield(u32 ticket);
    void yield_all(Owner owner);
    // The latest of that owner's requests let go of these slots; one that is left without any is over.
    void open_slots(Owner owner, u16 slots);
    // He is somebody else from now on: a scene that had an end stands until it is told to go.
    void change(u32 ticket, Owner owner);
    void clear();
    // Tells the guests whose hands have changed: first those who lose them, then those who get them.
    void settle();

    // All the hands he asked for are his.
    [[nodiscard]] bool has(u32 ticket) const;
    [[nodiscard]] Owner holder(Hand hand) const;
    [[nodiscard]] bool is_shut(u16 slot) const;
    [[nodiscard]] bool left_item_shut() const;
    [[nodiscard]] bool at_once() const;
    [[nodiscard]] u32 count(Owner owner) const;
    // Another number after every change.
    [[nodiscard]] u32 revision() const { return m_revision; }

private:
    struct Standing
    {
        Request request;
        u32 ticket{};
        bool told_given{};
    };

    [[nodiscard]] const Standing* find(u32 ticket) const;
    [[nodiscard]] const Standing* strongest(Hand hand) const;
    [[nodiscard]] bool has(const Standing& one) const;
    bool tell_one(bool given);

    xr_vector<Standing> m_standing; // in the order they came
    u32 m_revision{1};
    u32 m_settled{};
};
} // namespace hands
