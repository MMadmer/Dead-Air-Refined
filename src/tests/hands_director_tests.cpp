// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// Whose the player's hands are (xrGame/player/HandsDirector): every two owners in both orders of coming and going, what
// is shut meanwhile, and what those who show something in the hands are told.

#include "xrCore/xrCore.h"

#include "xrGame/player/HandsDirector.h"

#include "check.h"

#include <string>

namespace
{
using hands::Owner;

constexpr Owner first_asker = Owner::Script;

class GuestOfTest final : public hands::Guest
{
public:
    explicit GuestOfTest(char letter, std::string& told) : m_letter(letter), m_told(told) {}

    void hands_given() override
    {
        m_told += m_letter;
        m_told += '+';
    }
    void hands_taken() override
    {
        m_told += m_letter;
        m_told += '-';
    }

private:
    char m_letter;
    std::string& m_told;
};

hands::Request asks_for(Owner owner, hands::Guest* guest = nullptr, u8 which = hands::Both)
{
    return {.owner = owner, .hands = which, .guest = guest};
}
} // namespace

// Whoever came first and whoever leaves first, the stronger one has the hands while he is there, the other one while he is
// alone, and what is in the slots has them again at the end.
TEST(hands_director, every_two_owners_in_every_order)
{
    for (u8 a = u8(first_asker); a < u8(Owner::Count); ++a)
    {
        for (u8 b = u8(first_asker); b < u8(Owner::Count); ++b)
        {
            for (const bool first_leaves_first : {false, true})
            {
                hands::Director director;
                const u32 first = director.ask(asks_for(Owner(a)));
                const u32 second = director.ask(asks_for(Owner(b)));
                const bool second_has = b >= a;
                CHECK(director.has(second) == second_has, "%s, then %s", name_of(Owner(a)), name_of(Owner(b)));
                CHECK(director.has(first) != second_has, "%s, then %s", name_of(Owner(a)), name_of(Owner(b)));
                CHECK(director.is_shut(2));

                director.yield(first_leaves_first ? first : second);
                CHECK(director.has(first_leaves_first ? second : first));
                CHECK(director.is_shut(2));

                director.yield(first_leaves_first ? second : first);
                CHECK(director.holder(hands::Right) == Owner::Items);
                CHECK(director.holder(hands::Left) == Owner::Items);
                CHECK(!director.is_shut(2));
            }
        }
    }
}

TEST(hands_director, one_hand_leaves_the_other_alone)
{
    hands::Director director;
    const u32 left = director.ask({.owner = Owner::Scene, .hands = hands::Left, .slots = 0});
    CHECK(director.has(left));
    CHECK(director.holder(hands::Right) == Owner::Items);
    CHECK(!director.is_shut(2));

    // The PDA is held with both, so it waits for the one the scene has.
    const u32 pda = director.ask(asks_for(Owner::Pda));
    CHECK(!director.has(pda));
    CHECK(director.has(left));
    director.yield(left);
    CHECK(director.has(pda));
}

// A script that keeps the weapon away shuts the slots and does not touch the hands.
TEST(hands_director, slots_without_hands)
{
    hands::Director director;
    const u32 script = director.ask({.owner = Owner::Script, .hands = hands::None});
    CHECK(!director.has(script));
    CHECK(director.holder(hands::Right) == Owner::Items);
    CHECK(director.is_shut(0));
    CHECK(director.is_shut(15));
    CHECK(!director.is_shut(u16(-1)));
}

// The words of the scripts are counted for each slot, and none of them opens what another owner holds shut.
TEST(hands_director, slots_are_opened_as_often_as_they_were_shut)
{
    hands::Director director;
    const hands::Request all{.owner = Owner::Script, .hands = hands::None};
    director.ask(all);
    director.ask(all);
    director.open_slots(Owner::Script, 1 << 2);
    CHECK(director.is_shut(2));
    director.open_slots(Owner::Script, 1 << 2);
    CHECK(!director.is_shut(2));
    CHECK(director.is_shut(3));
    director.open_slots(Owner::Script, hands::every_slot);
    CHECK(director.is_shut(3));
    director.open_slots(Owner::Script, hands::every_slot);
    CHECK(director.count(Owner::Script) == 0);
    director.open_slots(Owner::Script, hands::every_slot);

    director.ask(all);
    const u32 ladder = director.ask(asks_for(Owner::Ladder));
    director.yield_all(Owner::Script);
    CHECK(director.is_shut(2));
    director.yield(ladder);
    CHECK(!director.is_shut(2));
}

TEST(hands_director, who_loses_hears_before_who_gets)
{
    std::string told;
    GuestOfTest pda('p', told), scene('s', told);
    hands::Director director;

    director.ask(asks_for(Owner::Pda, &pda));
    director.settle();
    director.settle();
    CHECK(told == "p+", "%s", told.c_str());

    const u32 first = director.ask(asks_for(Owner::Scene, &scene));
    director.settle();
    CHECK(told == "p+p-s+", "%s", told.c_str());

    // A roll under both: neither has the hands, and only the stronger of the two has them back.
    const u32 roll = director.ask(asks_for(Owner::Roll));
    director.settle();
    director.yield(roll);
    director.settle();
    CHECK(told == "p+p-s+s-s+", "%s", told.c_str());

    // A scene that stands lets the PDA go first.
    director.change(first, Owner::Held);
    director.settle();
    CHECK(told == "p+p-s+s-s+s-p+", "%s", told.c_str());
}

// What came and went between two frames is nobody's news.
TEST(hands_director, a_short_stay_is_not_told)
{
    std::string told;
    GuestOfTest pda('p', told);
    hands::Director director;
    director.ask(asks_for(Owner::Pda, &pda));
    director.settle();
    const u32 revision = director.revision();
    director.yield(director.ask(asks_for(Owner::Scene)));
    CHECK(director.revision() != revision);
    director.settle();
    CHECK(told == "p+", "%s", told.c_str());
}

TEST(hands_director, a_ticket_is_good_once)
{
    hands::Director last_level, this_level;
    const u32 old = last_level.ask(asks_for(Owner::Seat));
    const u32 ticket = this_level.ask(asks_for(Owner::Seat));
    CHECK(old && ticket && old != ticket);
    this_level.yield(old);
    this_level.yield(0);
    CHECK(this_level.has(ticket));
    this_level.clear();
    CHECK(!this_level.has(ticket));
    CHECK(this_level.holder(hands::Right) == Owner::Items);
}
