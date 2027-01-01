// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Goods and money (docs/dead-air/LIFE.md, 13): what the life counts becomes things where the
// player is, and things become counts where he is not. The shelf of a trader and its prices ask for the index of supply
// themselves (item/InventoryOwner.cpp, creature/trade_session.cpp).
#include "pch_script.h"

#include "run/life_carry.h"
#include "run/life_lua.h"

#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/held_things.h"
#include "alife/life_facts.h"
#include "alife/life_view.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"
#include "base/game_event.h"
#include "base/trade_terms.h"
#include "base/xrMessages.h"
#include "item/Inventory.h"
#include "item/InventoryOwner.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/script_game_object.h"
#include "script/script_ini_file.h"

#include "xrLife/Names.h"

#include "xrCommon/xr_map.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace LifeGoods
{
namespace
{
constexpr u32 kinds_of_loads = 4; // life::Load
using Counts = std::array<s32, kinds_of_loads>;

struct Having
{
    u32 people, gone_every, things_come, things_change, most_made, shelf_every, field_again;
    float field_reach;

    void Read(const Tuning::Section& in)
    {
        in(people, "people", 1);
        in(gone_every, "gone_every", 1);
        in(things_come, "things_come");
        in(things_change, "things_change");
        in(most_made, "most_made");
        in(shelf_every, "shelf_every");
        in(field_again, "field_again");
        in(field_reach, "field_reach");
    }
};
const Tuning::Table<Having> g_having{"engine_life_goods"};

struct Bag // of a person, by the number of his object
{
    life::Serial serial = life::nobody;
    Counts counts{};      // as the life has them
    Counts rest{};        // what no thing can stand for: owed to him, or below 0 a thing too many
    life::Time told = 0;  // the counts were told then: a state that is no later does not know of them
    u32 online_since = 0; // Device.dwTimeGlobal, 0 he is far away
    u32 inventory = 0;    // the revision of his inventory that was looked at; 0 none
    u32 count_at = 0;     // his things change until then; 0 they are counted
};

struct Field // of the player's level
{
    life::Index place = life::none;
    s32 shown = -1;      // artefacts that lie there; -1 nobody looked
    life::Time told = 0; // somebody found one there then
    u32 look_at = 0;     // Device.dwTimeGlobal
};

struct Offer // what people trade by their list, for how much
{
    shared_str section;
    s32 cost = 0;
};

struct Thing
{
    CSE_ALifeDynamicObject* object = nullptr;
    life::Load load = life::Load::Valuables;
    s32 count = 0;
    bool own = false; // the best of its slot: he needs it himself
};

struct Made
{
    shared_str section;
    s32 count = 0;
};

std::weak_ptr<const life::Map> s_life; // of which all below is
xr_map<u16, Bag> s_bags;
xr_vector<Field> s_fields;
xr_vector<Offer> s_artefacts; // on offer, the cheap first
size_t s_next_person = 0, s_next_field = 0;
u16 s_last_bag = 0;
u32 s_shelf_at = 0;

CALifeSimulator* simulator() { return const_cast<CALifeSimulator*>(ai().get_alife()); }

CSE_ALifeDynamicObject* thing_of(const u16 object)
{
    const CALifeSimulator* const alife = ai().get_alife();
    return alife ? alife->objects().object(object, true) : nullptr;
}

CInventoryOwner* owner_of(const u16 object)
{
    return g_pGameLevel ? smart_cast<CInventoryOwner*>(Level().Objects.net_Find(object)) : nullptr;
}

// Behind a counter there is a shelf and no bag.
bool serves(const life::Person* const person) { return !person || person->marks & life::Marks::Service; }

// ---- things and counts ----------------------------------------------------------------------------------------------

constexpr life::Load load_of(const u8 kind)
{
    switch (kind)
    {
    case life::Goods::Meals: return life::Load::Meals;
    case life::Goods::Dressings: return life::Load::Dressings;
    case life::Goods::Rounds: return life::Load::Rounds;
    default: return life::Load::Valuables;
    }
}

// What somebody has, and what lies in the containers among it.
xr_vector<Thing> goods_of(CSE_ALifeDynamicObject& owner)
{
    xr_vector<Thing> things;
    const TradeGoods* const goods = trade_goods();
    if (!goods)
        return things;

    xr_map<s32, size_t> best; // of a slot
    for (const auto& [object, holder] : things_of(ai().get_alife()->objects(), owner))
    {
        const auto* const item = smart_cast<CSE_ALifeInventoryItem*>(object);
        const u8 kind = item ? goods->kind_of(object->s_name) : TradeGoods::no_kind;
        if (kind == TradeGoods::no_kind || READ_IF_EXISTS(pSettings, r_bool, object->s_name, "quest_item", false) ||
            CInventoryOwner::is_kept(*object))
            continue;

        Thing thing{object, load_of(kind), 1};
        if (const auto* const ammo = smart_cast<CSE_ALifeItemAmmo*>(object); ammo && thing.load == life::Load::Rounds)
            thing.count = ammo->a_elapsed;
        else if (thing.load == life::Load::Valuables)
            thing.count = std::max(s32(float(item->m_dwCost) * item->m_fCondition / 10.f), 1);
        things.push_back(thing);

        const s32 slot = READ_IF_EXISTS(pSettings, r_s32, object->s_name, "slot", -1);
        if (slot < 0 || (kind != life::Goods::Arms && kind != life::Goods::Kit) || holder != &owner)
            continue;
        const auto [known, first] = best.try_emplace(slot, things.size() - 1);
        if (!first && things[known->second].count < thing.count)
            known->second = things.size() - 1;
    }
    for (const auto& [slot, thing] : best)
        things[thing].own = true;
    return things;
}

Counts counted(const xr_vector<Thing>& things)
{
    Counts counts{};
    for (const Thing& thing : things)
        if (!thing.own)
            counts[u32(thing.load)] += thing.count;
    return counts;
}

Counts counts_in(const life::Past& past)
{
    Counts counts{};
    for (u32 load = 0; load < counts.size(); ++load)
        counts[load] = s32(life::carried(past, life::Load(load)));
    return counts;
}

// The box of rounds for the dearest gun he uses.
std::optional<Made> rounds_for(const xr_vector<Thing>& things)
{
    const Thing* gun = nullptr;
    for (const Thing& thing : things)
        if (thing.own && pSettings->line_exist(thing.object->s_name.c_str(), "ammo_class") &&
            (!gun || gun->count < thing.count))
            gun = &thing;
    if (!gun)
        return std::nullopt;
    string256 box;
    _GetItem(pSettings->r_string(gun->object->s_name, "ammo_class"), 0, box);
    const s32 size = pSettings->section_exist(box) ? READ_IF_EXISTS(pSettings, r_s32, box, "box_size", 0) : 0;
    if (size <= 0)
        return std::nullopt;
    return Made{box, size};
}

xr_vector<const Offer*> artefacts_for(const s32 lacks)
{
    xr_vector<const Offer*> fitting;
    for (const Offer& offer : s_artefacts)
        if (offer.cost / 10 > 0 && offer.cost / 10 <= lacks)
            fitting.push_back(&offer);
    return fitting;
}

// Something for so much of a load at most; nothing when all there is would be too much.
std::optional<Made> something(const xr_vector<Thing>& things, const life::Load load, const s32 lacks)
{
    switch (load)
    {
    // Food and dressings are those the tables of the base game gave him: the life counts them and makes none.
    case life::Load::Meals:
    case life::Load::Dressings: return std::nullopt;
    case life::Load::Rounds:
    {
        std::optional<Made> box = rounds_for(things);
        if (box && box->count > lacks)
            box.reset();
        return box;
    }
    case life::Load::Valuables:
    {
        xr_vector<const Offer*> fitting = artefacts_for(lacks);
        if (fitting.empty())
            return std::nullopt;
        const Offer& offer = *Random.pick(fitting);
        return Made{offer.section, offer.cost / 10};
    }
    }
    return std::nullopt;
}

// Whether the thing may go for so much of a load too many. What lies in a container would go with it.
bool may_go(const Thing& thing, const life::Load load, const s32 too_many)
{
    return !thing.own && thing.load == load && thing.count <= too_many && thing.object->children.empty();
}

// The rest of somebody whose things hold already: what the life counts beside them, as far as no thing can stand for it.
// More than that is not owed: the life has yet to hear of his things.
s32 rest_of(const xr_vector<Thing>& things, const life::Load load, const s32 lacks)
{
    bool stands = false;
    if (lacks < 0)
        stands = std::ranges::any_of(things, [&](const Thing& thing) { return may_go(thing, load, -lacks); });
    else if (load == life::Load::Meals || load == life::Load::Dressings)
        stands = true;
    else if (load == life::Load::Rounds)
    {
        const std::optional<Made> box = rounds_for(things);
        stands = box && box->count <= lacks;
    }
    else
        stands = !artefacts_for(lacks).empty();
    return stands ? 0 : lacks;
}

void make(const CSE_ALifeDynamicObject& owner, const shared_str& section)
{
    if (owner.m_bOnline)
        Level().spawn_item(section.c_str(), owner.o_Position, owner.m_tNodeID, owner.ID, false);
    else
        simulator()->spawn_item(section.c_str(), owner.o_Position, owner.m_tNodeID, owner.m_tGraphID, owner.ID);
}

void take_away(CSE_ALifeDynamicObject& thing)
{
    if (!thing.m_bOnline)
        simulator()->release(&thing, true);
    else if (IGameObject* const object = Level().Objects.net_Find(thing.ID))
        object->DestroyObject();
}

// Makes and takes away things until they are as many as wanted; the bag remembers what no thing stands for.
void settle(CSE_ALifeDynamicObject& owner, const Counts& wanted, Bag& bag)
{
    xr_vector<Thing> things = goods_of(owner);
    std::ranges::stable_sort(things, std::ranges::greater{}, &Thing::count);
    const Counts there = counted(things);
    for (u32 load = 0; load < wanted.size(); ++load)
    {
        s32 lacks = wanted[load] - there[load];
        for (u32 made = 0; made < g_having->most_made && lacks > 0; ++made)
        {
            const std::optional<Made> thing = something(things, life::Load(load), lacks);
            if (!thing)
                break;
            make(owner, thing->section);
            lacks -= thing->count;
        }
        for (Thing& thing : things)
        {
            if (lacks >= 0)
                break;
            if (!may_go(thing, life::Load(load), -lacks))
                continue;
            lacks += thing.count;
            take_away(*thing.object);
        }
        bag.rest[load] = lacks;
    }
}

void tell(const u16 object, const Counts& counts, Bag& bag)
{
    life::Past packed;
    for (u32 load = 0; load < counts.size(); ++load)
    {
        bag.counts[load] = std::clamp(counts[load], 0, 0xffff);
        life::carry(packed, life::Load(load), u32(bag.counts[load]));
    }
    life::fact::Carries fact;
    fact.object = object;
    std::ranges::copy(packed.loads, fact.loads);
    LifeFacts::Tell(fact);
    bag.told = LifeView::Moment();
}

Counts sum(Counts counts, const Counts& other)
{
    for (u32 load = 0; load < counts.size(); ++load)
        counts[load] += other[load];
    return counts;
}

// ---- people ---------------------------------------------------------------------------------------------------------

constexpr std::array of_the_tables{life::Load::Meals, life::Load::Dressings};

Counts as_given(CSE_ALifeDynamicObject& owner, Counts wanted)
{
    const Counts there = counted(goods_of(owner));
    for (const life::Load load : of_the_tables)
        wanted[u32(load)] = std::min(wanted[u32(load)], there[u32(load)]);
    return wanted;
}

void look_at_far(CSE_ALifeHumanAbstract& human, const Counts& of_the_life, const life::Time now, Bag& bag)
{
    bag.online_since = bag.inventory = bag.count_at = 0;
    if (!human.m_flags.test(CSE_ALifeObject::flThingsHold))
    {
        if (now > bag.told)
            bag.counts = of_the_life;
        return;
    }

    // His things held until he left. Who has never been near the player keeps what the life gave him where he has none.
    Counts counts = sum(counted(goods_of(human)), bag.rest);
    if (human.client_data.empty())
        for (u32 load = 0; load < counts.size(); ++load)
            counts[load] = counts[load] > 0 ? counts[load] : of_the_life[load];
    tell(human.ID, counts, bag);
    human.m_flags.set(CSE_ALifeObject::flThingsHold, false);
}

// True when the counts have just become his things.
bool look_at_near(CSE_ALifeHumanAbstract& human, const Counts& of_the_life, const life::Time now, Bag& bag)
{
    CInventoryOwner* const owner = owner_of(human.ID);
    const CEntity* const body = smart_cast<CEntity*>(owner);
    if (!owner || !body)
        return false;
    const u32 clock = Device.dwTimeGlobal;
    if (!bag.online_since)
        bag.online_since = std::max(clock, 1u);
    if (clock < bag.online_since + g_having->things_come || now <= bag.told || owner->IsTrading())
        return false;

    if (!human.m_flags.test(CSE_ALifeObject::flThingsHold))
    {
        // Of these he keeps what he has, whatever the life has counted.
        Counts his = of_the_life;
        const Counts there = counted(goods_of(human));
        for (const life::Load load : of_the_tables)
            his[u32(load)] = there[u32(load)];
        settle(human, his, bag);
        tell(human.ID, his, bag);
        human.m_flags.set(CSE_ALifeObject::flThingsHold, true);
        return true;
    }
    if (const u32 inventory = owner->inventory().Revision(); bag.inventory != inventory)
    {
        bag.inventory = inventory;
        bag.count_at = clock + g_having->things_change;
    }
    if (bag.counts != of_the_life)
    {
        // Somebody gave him something, or he dressed a wound: his things follow by the difference.
        Counts wanted = sum(counted(goods_of(human)), bag.rest);
        for (u32 load = 0; load < wanted.size(); ++load)
            wanted[load] = std::max(wanted[load] + of_the_life[load] - bag.counts[load], 0);
        settle(human, as_given(human, wanted), bag);
        bag.counts = of_the_life;
        if (bag.count_at)
            bag.count_at = clock + g_having->things_change;
    }
    else if (bag.count_at && clock >= bag.count_at)
    {
        // They have changed hands, and the last of them has come.
        bag.count_at = 0;
        tell(human.ID, sum(counted(goods_of(human)), bag.rest), bag);
        LifeFacts::Tell(life::fact::Body{
            .object = human.ID,
            .health = u8(std::clamp(body->GetfHealth() * 100.f, 0.f, 100.f)),
        });
    }
    return false;
}

void look_at_person(const LifeView::World& world)
{
    const life::State& state = *world.state;
    if (state.people.empty())
        return;
    const size_t index = s_next_person % state.people.size();
    s_next_person = index + 1;
    const life::Person& person = state.people[index];
    if (!person.alive() || person.object == 0xffff)
        return;
    const auto& communities = world.rules->communities;
    const bool needs = person.community < communities.size() && communities[person.community].needs;
    // Who stands behind a counter has a shelf, the things of a story are left to it, and who needs nothing has what the
    // base game gives him.
    if (!needs || serves(&person) || person.freedom == life::Freedom::Fixed)
    {
        s_bags.erase(person.object);
        return;
    }
    auto* const human = smart_cast<CSE_ALifeHumanAbstract*>(thing_of(person.object));
    if (!human || !human->g_Alive())
        return;

    const Counts counts = counts_in(state.pasts[index]);
    const auto [known, first] = s_bags.try_emplace(person.object);
    Bag& bag = known->second;
    if (first || bag.serial != person.serial)
    {
        bag = {.serial = person.serial, .counts = counts};
        // One the player has near him already: his things hold, and what he has none of the life says.
        if (human->m_bOnline && human->m_flags.test(CSE_ALifeObject::flThingsHold))
        {
            const xr_vector<Thing> things = goods_of(*human);
            const Counts there = counted(things);
            for (const life::Load load :
                {life::Load::Meals, life::Load::Dressings, life::Load::Rounds, life::Load::Valuables})
            {
                const u32 row = u32(load);
                if (there[row] || load == life::Load::Valuables)
                    bag.rest[row] = rest_of(things, load, counts[row] - there[row]);
                else
                    bag.counts[row] = 0;
            }
        }
    }
    if (!human->m_bOnline)
        look_at_far(*human, counts, state.now, bag);
    else if (look_at_near(*human, counts, state.now, bag))
    {
        // Who has nothing to shoot goes to a trader first.
        if (!counts[u32(life::Load::Rounds)])
            LifeLua::Do("dead_air_x64_life_goods.lacks", person.object);
    }
}

// Who is no more in the life: what he had far away lies on his body.
void look_at_gone(const LifeView::World& world)
{
    auto next = s_bags.upper_bound(s_last_bag);
    if (next == s_bags.end())
        next = s_bags.begin();
    if (next == s_bags.end())
        return;
    const u16 object = next->first;
    Bag& bag = next->second;
    s_last_bag = object;
    if (world.state->person_of(object) != life::none)
        return;

    auto* const human = smart_cast<CSE_ALifeHumanAbstract*>(thing_of(object));
    if (human && (human->g_Alive() || (human->m_bOnline && !owner_of(object))))
        return;
    if (human && !human->m_flags.test(CSE_ALifeObject::flThingsHold))
    {
        settle(*human, as_given(*human, bag.counts), bag);
        human->m_flags.set(CSE_ALifeObject::flThingsHold, true);
    }
    s_bags.erase(next);
}

// ---- fields ---------------------------------------------------------------------------------------------------------

// Off the player's level a field is a count and nothing else; here its artefacts lie in the anomalous zones.
void look_at_field(const LifeView::World& world)
{
    if (s_fields.empty())
        return;
    Field& field = s_fields[s_next_field++ % s_fields.size()];
    const s32 wanted = world.state->places[field.place].stock / 10;
    if (Device.dwTimeGlobal < field.look_at || world.state->now <= field.told || wanted == field.shown)
        return;
    field.shown = s32(LifeLua::Number("dead_air_x64_life_goods.field", -1, field.place, wanted));
    if (field.shown != wanted)
        field.look_at = Device.dwTimeGlobal + g_having->field_again;
}

// ---- trade ----------------------------------------------------------------------------------------------------------

void tell_deal(const LifeView::World& world, const u16 trader, const u8 kind, const s64 worth)
{
    const CInventoryOwner* const owner = owner_of(trader);
    const life::Index place = owner && kind < world.rules->goods.size() ? owner->trade_base() : life::none;
    if (place == life::none || !worth)
        return;
    const s64 price = world.rules->goods[kind].price;
    const s64 loads = price > 0 ? worth * life::whole / price : worth > 0 ? life::whole : -life::whole;
    LifeFacts::Tell(life::fact::Traded{
        .place = place, .good = kind, .loads = s32(std::clamp<s64>(loads, -0x7fffffff, 0x7fffffff)) });
}

void take_up(const LifeView::World& world)
{
    s_life = world.map;
    s_bags.clear();
    s_fields.clear();
    s_next_person = s_next_field = 0;
    s_last_bag = 0;
    s_shelf_at = 0;
    take_deals();

    xr_vector<shared_str> rows;
    for (const life::Good& good : world.rules->goods)
    {
        string256 row;
        xr_sprintf(row, "life_goods_%s", good.name.c_str());
        rows.emplace_back(row);
    }
    const life::StoreMeasures& stores = world.rules->measures.stores;
    set_trade_goods(std::make_unique<const TradeGoods>(rows, stores.least_index, stores.most_index));

    s_artefacts.clear();
    LifeLua::Do("dead_air_x64_life_goods.offer");
    std::ranges::stable_sort(s_artefacts, {}, &Offer::cost);

    const life::Index level = world.map->level_named(Level().name().c_str());
    for (size_t i = 0; i < world.map->places.size(); ++i)
    {
        const life::Place& place = world.map->places[i];
        if (level != life::none && place.level == level && place.kinds & life::Kinds::Field)
            s_fields.push_back({ .place = life::Index(i) });
    }
}

// ---- what the script of the goods asks ------------------------------------------------------------------------------

int goods_kind(const pcstr section)
{
    const TradeGoods* const goods = LifeView::Now() ? trade_goods() : nullptr;
    const u8 kind = goods && section && *section ? goods->kind_of(section) : TradeGoods::no_kind;
    return kind == TradeGoods::no_kind ? -1 : kind;
}

luabind::object goods_kinds(lua_State* const L)
{
    luabind::object kinds = luabind::newtable(L);
    for (int kind = 0; const pcstr name : life::names::goods)
        kinds[name] = kind++;
    return kinds;
}

// People buy and sell by a list; each section of it is named here, and an artefact may be made for somebody.
void goods_offer(const pcstr section)
{
    if (goods_kind(section) == life::Goods::Artefacts)
        s_artefacts.push_back({ section, READ_IF_EXISTS(pSettings, r_s32, section, "cost", 0) });
}

int goods_supply(const u16 trader, const u32 kind)
{
    const CInventoryOwner* const owner = owner_of(trader);
    return owner && kind < TradeGoods::kinds ? owner->supply()[kind] : TradeGoods::usual;
}

int goods_base(const u16 trader)
{
    const CInventoryOwner* const owner = owner_of(trader);
    return owner ? owner->trade_base() : life::none;
}

bool goods_serves(const u16 trader) { return serves(LifeView::Person(trader)); }

bool goods_refill(CScriptGameObject* const trader, CScriptIniFile* const file, const pcstr section, const u32 kind)
{
    CInventoryOwner* const owner = trader ? smart_cast<CInventoryOwner*>(&trader->object()) : nullptr;
    return !owner || !file || !section || owner->refill(*file, section, u8(std::min(kind, TradeGoods::kinds)));
}

// A person sold something to a trader (more than 0) or bought it from him.
void goods_dealt(const u16 trader, const pcstr section, const double worth)
{
    if (const int kind = goods_kind(section); kind >= 0)
        tell_deal(LifeView::Now(), trader, u8(kind), s64(worth));
}

void goods_mark_sold(const u16 item, const bool sold) { CInventoryOwner::mark_sold(item, sold); }
bool goods_is_sold(const u16 item) { return CInventoryOwner::is_sold(item); }

bool goods_is_kept(const u16 item)
{
    const CSE_ALifeDynamicObject* const thing = thing_of(item);
    return thing && CInventoryOwner::is_kept(*thing);
}

// A script says that his things have changed hands, as if his inventory had: they are counted when the last has come.
void goods_recount(const u16 person)
{
    if (const auto known = s_bags.find(person); known != s_bags.end())
        known->second.inventory = 0;
}

// The rounds he has with him; -1 when the life does not count his things.
int goods_rounds(const u16 person)
{
    CSE_ALifeDynamicObject* const owner = LifeView::Now() && s_bags.contains(person) ? thing_of(person) : nullptr;
    return owner ? counted(goods_of(*owner))[u32(life::Load::Rounds)] : -1;
}

// The place whose artefacts lie here, 65535 none; -1 while there is no life.
int goods_field_at(const float x, const float y, const float z)
{
    const LifeView::World& world = LifeView::Now();
    if (!world || !world.map || s_life.lock() != world.map)
        return -1;
    const Fvector here{ x, y, z };
    float nearest = _sqr(g_having->field_reach);
    life::Index found = life::none;
    for (const Field& field : s_fields)
    {
        const life::Place& place = world.map->places[field.place];
        const float distance = here.distance_to_sqr(Fvector{ place.x, place.y, place.z });
        if (distance < nearest)
        {
            nearest = distance;
            found = field.place;
        }
    }
    return found;
}

// Somebody took an artefact of a field; 65535 is the player.
void goods_found(const u16 object, const u16 place)
{
    LifeFacts::Tell(life::fact::Found{ .object = object ? object : u16(0xffff), .place = place, .artefacts = 1 });
    for (Field& field : s_fields)
        if (field.place == place)
        {
            field.shown = std::max(field.shown - 1, 0);
            field.told = LifeView::Moment();
        }
}
} // namespace

shared_str DearestOf(const u16 owner, const u32 good)
{
    const TradeGoods* const goods = trade_goods();
    CSE_ALifeDynamicObject* const object = owner == 0xffff ? nullptr : thing_of(owner);
    if (!goods || !object)
        return {};
    shared_str best;
    float worth = -1.f;
    for (const Thing& thing : goods_of(*object))
    {
        const auto* const item = smart_cast<CSE_ALifeInventoryItem*>(thing.object);
        if (!item || thing.own || goods->kind_of(thing.object->s_name) != good)
            continue;
        if (const float cost = float(item->m_dwCost) * item->m_fCondition; cost > worth)
            worth = cost, best = thing.object->s_name;
    }
    return best;
}

int KindOf(const pcstr section) { return goods_kind(section); }
} // namespace LifeGoods

namespace LifeCarry
{
// The player's level takes it up when the field is looked at next: LifeTurns::Goods.
Carried Carry(const Order&, const life::intent::Stocked& what)
{
    for (LifeGoods::Field& field : LifeGoods::s_fields)
        if (field.place == what.place)
            field.look_at = 0;
    return Carried::Done;
}

// Prices ask for the index when a window opens, and each shelf compares it with the one it was filled by.
Carried Carry(const Order&, const life::intent::Supply&)
{
    LifeGoods::s_shelf_at = 0;
    return Carried::Done;
}
} // namespace LifeCarry

void LifeTurns::Goods(const LifeView::World& world, const Spent spent)
{
    using namespace LifeGoods;
    if (!world || !world.map || !world.rules)
        return;
    if (s_life.lock() != world.map)
        take_up(world);

    for (const TradeDeal& deal : take_deals())
        if (serves(LifeView::Person(deal.trader)))
            tell_deal(world, deal.trader, deal.kind, deal.worth);
    if (spent())
        return;

    if (Device.dwTimeGlobal >= s_shelf_at)
    {
        s_shelf_at = Device.dwTimeGlobal + g_having->shelf_every;
        LifeLua::Do("dead_air_x64_life_goods.shelf");
    }
    if (spent())
        return;
    look_at_field(world);
    for (u32 i = 0; i < g_having->people && !spent(); ++i)
    {
        look_at_person(world);
        if (i % g_having->gone_every == 0)
            look_at_gone(world);
    }
}

struct LifeGoodsExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void LifeGoodsExport::script_register(lua_State* luaState)
{
    using namespace luabind;
    using namespace LifeGoods;

    module(luaState, "life_engine")
    [
        def("goods_kind", &goods_kind),
        def("goods_kinds", &goods_kinds),
        def("goods_offer", &goods_offer),
        def("goods_supply", &goods_supply),
        def("goods_base", &goods_base),
        def("goods_serves", &goods_serves),
        def("goods_refill", &goods_refill),
        def("goods_dealt", &goods_dealt),
        def("goods_mark_sold", &goods_mark_sold),
        def("goods_is_sold", &goods_is_sold),
        def("goods_is_kept", &goods_is_kept),
        def("goods_recount", &goods_recount),
        def("goods_rounds", &goods_rounds),
        def("goods_field_at", &goods_field_at),
        def("goods_found", &goods_found)
    ];
}
