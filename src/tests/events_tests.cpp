// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The events of the level's objects: what a script writes into an M_EVENT packet is the event the engine posts itself,
// and what is said is heard in the order it was said.
#include "xrCore/xrCore.h"

#include "xrGame/base/message_queue.h"
#include "xrGame/base/xrMessages.h"

#include "check.h"

#include <algorithm>
#include <string>
#include <vector>

namespace
{
constexpr u16 receiver = 7;

NET_Packet event_packet(u16 type)
{
    NET_Packet packet;
    packet.w_begin(M_EVENT);
    packet.w_u32(1234);
    packet.w_u16(type);
    packet.w_u16(receiver);
    return packet;
}

std::optional<GameEvent> read(NET_Packet& packet)
{
    u16 type;
    packet.r_begin(type);
    return GameEvent::Read(packet);
}

bool same(const Fvector& a, const Fvector& b, float tolerance = 0.f) { return a.distance_to(b) <= tolerance; }

// The numbers of the slots that were said, in the order they were heard.
std::string heard(MessageQueue& queue)
{
    std::string slots;
    queue.Drain([&](const GameEvent& event) { slots += char('0' + event.as<GameEvent::Slot>().slot); },
        [&](NET_Packet& packet) { slots += char('a' + packet.r_u16()); },
        [&](const SpawnNotice& spawn) { slots += char('A' + spawn.id); }, [&](const LevelRestart&) { slots += '!'; });
    return slots;
}

GameEvent slot(u16 number) { return { GEG_PLAYER_ACTIVATE_SLOT, receiver, GameEvent::Slot{ number } }; }
} // namespace

TEST(events, a_release_says_as_much_as_was_written)
{
    NET_Packet dropped = event_packet(GE_OWNERSHIP_REJECT);
    dropped.w_u16(42);
    const auto drop = read(dropped);
    CHECK(drop && drop->type == GE_OWNERSHIP_REJECT && drop->dest == receiver);
    CHECK(drop->as<GameEvent::Release>().item == 42);
    CHECK(!drop->as<GameEvent::Release>().just_before_destroy);
    CHECK(!drop->as<GameEvent::Release>().position);

    const Fvector place{ 1.f, 2.f, 3.f };
    NET_Packet put = event_packet(GE_OWNERSHIP_REJECT);
    put.w_u16(42);
    put.w_u8(1);
    put.w_vec3(place);
    const auto release = read(put);
    CHECK(release && release->as<GameEvent::Release>().just_before_destroy);
    CHECK(release && release->as<GameEvent::Release>().position && same(*release->as<GameEvent::Release>().position, place));
}

TEST(events, a_weapon_and_an_item_change_state_by_one_event)
{
    NET_Packet item = event_packet(GE_WPN_STATE_CHANGE);
    item.w_u8(3);
    const auto plain = read(item);
    CHECK(plain && plain->as<GameEvent::ItemState>().state == 3);
    CHECK(plain && plain->as<GameEvent::ItemState>().next_ammo == u8(-1));

    NET_Packet weapon = event_packet(GE_WPN_STATE_CHANGE);
    for (const u8 value : { u8(4), u8(1), u8(0), u8(30), u8(2) })
        weapon.w_u8(value);
    const auto full = read(weapon);
    CHECK(full && full->as<GameEvent::ItemState>().state == 4);
    CHECK(full && full->as<GameEvent::ItemState>().sub_state == 1);
    CHECK(full && full->as<GameEvent::ItemState>().next_ammo == 2);
}

TEST(events, a_hit_of_a_script_is_the_hit_that_is_posted)
{
    SHit hit;
    hit.whoID = 11;
    hit.weaponID = 12;
    hit.dir = Fvector{ 0.f, 3.f, 4.f };
    hit.power = 0.75f;
    hit.boneID = 5;
    hit.p_in_bone_space = Fvector{ 0.1f, 0.2f, 0.3f };
    hit.impulse = 60.f;
    hit.hit_type = ALife::eHitTypeFireWound;
    hit.armor_piercing = 0.4f;
    hit.aim_bullet = true;

    NET_Packet packet = event_packet(GE_HIT);
    packet.w_u16(hit.whoID);
    packet.w_u16(hit.weaponID);
    packet.w_dir(Fvector{ 0.f, 0.6f, 0.8f });
    packet.w_float(hit.power);
    packet.w_u16(hit.boneID);
    packet.w_vec3(hit.p_in_bone_space);
    packet.w_float(hit.impulse);
    packet.w_u16(1);
    packet.w_u16(u16(hit.hit_type));
    packet.w_float(hit.armor_piercing);

    const auto written = read(packet);
    const GameEvent posted = GameEvent::Hit(receiver, hit);
    CHECK(written && written->type == posted.type && written->dest == posted.dest);
    const SHit& a = written->as<SHit>();
    const SHit& b = posted.as<SHit>();
    CHECK(a.whoID == b.whoID && a.weaponID == b.weaponID && a.boneID == b.boneID);
    CHECK(a.power == b.power && a.impulse == b.impulse && a.armor_piercing == b.armor_piercing);
    CHECK(a.hit_type == b.hit_type && a.aim_bullet == b.aim_bullet);
    CHECK(same(a.p_in_bone_space, b.p_in_bone_space));
    CHECK(same(a.dir, b.dir, 0.02f)); // the packet's direction has 16 bits
    CHECK_NEAR(b.dir.magnitude(), 1.f, 1e-5f);
}

TEST(events, an_event_the_game_does_not_know_is_none)
{
    NET_Packet packet = event_packet(0xfff0);
    CHECK(!read(packet));
}

TEST(events, messages_are_heard_in_their_order)
{
    MessageQueue queue;
    queue.Push(slot(1));
    NET_Packet packet;
    packet.w_begin(2);
    queue.Push(packet);
    queue.Push(slot(3));
    queue.Push(SpawnNotice{ 4, true, 1 });
    queue.Push(LevelRestart{});
    CHECK(heard(queue) == "1c3E!");
    CHECK(heard(queue).empty());
}

TEST(events, the_place_of_a_speaker_goes_before_the_moment)
{
    MessageQueue queue;
    queue.Push(slot(5), 2);
    queue.Push(slot(1), 0);
    queue.Push(slot(6), 2);
    queue.Push(slot(3), 1);
    queue.Push(slot(2), 0);
    CHECK(heard(queue) == "12356");

    std::vector<u32> spoken;
    for (u32 round = 0; round < 3; ++round) // the memory of a round serves the ones after it
    {
        spoken.clear();
        for (u32 i = 0; i < 90; ++i)
            queue.Push(slot(u16(i)), 2 - i % 3);
        queue.Drain([&](const GameEvent& event) { spoken.push_back(event.as<GameEvent::Slot>().slot); });
        CHECK(spoken.size() == 90);
        CHECK(std::ranges::is_sorted(spoken, {}, [](u32 i) { return std::pair(2 - i % 3, i); }));
    }
}

TEST(events, what_is_said_in_answer_waits_for_the_next_time)
{
    MessageQueue queue;
    queue.Push(slot(1));
    u32 calls = 0;
    const auto answer = [&](const GameEvent&)
    {
        ++calls;
        queue.Push(slot(2));
    };
    queue.Drain(answer);
    CHECK(calls == 1);
    CHECK(heard(queue) == "2");
}
