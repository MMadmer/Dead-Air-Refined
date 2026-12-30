// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The kills with a knife: the table the game is given, and which of them is chosen.
#include "xrCore/xrCore.h"

#include "xrGame/player/BodyClips.h"
#include "xrGame/player/KnifeKills.h"
#include "check.h"
#include "effects_stage.h"

#include <fstream>
#include <iterator>
#include <set>

namespace
{
using Side = KnifeKill::Side;
using Man = KnifeKill::Man;

constexpr Side sides[] = {Side::Behind, Side::Front, Side::Left, Side::Right};
constexpr Man men[] = {Man::Calm, Man::Alert, Man::Low};
constexpr pcstr gamedata = GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/";

std::unique_ptr<BodyClips> clips_of_men()
{
    std::ifstream file(gamedata + std::string("meshes/actors/knife_kills/men.omf"), std::ios::binary);
    std::vector<char> bytes(std::istreambuf_iterator<char>(file), {});
    IReader reader(bytes.data(), bytes.size());
    auto clips = std::make_unique<BodyClips>();
    return clips->Load("men.omf", reader) ? std::move(clips) : nullptr;
}
} // namespace

TEST(knife_kills, table_has_a_choice_for_every_man)
{
    const CInifile table((xr_string(gamedata) + "configs/items/items/items_anm_knife_kills.ltx").c_str());
    KnifeKills kills;
    kills.Load(table, clips_of_men());
    CHECK(kills);
    size_t all = 0;
    for (const Side side : sides)
    {
        for (const Man man : men)
        {
            std::set<const KnifeKill*> seen;
            const KnifeKill* last = nullptr;
            for (int i = 0; i < 64; ++i)
            {
                const xr_vector<const KnifeKill*> fit = kills.Choose(side, man, float(i * 7 % 64) / 63.f);
                CHECK(fit.size() >= 2);
                CHECK(std::set<const KnifeKill*>(fit.begin(), fit.end()).size() == fit.size());
                CHECK(std::ranges::all_of(fit, [&](const KnifeKill* kill) { return kill->Fits(side, man); }));
                CHECK(fit.front() != last);
                last = fit.front();
                kills.Played(*last);
                seen.insert(last);
            }
            CHECK(seen.size() >= 2);
            all += seen.size();
        }
    }
    CHECK(all == size_t(_GetItemCount(table.r_string("knife_kills", "kills"))));
}

TEST(knife_kills, man_of_the_left_handed_is_turned_over)
{
    const std::unique_ptr<BodyClips> clips = clips_of_men();
    CHECK(clips);
    const std::optional<u32> clip = clips->Find("knife_front_chin");
    CHECK(clip);
    const xr_vector<shared_str>& bones = clips->Bones();
    const auto number = [&](pcstr name) { return size_t(std::ranges::find(bones, shared_str(name)) - bones.begin()); };
    const size_t left = number("bip01_l_hand"), right = number("bip01_r_hand");
    CHECK(left < bones.size() && right < bones.size());
    xr_vector<Fmatrix> own(bones.size()), turned(bones.size());
    clips->Pose(*clip, 0.5f, false, own);
    clips->Pose(*clip, 0.5f, true, turned);
    CHECK(turned.front().c.similar({-own.front().c.x, own.front().c.y, own.front().c.z}, 1e-4f));
    CHECK(turned[left].c.similar({own[right].c.x, -own[right].c.y, own[right].c.z}, 1e-4f));
    // It is a turn and no reflection.
    CHECK(std::ranges::all_of(turned, [](const Fmatrix& bone) {
        return Fvector().crossproduct(bone.i, bone.j).similar(bone.k, 1e-3f);
    }));
    // The last pose stays.
    clips->Pose(*clip, 60.f, false, own);
    clips->Pose(*clip, 600.f, false, turned);
    CHECK(own.front().c.similar(turned.front().c, 1e-5f));
}

// The blood comes down where the player hears of it, less out of the trunk than out of an artery, and it ends.
TEST(knife_kills, blood_of_a_stab_leaves_its_marks)
{
    using namespace tests::of_effects;
    Stage_of stage(library_file("blood.effect").value_or(""));
    Player& player = stage.player;
    u32 marks = 0;
    player.listen(Ear::Game, [&](const Heard& heard) {
        marks += heard.channel == "blood_lands";
        for (const pcstr name : {"position", "normal", "size"})
            CHECK(heard.record->find(name));
        CHECK_NEAR(heard.numbers[heard.record->find("position")->slot + 1], 0.f, 0.01f);
    });
    u32 of_flow[2]{};
    for (const float flow : {0.4f, 1.f})
    {
        marks = 0;
        const Handle wound = player.play("stab", {.place = {.position = {0.f, 1.5f, 0.f}}});
        CHECK(wound);
        CHECK(player.set(wound, "flow", {&flow, 1}));
        stage.run(8.f);
        CHECK(!player.is_playing(wound));
        of_flow[flow == 1.f] = marks;
    }
    CHECK(of_flow[0] >= 10 && of_flow[0] < of_flow[1] && of_flow[1] <= 80, "%u %u", of_flow[0], of_flow[1]);
}

TEST(knife_kills, side_is_where_the_player_is)
{
    const Fvector ahead{0.f, 0.f, 1.f};
    CHECK(KnifeKill::SideOf(ahead, {0.f, 0.f, 1.f}) == Side::Behind);
    CHECK(KnifeKill::SideOf(ahead, {0.1f, 0.f, -1.f}) == Side::Front);
    CHECK(KnifeKill::SideOf(ahead, {1.f, 0.f, 0.2f}) == Side::Left);
    CHECK(KnifeKill::SideOf(ahead, {-1.f, 0.f, 0.2f}) == Side::Right);
}
