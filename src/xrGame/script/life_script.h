// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The life of the world for the scripts of modules: the table xms.life and its callbacks (docs/dead-air/MODDING.md,
// "The life of the world"). Whatever is asked is answered out of the state that was published last, as a table of
// copies; whatever is said becomes a fact, and is kept with the name of whoever said it.
#pragma once

#include "xrLife/Rules.h"
#include "xrLife/State.h"

struct lua_State;

namespace LifeScript
{
// The table and the names of the callbacks, before the first script of a module runs. The table xms is made when
// there is none.
void Enter(lua_State* L);

// The line of the frame: tells the scripts that listen what the last published state brought, a small share a frame,
// and gives back what an owner left behind who is no more.
void Tell();

// Who holds the speed of the Zone; empty when it is the player's to choose.
[[nodiscard]] const xr_string& SpeedOwner();
// Who gave the squad its order, and what for; null when nobody did.
struct OrderOf
{
    xr_string owner, purpose;
};
[[nodiscard]] const OrderOf* Order(u32 company); // its key
// What modules wish people would rather do, for the next step of the life.
[[nodiscard]] xr_vector<life::Wish> Wishes();
// By whom and why somebody is kept and a place is claimed, in one line; empty when nobody does.
[[nodiscard]] xr_string Kept(life::Serial who);
[[nodiscard]] xr_string Claimed(const xr_string& terrain);

// ---- names of the mechanism that Names.h of the core has not --------------------------------------------------------
constexpr pcstr freedoms[]{"free", "household", "tethered", "fixed"};
static_assert(std::size(freedoms) == size_t(life::Freedom::Fixed) + 1);

constexpr pcstr ways[]{"stays", "walks", "fights", "gone"};
static_assert(std::size(ways) == size_t(life::Way::Gone) + 1);

constexpr pcstr reasons[]{
    "base", "mark", "need", "hour", "character", "dream", "road", "risk", "room", "fresh", "habit"};
static_assert(std::size(reasons) == size_t(life::Reason::Habit) + 1);

constexpr pcstr causes[]{"unknown", "person", "beast", "hazard", "field", "wound", "script", "player"};
static_assert(std::size(causes) == size_t(life::Cause::Player) + 1);

constexpr pcstr urgencies[]{"order", "danger", "role", "rota", "need", "wish"};
static_assert(std::size(urgencies) == size_t(life::Urgency::Wish) + 1);

constexpr pcstr stages[]{"raid", "muster", "march", "assault", "rest"};
static_assert(std::size(stages) == size_t(life::WarStage::Rest) + 1);

constexpr pcstr seats[]{"bed", "fire", "post", "walk", "lookout", "counter", "bench", "shelter", "field", "ground"};
static_assert(std::size(seats) == size_t(life::SeatKind::Count));

constexpr pcstr pairs[]{"own", "neutral", "prey", "war", "blood"};
static_assert(std::size(pairs) == size_t(life::PairKind::Blood) + 1);
} // namespace LifeScript
