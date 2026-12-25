// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The parts an object is put together of: which moments reach a part and in what order, what a section can name, and the
// kinds that class ids and scripts know by names of their own.
#include "xrGame/StdAfx.h"

#include "xrGame/base/Hit.h"
#include "xrGame/item/artefact_kinds.h"
#include "xrGame/base/game_event.h"
#include "xrGame/item/item_kinds.h"
#include "xrGame/item/weapon_kinds.h"
#include "xrGame/base/xrMessages.h"

#include "check.h"

#include <typeinfo>

namespace
{
std::string told;

// Remembers the frames and takes half of a hit.
struct Halver final : ObjectPart
{
    static constexpr pcstr part_name = "halver";
    explicit Halver(CGameObject& object) : ObjectPart(object) {}

    void load(pcstr section) override { told += std::string("load ") + section + ' '; }
    void spawned() override { told += "a+ "; }
    void leaving() override { told += "a- "; }
    void frame() override { told += "frame "; }
    void hit(SHit& hit) override
    {
        told += "half ";
        hit.impulse /= 2;
    }
};

struct Keeper final : ObjectPart
{
    static constexpr pcstr part_name = "keeper";
    explicit Keeper(CGameObject& object) : ObjectPart(object) {}

    bool free{};
    u32 time{};

    void spawned() override { told += "b+ "; }
    void leaving() override { told += "b- "; }
    void think(const u32 dt) override { time += dt; }
    void hit(SHit& hit) override
    {
        told += "less ";
        hit.impulse -= 1;
    }
    void event(const GameEvent& event) override { told += "event" + std::to_string(event.type) + ' '; }
    bool can_be_taken() const override { return free; }
};

struct Quiet final : ObjectPart
{
    static constexpr pcstr part_name = "quiet";
    explicit Quiet(CGameObject& object) : ObjectPart(object) {}
};

// A part keeps its object and does not look into it here: any address does for one.
CGameObject& some_object() { return *reinterpret_cast<CGameObject*>(size_t(64)); }

using enum ObjectPartKind::Moment;
static_assert(object_part_kind<Quiet>.moments == 0);
static_assert(object_part_kind<Halver>.moments == (Frame | Hit));
static_assert(object_part_kind<Keeper>.moments == (Think | Hit | Event | Taking));
static_assert(object_part_kind<Parts::Rolling>.moments == Frame);
static_assert(object_part_kind<Parts::Levitation>.moments == Frame);
static_assert(object_part_kind<Parts::Discharge>.moments == (Frame | Hit));
static_assert(object_part_kind<Parts::Leaping>.moments == (Frame | Hit | Body | Taking));
static_assert(object_part_kind<Parts::Fragile>.moments == (Hit | Event));
} // namespace

TEST(object_parts, a_moment_reaches_the_parts_that_have_a_word_at_it)
{
    ObjectParts parts;
    parts.add(object_part_kind<Halver>, some_object());
    parts.add(object_part_kind<Quiet>, some_object());
    auto& keeper = static_cast<Keeper&>(parts.add(object_part_kind<Keeper>, some_object()));

    told.clear();
    parts.load("section");
    parts.frame();
    parts.think(20);
    parts.think(30);
    parts.event({ GE_DESTROY, 5 });
    CHECK(told == "load section frame event" + std::to_string(GE_DESTROY) + ' ');
    CHECK(keeper.time == 50);
}

TEST(object_parts, a_hit_goes_through_the_parts_in_their_order)
{
    ObjectParts parts;
    parts.add(object_part_kind<Halver>, some_object());
    parts.add(object_part_kind<Keeper>, some_object());

    told.clear();
    SHit hit;
    hit.impulse = 10.f;
    parts.hit(hit);
    CHECK(told == "half less ");
    CHECK_NEAR(hit.impulse, 4.f, 0.f, "impulse");
}

TEST(object_parts, one_part_of_a_kind)
{
    ObjectParts parts;
    CHECK(!parts.find(object_part_kind<Keeper>));
    ObjectPart& first = parts.add(object_part_kind<Keeper>, some_object());
    CHECK(&parts.add(object_part_kind<Keeper>, some_object()) == &first);
    CHECK(parts.find(object_part_kind<Keeper>) == &first);
    CHECK(!parts.find(object_part_kind<Quiet>));
}

TEST(object_parts, whoever_minds_keeps_the_object_from_being_taken)
{
    ObjectParts parts;
    CHECK(parts.can_be_taken());
    parts.add(object_part_kind<Quiet>, some_object());
    CHECK(parts.can_be_taken());
    auto& keeper = static_cast<Keeper&>(parts.add(object_part_kind<Keeper>, some_object()));
    CHECK(!parts.can_be_taken());
    keeper.free = true;
    CHECK(parts.can_be_taken());
}

TEST(object_parts, an_object_that_was_not_there_does_not_leave)
{
    ObjectParts parts;
    parts.add(object_part_kind<Halver>, some_object());
    parts.add(object_part_kind<Keeper>, some_object());

    told.clear();
    parts.leaving();
    CHECK(told.empty());
    parts.spawned();
    parts.leaving();
    parts.leaving();
    CHECK(told == "a+ b+ a- b- ");
}

TEST(object_parts, a_section_names_the_parts)
{
    CHECK(find_object_part("rolling") == &object_part_kind<Parts::Rolling>);
    CHECK(find_object_part("levitation") == &object_part_kind<Parts::Levitation>);
    CHECK(find_object_part("discharge") == &object_part_kind<Parts::Discharge>);
    CHECK(find_object_part("leaping") == &object_part_kind<Parts::Leaping>);
    CHECK(find_object_part("fragile") == &object_part_kind<Parts::Fragile>);
    CHECK(!find_object_part(""));
    CHECK(!find_object_part("roll"));
}

TEST(object_parts, a_kind_is_a_type_with_a_name)
{
    CHECK(typeid(CBlackDrops) != typeid(CDummyArtefact));
    CHECK(typeid(CWeaponVal) != typeid(CWeaponLR300));
    CHECK(std::string_view(CBlackDrops::kind_name) == "CBlackDrops");
    CHECK(std::string_view(CMercuryBall::kind_name) == "CMercuryBall");
    static_assert(std::is_base_of_v<CArtefact, CBastArtefact>);
    static_assert(std::is_base_of_v<CEatableItemObject, CBottleItem>);
    static_assert(std::is_base_of_v<CWeaponPistol, CWeaponPM>);
}
