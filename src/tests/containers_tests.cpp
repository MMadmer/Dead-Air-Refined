// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Items that hold items (docs/dead-air/CONTAINERS.md): what the sections say, who has what in the simulation, a pair
// written as one item, and the order in which somebody who looks for an item goes over what a person carries.
#include "xrGame/StdAfx.h"

#include "xrGame/alife/alife_object_registry.h"
#include "xrGame/alife/container_rules.h"
#include "xrGame/alife/fused_items.h"
#include "xrGame/alife/held_things.h"
#include "xrGame/alife/xrServer_Objects.h"
#include "xrGame/alife/xrServer_Objects_ALife_All.h"
#include "xrGame/base/ai_space.h"
#include "xrGame/base/object_factory.h"
#include "xrGame/base/xrServer_Space.h"
#include "xrGame/item/Inventory.h"
#include "xrGame/item/inventory_holder.h"
#include "xrGame/item/inventory_item.h"
#include "xrGame/item/item_container.h"
#include "xrGame/item/item_contents.h"

#include "check.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr char settings[] = R"([script]
current_server_entity_version = 9
[story_ids]
[spawn_story_ids]
[inventory]
max_weight = 50
[no_immunity]
burn_immunity = 1
strike_immunity = 1
shock_immunity = 1
wound_immunity = 1
radiation_immunity = 1
telepatic_immunity = 1
chemical_burn_immunity = 1
explosion_immunity = 1
fire_wound_immunity = 1
[shelf]
class = O_INVBOX
visual = a_shelf
cform = skeleton
[item]
class = II_ATTCH
visual = a_thing
immunities_sect = no_immunity
inv_name = st_thing
inv_name_short = st_thing
inv_weight = 1
cost = 10
inv_grid_x = 0
inv_grid_y = 0
inv_grid_width = 1
inv_grid_height = 1
[medusa]:item
class = ARTEFACT
visual = a_medusa
inv_weight = 0.5
cost = 1000
belt = true
[big_medusa]:medusa
inv_grid_width = 2
inv_grid_height = 3
[stone]:medusa
[bread]:item
class = II_FOOD
eat_satiety = 0.2
[vodka]:item
class = II_BOTTL
eat_alcohol = 0.1
[medkit]:item
class = II_MEDKI
eat_health = 0.4
[army_medkit]:medkit
[spanner]:item
class = II_FOOD
[jar]:item
stored_as = sample, glass
[rounds]:item
class = AMMO
box_size = 30
[rifle]:item
class = W_AK74
scope_name = lens
[lens]:item
[glass]:item
slot = 13
[charge]:item
slot = 13
[second_charge]:charge
[own_charge]:charge
slot = 3
[lead_box]:item
visual = a_box
inv_weight = 2
[tin_box]:item
[can]:item
[aid_case]:item
visual = a_case
holds = medicine, sample
holds_not = army_medkit
holds_count = 3
holds_weight = 1.5
holds_size = 1, 2
holds_look = lead_box
[bag]:item
holds = all, container
holds_count = 10
[trunk]:item
holds = all
[nest]:item
holds = lead_box
[wrong_box]:item
holds = medusa, a_word_nobody_knows, wrong_box
holds_count = 0
holds_look = no_such_section
[medusa_lead_box]:medusa
visual = a_box
inv_weight = 2.5
[bread_lead_box]:bread
)";

void write(const std::filesystem::path& file, const std::string& text)
{
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

void start()
{
    static const bool started = [] {
        // The registry of the game's containers, and what this engine adds to it.
        const std::filesystem::path configs = tests::scratch_path() / "gamedata/configs";
        write(configs / "plugins/itms_manager.ltx", "[art_containers]\nlead_box\n[not_artefact]\nstone\n");
        write(configs / "dead_air_x64_af_container.ltx",
            "[artefact_containers]\nsource_file = plugins\\itms_manager.ltx\nsource_section = art_containers\n"
            "[artefact_containers_extra]\n[lead_box]\nantirad = -0.3\n1icon_layer_x = 7\n");

        tests::make_evaluation_functions();
        tests::start_file_system();
        g_object_factory = xr_new<CObjectFactory>();
        tests::set_settings(settings);
        ai();
        return true;
    }();
    (void)started;
}

bool fits(const pcstr container, const pcstr item)
{
    const item_container::Rules* const rules = item_container::rules(container);
    return rules && item_container::fits(*rules, item);
}

struct World
{
    // Half a megabyte: no thing for the stack.
    const std::unique_ptr<CALifeObjectRegistry> registry = std::make_unique<CALifeObjectRegistry>("alife");
    CALifeObjectRegistry& objects = *registry;

    World() { start(); }
    ~World()
    {
        for (const auto& [id, object] : objects.objects())
        {
            CSE_Abstract* entity = object;
            F_entity_Destroy(entity);
        }
        objects.objects().clear();
    }

    CSE_ALifeDynamicObject& add(const pcstr section, const u16 id, CSE_ALifeDynamicObject* const holder = nullptr)
    {
        CSE_ALifeDynamicObject& made = *smart_cast<CSE_ALifeDynamicObject*>(F_entity_Create(section));
        made.ID = id;
        made.set_name_replace(std::format("{}_{}", section, id).c_str());
        made.m_tGraphID = 4;
        made.m_tNodeID = 5;
        if (holder)
        {
            made.ID_Parent = holder->ID;
            holder->children.push_back(id);
        }
        objects.add(&made);
        return made;
    }
};

// An item without a body: it lies where the test puts it.
struct Thing : CInventoryItem
{
    explicit Thing(const pcstr section) { CInventoryItem::Load(section); }
    bool Useful() const override { return true; }
    bool use_parent_ai_locations() const override { return true; }
};

struct Charge final : Thing
{
    using Thing::Thing;
    // Asked only whether it is one.
    CGrenade* cast_grenade() override { return reinterpret_cast<CGrenade*>(size_t(64)); }
};

struct Pockets final : IInventoryHolder
{
    // Nobody of these tests asks who it is.
    CGameObject& holder_object() override { return *reinterpret_cast<CGameObject*>(size_t(64)); }
    float MaxCarryWeight() const override { return 50.f; }
};

// Slots that take what the test puts in them.
struct Slots final : CInventory
{
    explicit Slots(IInventoryHolder& holder) : CInventory(holder) { m_slots.resize(SLOTS_COUNT); }
    void put(const u16 slot, CInventoryItem* const item) { m_slots[slot].m_pIItem = item; }
};

struct Carried
{
    Pockets pockets;
    CInventory inventory{pockets};
    std::vector<std::unique_ptr<Thing>> things;

    ~Carried() { inventory.Clear(); }

    Thing& ruck(const pcstr section) { return carry(section, inventory.m_ruck); }
    Thing& belt(const pcstr section) { return carry(section, inventory.m_belt); }
    Thing& inside(Thing& container, const pcstr section)
    {
        Thing& made = make(section);
        const_cast<ItemContents*>(container.Contents())->hold(made);
        return made;
    }
    CInventoryItem* find(const pcstr section) const { return item_container::find(inventory, section); }

private:
    Thing& make(const pcstr section) { return *things.emplace_back(std::make_unique<Thing>(section)); }

    template <typename List>
    Thing& carry(const pcstr section, List& list)
    {
        Thing& made = make(section);
        made.m_pInventory = &inventory;
        inventory.m_all.push_back(&made);
        list.push_back(&made);
        inventory.InvalidateState();
        return made;
    }
};
} // namespace

TEST(containers, the_kind_of_an_item)
{
    start();
    for (const auto& [section, kind] : std::initializer_list<std::pair<pcstr, pcstr>>{{"medusa", "artefact"},
             {"stone", "misc"}, {"rifle", "weapon"}, {"lens", "addon"}, {"rounds", "ammo"}, {"bread", "food"},
             {"vodka", "food"}, {"medkit", "medicine"}, {"spanner", "misc"}, {"jar", "misc"}, {"lead_box", "container"},
             {"aid_case", "container"}})
    {
        const pcstr said = item_container::kind_of(section);
        CHECK(!xr_strcmp(said, kind), "[%s] is %s, not %s", section, said, kind);
        CHECK(item_container::is_addon(section) == !xr_strcmp(kind, "addon"), "%s", section);
    }
}

TEST(containers, the_words_of_a_container)
{
    start();
    for (const pcstr section : {"medusa", "tin_box", "no_section"})
        CHECK(!item_container::rules(section), "%s", section);

    // One of the game's registry holds artefacts, and nothing that only looks like one.
    CHECK(fits("lead_box", "medusa") && fits("lead_box", "big_medusa") && !fits("lead_box", "stone"));
    CHECK(!fits("lead_box", "bread") && !fits("lead_box", "lead_box"));

    CHECK(fits("aid_case", "medkit"), "by its kind");
    CHECK(fits("aid_case", "jar"), "by the word it gives itself");
    CHECK(!fits("aid_case", "army_medkit"), "holds_not is the stronger");
    CHECK(!fits("aid_case", "bread") && !fits("aid_case", "no_section"));

    // A container is meant by its kind and its name alone.
    CHECK(fits("trunk", "rifle") && !fits("trunk", "lead_box"));
    CHECK(fits("bag", "rifle") && fits("bag", "lead_box") && !fits("bag", "bag"));
    CHECK(fits("nest", "lead_box") && !fits("nest", "aid_case"));

    CHECK(fits("wrong_box", "medusa") && !fits("wrong_box", "wrong_box"), "what is written right still holds");
}

TEST(containers, the_limits_of_a_container)
{
    start();
    const item_container::Rules* const box = item_container::rules("lead_box");
    CHECK(box && box->count == 1 && box->worn && !box->weight && !box->size.x && box->look.empty());
    if (box)
    {
        CHECK_NEAR(box->antirad, -0.3f, 1e-6f, "of the registry's own section");
        CHECK_NEAR(box->layer.x, 7.f, 1e-6f);
    }

    const item_container::Rules* const aid = item_container::rules("aid_case");
    CHECK(aid && aid->count == 3 && !aid->worn && aid->size.x == 1 && aid->size.y == 2 && aid->look == "lead_box");
    if (aid)
        CHECK_NEAR(aid->weight, 1.5f, 1e-6f);

    const item_container::Rules* const wrong = item_container::rules("wrong_box");
    CHECK(wrong && wrong->count == 1 && wrong->look.empty() && wrong->holds.size() == 1);
}

TEST(containers, a_container_a_script_names)
{
    start();
    CHECK(!item_container::rules("can"));
    item_container::enlist("can");
    CHECK(fits("can", "medusa") && !fits("can", "bread"), "as one of the game's registry");
}

TEST(containers, the_name_of_a_pair)
{
    start();
    shared_str item, container;
    CHECK(item_container::split_fused("medusa_lead_box", item, container));
    CHECK(item == "medusa" && container == "lead_box");
    CHECK(item_container::split_fused("big_medusa_lead_box", item, container) && item == "big_medusa");

    item = container = shared_str{};
    for (const pcstr section : {"medusa", "lead_box", "big_medusa", "bread_lead_box", "stone_lead_box", "medusa_", ""})
    {
        const bool pair = item_container::split_fused(section, item, container);
        CHECK(!pair && item.empty() && container.empty(), "%s", section);
    }
}

TEST(containers, who_has_what)
{
    World world;
    CSE_ALifeDynamicObject& shelf = world.add("shelf", 900);
    CSE_ALifeDynamicObject& bag = world.add("bag", 5, &shelf);
    CSE_ALifeDynamicObject& loose = world.add("bread", 6, &shelf);
    CSE_ALifeDynamicObject& box = world.add("lead_box", 7, &bag);
    CSE_ALifeDynamicObject& medusa = world.add("medusa", 3, &box);
    CSE_ALifeDynamicObject& second = world.add("medusa", 4, &box);

    const xr_vector<HeldThing> things = things_of(world.objects, shelf);
    const std::pair<CSE_ALifeDynamicObject*, CSE_ALifeDynamicObject*> wanted[]{
        {&bag, &shelf}, {&loose, &shelf}, {&box, &bag}, {&medusa, &box}, {&second, &box}};
    CHECK(things.size() == std::size(wanted), "%zu things", things.size());
    for (size_t i = 0; i < std::min(things.size(), std::size(wanted)); ++i)
        CHECK(things[i].thing == wanted[i].first && things[i].holder == wanted[i].second, "the thing %zu", i);

    CHECK(&outermost_holder(world.objects, medusa) == &shelf && &outermost_holder(world.objects, shelf) == &shelf);
    CHECK(may_stay_inside(world.objects, bag, box) && may_stay_inside(world.objects, box, medusa));
    CHECK(!may_stay_inside(world.objects, box, second), "a box of one thing keeps the first");
    CHECK(!may_stay_inside(world.objects, medusa, box) && !may_stay_inside(world.objects, box, loose));

    // A saved game keeps whose each thing is, and nothing beside the records of the things.
    CMemoryWriter written;
    world.objects.save(written);
    World read;
    IReader file(written.pointer(), written.size());
    read.objects.load(file);
    CHECK(read.objects.objects().size() == 6, "%zu objects read", read.objects.objects().size());
    CSE_ALifeDynamicObject* const inside = read.objects.object(medusa.ID, true);
    CHECK(inside && inside->ID_Parent == box.ID && outermost_holder(read.objects, *inside).ID == shelf.ID);
}

TEST(containers, a_pair_taken_apart)
{
    World world;
    CSE_ALifeDynamicObject& pair = world.add("medusa_lead_box", 1);
    CSE_ALifeDynamicObject& item = world.add("medusa", 2);
    CSE_ALifeDynamicObject& container = world.add("lead_box", 3);
    item.m_wVersion = pair.m_wVersion = SPAWN_VERSION;

    CSE_ALifeInventoryItem& was = *smart_cast<CSE_ALifeInventoryItem*>(&pair);
    was.m_fCondition = 0.25f;
    was.m_upgrades = {"up_first", "up_second"};
    pair.m_story_id = 77;
    pair.m_ini_string = "[a_quest]\nwho = trader\n";
    pair.set_name_replace("a_quest_medusa");
    pair.o_Angle.set(0.f, 1.f, 0.f);

    // What its object wrote on the level: the body, the place in the inventory, the condition, the bones, and what its
    // class adds.
    constexpr u16 place = 0x0102;
    constexpr float condition = 0.75f;
    xr_vector<u8> record(size_t(12), u8(9));
    record[0] = 0;
    std::memcpy(record.data() + 1, &place, sizeof(place));
    std::memcpy(record.data() + 3, &condition, sizeof(condition));
    record[7] = 0;
    pair.client_data = record;

    fused_items::hand_over(pair, item, container);

    const CSE_ALifeInventoryItem& inside = *smart_cast<CSE_ALifeInventoryItem*>(&item);
    CHECK_NEAR(inside.m_fCondition, condition, 1e-6f, "the record is newer than the entity");
    CHECK(inside.m_upgrades == was.m_upgrades);
    CHECK(item.m_story_id == pair.m_story_id && item.m_ini_string == pair.m_ini_string);
    CHECK(!xr_strcmp(item.name_replace(), "a_quest_medusa"), "%s", item.name_replace());
    CHECK(smart_cast<CSE_Visual*>(&item)->visual_name == "a_medusa", "the model of the pair is the container's");

    record[1] = record[2] = 0;
    CHECK(item.client_data == record, "the record goes to the item, its place in the inventory does not");
    CHECK(container.client_data.empty() && smart_cast<CSE_ALifeInventoryItem*>(&container)->m_inventory_place == place);
    CHECK_NEAR(container.o_Angle.y, 1.f, 1e-6f);
}

TEST(containers, the_order_of_a_search)
{
    start();
    // The rucksack, the containers in it, the belt, the containers on it: whichever of them are there, the first is
    // found.
    for (u32 there = 0; there < 16; ++there)
    {
        Carried carried;
        CInventoryItem* found[4]{};
        // Put in the other way round, so that the order they came in says nothing.
        if (there & 8)
            found[3] = &carried.inside(carried.belt("lead_box"), "medusa");
        if (there & 4)
            found[2] = &carried.belt("medusa");
        if (there & 2)
            found[1] = &carried.inside(carried.inside(carried.ruck("bag"), "lead_box"), "medusa");
        if (there & 1)
            found[0] = &carried.ruck("medusa");

        CInventoryItem* first = nullptr;
        for (CInventoryItem* const thing : found)
            first = first ? first : thing;
        CHECK(carried.find("medusa") == first, "with the steps %u", there);
        CHECK(!first || item_container::carrier_of(*first) == &carried.inventory);
    }
}

TEST(containers, a_search_for_a_container)
{
    start();
    Carried carried;
    Thing& filled = carried.ruck("lead_box");
    Thing& medusa = carried.inside(filled, "medusa");
    CHECK(carried.find("lead_box") == &filled && carried.find("medusa_lead_box") == &filled);
    CHECK(!carried.find("big_medusa_lead_box") && !carried.find("bread"));
    CHECK(item_container::container_of(medusa) == &filled && !item_container::container_of(filled));

    Thing& empty = carried.ruck("lead_box");
    CHECK(carried.find("lead_box") == &empty, "an empty one is given before a filled one");
    CHECK(carried.find("medusa_lead_box") == &filled);

    Thing& nested = carried.inside(carried.belt("bag"), "lead_box");
    Thing& big = carried.inside(nested, "big_medusa");
    CHECK(carried.find("big_medusa_lead_box") == &nested && carried.find("big_medusa") == &big);
}

TEST(containers, what_lies_inside_counts)
{
    start();
    Carried carried;
    Thing& box = carried.ruck("lead_box");
    CHECK(!box.Belt(), "with nothing in it that works there");
    const u32 before = carried.inventory.Revision();
    Thing& medusa = carried.inside(box, "medusa");
    CHECK(carried.inventory.Revision() != before, "the windows see that something has changed");
    CHECK(box.Belt() && box.Cost() == 1010 && box.OwnCost() == 10, "it costs %u", box.Cost());
    CHECK_NEAR(box.Weight(), 2.5f, 1e-6f);
    CHECK_NEAR(carried.inventory.TotalWeight(), 2.5f, 1e-6f);
    CHECK(item_container::contents(box).size() == 1 && item_container::contents(medusa).empty());

    carried.ruck("medkit");
    carried.inside(carried.ruck("aid_case"), "medkit");
    CHECK(carried.inventory.QuickCount("medkit") == 2, "a quick slot reaches into a container");

    const_cast<ItemContents*>(box.Contents())->forget(medusa);
    CHECK(!box.Belt() && !item_container::container_of(medusa) && !carried.find("medusa"));
    CHECK_NEAR(box.Weight(), 2.f, 1e-6f);
}

TEST(containers, the_grenade_at_hand)
{
    start();
    Thing glass("glass");
    Charge first("charge"), second("second_charge"), own("own_charge");
    Pockets pockets;
    Slots carried(pockets);
    CHECK(!carried.GrenadeInSlot() && !carried.GrenadeInRuck(BINOCULAR_SLOT));

    for (CInventoryItem* const item : std::initializer_list<CInventoryItem*>{&glass, &first, &second, &own})
        carried.m_ruck.push_back(item);
    CHECK(carried.GrenadeInRuck(BINOCULAR_SLOT) == &first, "binoculars are no grenade");
    CHECK(carried.GrenadeInRuck(BINOCULAR_SLOT, &first) == &second, "the next one may be of another kind");
    CHECK(carried.GrenadeInRuck(GRENADE_SLOT) == &own && !carried.GrenadeInRuck(GRENADE_SLOT, &own));

    carried.put(BINOCULAR_SLOT, &glass);
    CHECK(!carried.GrenadeInSlot());
    carried.put(BINOCULAR_SLOT, &first);
    CHECK(carried.GrenadeInSlot() == &first);
    carried.put(GRENADE_SLOT, &own);
    CHECK(carried.GrenadeInSlot() == &own, "a slot of their own comes first");
}
