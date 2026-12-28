// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The talk with somebody and the hours of a sleep as windows show them. The talk is led by the game's side
// (xrGame/interface/sources/TalkSource.cpp): the window shows what was said and what may be answered, and tells it
// which answer was chosen.
#pragma once

#include "xrInterface/Model/ViewModel.h"

namespace ui
{
// A turn of the talk, or a thing that changed hands in it. It never changes once it is there.
struct TalkLine
{
    u32 number{}; // grows on from talk to talk
    bool mine{}; // the player's words
    shared_str name, text; // of a thing: what happened, and which thing
    // Of a thing alone: the node of the layout it is shown by, its picture and the part of the picture in pixels.
    shared_str look, picture;
    Frect part{}; // nothing: the picture whole

    [[nodiscard]] bool Thing() const { return !look.empty(); }
    [[nodiscard]] u32 key() const { return number; }
    bool operator==(const TalkLine& other) const { return number == other.number; }
};

struct TalkReply
{
    shared_str id, text;
    bool ends{}; // the talk is over with it

    [[nodiscard]] const shared_str& key() const { return id; }
    bool operator==(const TalkReply&) const = default;
};

// Where the button under the replies leads.
enum class TalkDoor : u8
{
    None,
    Trade,
    Repair
};

struct Talk final : Model
{
    Field<u16> partner{*this, u16(-1)}, player{*this, u16(-1)}; // of ui::person()
    Field<TalkDoor> door{*this, TalkDoor::None};
    Field<bool> unbreakable{*this}; // it ends only with a reply that ends it
    Field<bool> voice{*this}; // the partner is only heard: no faces, no history
    Field<bool> covered{*this}; // the trade or the repair lies over it
    List<TalkLine> history{*this};
    List<TalkReply> replies{*this};

    // The window opened and closed.
    Command<> begin, end;
    Command<const shared_str&> say; // the id of a reply
    Command<> trade, repair;
    // What may be answered has to be asked of the game again.
    Command<> refresh;
};
Talk& talk();

// The present minute of the day and how long the player means to sleep.
struct Sleep final : Model
{
    Field<u32> minute{*this};
    Field<int> hours{*this, 1};
};
Sleep& sleep();
} // namespace ui
