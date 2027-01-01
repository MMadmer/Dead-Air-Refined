// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How each intent of the life is carried out. life_game.cpp has compared the object, its section, the serial and the
// generation before it calls here, and has made sure that no script has given the squad an order meanwhile; what else
// may have changed is asked by the one who does it. All on the primary thread.
#pragma once

#include "alife/life_view.h"

#include "xrLife/Facts.h"
#include "xrLife/Intents.h"

class CSE_ALifeDynamicObject;

namespace LifeCarry
{
enum class Carried : u8
{
    Done,
    Later, // not now: tried again next frame, and told void after two minutes of play; a better kit waits on
    Void   // it holds no longer: life_game tells fact::Void
};

struct Order
{
    const life::Intent& intent;
    CSE_ALifeDynamicObject* object; // null for what is about nobody
    const LifeView::World& world;
};

// life_squads.cpp
Carried Carry(const Order& order, const life::intent::Go& what);
Carried Carry(const Order& order, const life::intent::Stand& what);
Carried Carry(const Order& order, const life::intent::Arrive& what);
Carried Carry(const Order& order, const life::intent::Ask& what);
Carried Carry(const Order& order, const life::intent::Leave& what);
Carried Carry(const Order& order, const life::intent::Merge& what);
Carried Carry(const Order& order, const life::intent::Move& what);
Carried Carry(const Order& order, const life::intent::Join& what);
// life_births.cpp
Carried Carry(const Order& order, const life::intent::Bear& what);
Carried Carry(const Order& order, const life::intent::AskLines& what);
Carried Carry(const Order& order, const life::intent::Own& what);
Carried Carry(const Order& order, const life::intent::Relate& what);
// life_day.cpp
Carried Carry(const Order& order, const life::intent::Do& what);
// life_bodies.cpp
Carried Carry(const Order& order, const life::intent::Die& what);
Carried Carry(const Order& order, const life::intent::Hurt& what);
Carried Carry(const Order& order, const life::intent::Turn& what);
Carried Carry(const Order& order, const life::intent::Rise& what);
Carried Carry(const Order& order, const life::intent::Purse& what);
Carried Carry(const Order& order, const life::intent::Thin& what);
// life_acts.cpp
Carried Carry(const Order& order, const life::intent::Perform& what);
Carried Carry(const Order& order, const life::intent::Heard& what);
// life_zone.cpp
Carried Carry(const Order& order, const life::intent::Wave& what);
Carried Carry(const Order& order, const life::intent::AgeShown& what);
// life_goods.cpp
Carried Carry(const Order& order, const life::intent::Stocked& what);
Carried Carry(const Order& order, const life::intent::Supply& what);
// life_air.cpp
Carried Carry(const Order& order, const life::intent::Say& what);
// life_word.cpp
Carried Carry(const Order& order, const life::intent::OfferMade& what);
Carried Carry(const Order& order, const life::intent::OfferOver& what);
} // namespace LifeCarry

// life_bodies.cpp
namespace LifeBodies
{
void WhoSaw(life::fact::Fell& fell); // the people of the level who have the fallen in their sight
} // namespace LifeBodies

// life_goods.cpp
namespace LifeGoods
{
// The section of the dearest thing of a kind somebody has with him beside what he needs himself; empty: he has none.
shared_str DearestOf(u16 owner, u32 good);
int KindOf(pcstr section); // of the goods; -1: none of them
} // namespace LifeGoods

// What these files do beside, each once a frame within the share: called by life_game.cpp in this order while there is
// a life. `spent` tells whether the share is used up.
namespace LifeTurns
{
using Spent = bool (*)();
// Fields of the scripts that differ from what was published; foreign goals
void Squads(const LifeView::World& world, Spent spent);
void Births(const LifeView::World& world, Spent spent);
void Day(const LifeView::World& world, Spent spent);    // jobs the scripts chose, on the player's level
void Bodies(const LifeView::World& world, Spent spent); // the order of saved bodies
void Acts(const LifeView::World& world, Spent spent);
void Zone(const LifeView::World& world, Spent spent);   // the emission as the scripts have it
void Goods(const LifeView::World& world, Spent spent);  // what the player bought and sold
void Word(const LifeView::World& world, Spent spent);
void Air(const LifeView::World& world, Spent spent);    // lines that wait until the player has an ear for them

// life_births.cpp: what only the scripts can say of the places and of the communities, for the census of a composition
// or of a load (LifeFacts::Census tells who is there): fact::Owner, fact::Lines and fact::Relations. Every pair of
// communities is told of: the game keeps the relations and saves them, and the life has only what it was told. Every
// terrain is asked at once: behind the loading screen alone.
void CensusOfPlaces(const LifeView::World& world, life::Time now, xr_vector<life::Fact>& facts);

// A life begins or ends: the scripts of the life are up, or what was remembered goes.
void Begin(const LifeView::World& world);
void End();
} // namespace LifeTurns
