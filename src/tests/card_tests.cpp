// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"

#include "Layers/Vulkan/Core/device_account.h"

#include "check.h"

#include <string>
#include <vector>

// What is kept for the account of a card that hangs or is lost, with this program as the card.
namespace
{
using xraccount::GoneBuffers;
using xraccount::Nearness;
using xraccount::NearnessOf;
using xraccount::ScopeTrail;

struct Card
{
    std::vector<std::uint32_t> marks = std::vector<std::uint32_t>(ScopeTrail::kMarkBytes / 4);
    ScopeTrail trail;

    Card() { trail.Open(marks.data()); }
    void begin(std::uint32_t number) { marks[ScopeTrail::BeginPlace(number) / 4] = number; }
    void end(std::uint32_t number) { marks[ScopeTrail::EndPlace(number) / 4] = number; }

    // "<depth><name> " of every unfinished scope, then "| <the last finished one>".
    std::string told() const
    {
        std::string text;
        const char* finished = trail.Unfinished([&text](const char* name, std::uint32_t depth) {
            text += std::to_string(depth) + name + " ";
        });
        return text + "| " + (finished ? finished : "none");
    }
};
} // namespace

TEST(card, trail_names_what_the_card_stands_in)
{
    Card card;
    CHECK(card.told() == "| none");

    const std::uint32_t frame = card.trail.Take("frame", 0), sun = card.trail.Take("sun", 1);
    const std::uint32_t grass = card.trail.Take("grass", 1);
    card.trail.Take("combine", 1);
    CHECK(frame && sun && grass);

    card.begin(frame);
    card.begin(sun);
    CHECK(card.told() == "0frame 1sun | none");
    card.end(sun);
    card.begin(grass);
    // The one behind the hang was recorded and never begun.
    CHECK(card.told() == "0frame 1grass | sun");
    card.end(grass);
    card.end(frame);
    CHECK(card.told() == "| grass");
}

TEST(card, trail_keeps_the_last_scopes)
{
    Card card;
    // One long scope among many short ones: the ring goes round and gives its place away.
    card.begin(card.trail.Take("lost with the ring", 0));
    std::uint32_t last = 0;
    for (std::uint32_t i = 0; i < ScopeTrail::kScopes * 2 + 5; ++i)
    {
        last = card.trail.Take("short", 1);
        card.begin(last);
        card.end(last);
    }
    CHECK(card.told() == "| short");
    card.begin(card.trail.Take("the hang", 1));
    CHECK(card.told() == "1the hang | short");
}

TEST(card, trail_marks_the_outer_scopes)
{
    Card card;
    const std::uint32_t outer = card.trail.Take("the lights", ScopeTrail::kMarkedDepth - 1);
    card.begin(outer);
    CHECK(outer && !card.trail.Take("one lamp", ScopeTrail::kMarkedDepth));
    CHECK(card.trail.Take("the next pass", 0) == outer + 1, "a scope without marks takes no place of the ring");
    CHECK(card.told() == std::to_string(ScopeTrail::kMarkedDepth - 1) + "the lights | none");
}

TEST(card, trail_is_silent_without_marks)
{
    ScopeTrail trail;
    CHECK(!trail.On());
    CHECK(trail.Take("frame", 0) == 0);
    CHECK(!trail.Unfinished([](const char*, std::uint32_t) { CHECK(false); }));

    Card card;
    card.begin(card.trail.Take("frame", 0));
    card.trail.Close();
    CHECK(!card.trail.On());
    CHECK(card.told() == "| none");
}

TEST(card, an_address_is_told_by_what_the_driver_knows_of_it)
{
    // [0x1000, 0x1800)
    CHECK(NearnessOf(0x1000, 1, 0x1000, 0x800) == Nearness::Holds);
    CHECK(NearnessOf(0x17FF, 0, 0x1000, 0x800) == Nearness::Holds);
    CHECK(NearnessOf(0x1800, 1, 0x1000, 0x800) == Nearness::Apart);
    CHECK(NearnessOf(0x0FFF, 0, 0x1000, 0x800) == Nearness::Apart);
    CHECK(NearnessOf(0x1000, 1, 0x1000, 0) == Nearness::Apart);
    // Known to a page: anywhere in the page of the address.
    CHECK(NearnessOf(0x1900, 0x1000, 0x1000, 0x800) == Nearness::Near);
    CHECK(NearnessOf(0x2000, 0x1000, 0x1000, 0x800) == Nearness::Apart);
    CHECK(NearnessOf(0x0FFF, 0x1000, 0x1000, 0x800) == Nearness::Apart);
    CHECK(NearnessOf(0x5123, 0x10000, 0x1000, 0x800) == Nearness::Near);
}

TEST(card, the_buffers_given_back_last_are_kept)
{
    GoneBuffers gone;
    const auto addresses = [&gone] {
        std::vector<std::uint64_t> all;
        gone.Each([&all](const GoneBuffers::Entry& entry) { all.push_back(entry.address); });
        return all;
    };
    CHECK(addresses().empty());

    gone.Note(1, 16, 7, &gone, "a name far longer than the forty-seven letters an entry has room for");
    gone.Note(2, 16, 8, nullptr, "");
    CHECK((addresses() == std::vector<std::uint64_t>{2, 1}));
    gone.Each([&gone](const GoneBuffers::Entry& entry) {
        if (entry.address == 1)
            CHECK(entry.frame == 7 && entry.creator == &gone && std::string(entry.name).size() == GoneBuffers::kName - 1);
        else
            CHECK(entry.frame == 8 && !entry.creator && !*entry.name);
    });

    for (std::uint64_t i = 3; i <= 1000; ++i)
        gone.Note(i, 16, i, nullptr, "");
    const std::vector<std::uint64_t> all = addresses();
    CHECK(all.size() == 512 && all.front() == 1000 && all.back() == 489);
}
