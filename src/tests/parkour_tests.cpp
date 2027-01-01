// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The parkour: what of the things before a man is an obstacle he gets over, and the motions that ship, fitted to every
// obstacle they are for.
#include "xrCore/xrCore.h"

#include "xrGame/player/Parkour.h"
#include "check.h"

namespace
{
// A convex body between two outlines of four corners.
struct Block
{
    Fvector points[8];
    Fvector faces[6];
    Fvector edges[12];
    bool bears{true};

    static Block Box(const Fvector& low, const Fvector& high)
    {
        Block block;
        for (u32 i = 0; i < 8; ++i)
            block.points[i] = {i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
        return block.Build();
    }
    // Its top rises from the one height to the other along the way.
    static Block Slope(float from, float to, float low, float high)
    {
        Block block = Box({-3.f, -1.f, from}, {3.f, low, to});
        block.points[6].y = block.points[7].y = high;
        return block.Build();
    }
    Block& Turn(float angle)
    {
        const Fmatrix about = Fmatrix().rotateY(angle);
        for (Fvector& point : points)
            about.transform_tiny(point);
        return Build();
    }
    Block& Build()
    {
        constexpr u32 corners[][3]{{0, 1, 2}, {4, 5, 6}, {0, 1, 4}, {2, 3, 6}, {0, 2, 4}, {1, 3, 5}};
        for (u32 i = 0; i < 6; ++i)
            faces[i].mknormal(points[corners[i][0]], points[corners[i][1]], points[corners[i][2]]);
        u32 edge = 0;
        for (u32 i = 0; i < 8; ++i)
            for (const u32 along : {1u, 2u, 4u})
                if (!(i & along))
                    edges[edge++].sub(points[i | along], points[i]).normalize();
        return *this;
    }
    BoxSweep::Body Body() const { return {points, faces, edges, 0.f}; }
};

class Yard final : public ObstacleRoom
{
public:
    Yard(std::initializer_list<Block> blocks) : m_blocks(blocks)
    {
        m_blocks.push_back(Block::Box({-20.f, -5.f, -20.f}, {20.f, 0.f, 0.3f})); // the ground he stands on
    }

    ObstacleFace Look(const BoxSweep::Box& box, const Fvector& way) const override
    {
        BoxSweep::Touch first;
        ObstacleFace face;
        for (const Block& block : m_blocks)
        {
            const float before = first.time;
            BoxSweep::meets(box, way, block.Body(), first);
            if (first.time < before)
                face.bears = block.bears;
        }
        face.share = first.time;
        face.normal = first.normal;
        return face;
    }
    bool IsFree(const BoxSweep::Box& box) const override
    {
        Fvector out;
        return std::ranges::none_of(
            m_blocks, [&](const Block& block) { return BoxSweep::way_out(box, block.Body(), out) && out.magnitude() > 0.005f; });
    }

private:
    xr_vector<Block> m_blocks;
};

const Block ground = Block::Box({-20.f, -5.f, 0.3f}, {20.f, 0.f, 20.f});

Block fence(float height, float thick = 0.2f, float at = 0.7f)
{
    return Block::Box({-3.f, -1.f, at}, {3.f, height, at + thick});
}

ObstacleSearch searches()
{
    ObstacleSearch search;
    search.reach = 1.f;
    search.lowest = 0.3f;
    search.highest = 2.55f;
    search.drop = 2.5f;
    return search;
}

std::optional<Obstacle> find(const Yard& yard, pcstr* miss = nullptr)
{
    ObstacleSearch search = searches();
    const auto found = search.Find(BodyFrame(), yard);
    if (miss)
        *miss = search.miss;
    return found;
}

// So high and so deep, with level ground behind it when it ends.
Obstacle open_obstacle(float height, float depth, bool ends, float distance = 0.5f)
{
    Obstacle obstacle{.distance = distance, .top = height, .depth = depth, .ends = ends, .headroom = 2.f};
    if (depth > 0.24f)
    {
        obstacle.on_top = Stance::Upright;
        obstacle.holds = depth - 0.05f;
    }
    if (ends)
    {
        obstacle.behind.fill({0.f, Stance::Upright});
        obstacle.spots = Obstacle::most_spots;
    }
    return obstacle;
}

pcstr miss_of(const Yard& yard)
{
    pcstr miss = "";
    return find(yard, &miss) ? "found" : miss;
}

const Parkour& parkour()
{
    static const Parkour loaded = [] {
        const CInifile settings(GRIZZLY_TESTS_FOLDER
            "/../../packaging/dead-air-x64/compatibility/gamedata/configs/items/items/items_anm_parkour.ltx");
        Parkour made;
        made.Load(settings);
        return made;
    }();
    return loaded;
}
} // namespace

TEST(parkour, a_fence_is_measured_from_the_feet)
{
    for (const float height : {0.4f, 0.75f, 1.f, 1.33f, 1.8f, 2.5f})
        for (const float thick : {0.05f, 0.2f, 0.55f})
        {
            const auto found = find({ground, fence(height, thick)});
            CHECK(found);
            if (!found)
                continue;
            CHECK_NEAR(found->distance, 0.7f, 0.01f);
            CHECK_NEAR(found->top, height, 0.01f);
            CHECK(found->ends);
            CHECK_NEAR(found->depth, thick, 0.11f);
            CHECK(found->spots == Obstacle::most_spots);
            const auto down = found->Behind(1.35f);
            CHECK(down && down->stance == Stance::Upright && _abs(down->floor) < 0.01f);
            CHECK(found->headroom > 1.8f);
            CHECK(found->on_top.has_value() == (thick > 0.1f));
        }
}

TEST(parkour, a_car_is_climbed_onto_and_its_far_side_is_known)
{
    // A roof 1.5 m high behind a bonnet of 0.9.
    const auto bonnet = find({ground, Block::Box({-1.f, 0.f, 0.6f}, {1.f, 0.9f, 1.8f}), Block::Box({-1.f, 0.f, 1.8f}, {1.f, 1.5f, 4.f})});
    CHECK(bonnet && !bonnet->ends && bonnet->on_top == Stance::Upright);
    if (bonnet)
        CHECK_NEAR(bonnet->top, 0.9f, 0.01f);
    const auto roof = find({ground, Block::Box({-1.f, 0.f, 0.6f}, {1.f, 1.5f, 3.f})});
    CHECK(roof && !roof->ends && roof->on_top == Stance::Upright && roof->holds > 1.f);
}

TEST(parkour, a_wall_on_the_top_stops_him_before_it)
{
    for (const float ledge : {0.6f, 0.9f, 1.2f})
        for (const float height : {0.6f, 1.2f, 2.f})
        {
            const auto found = find({ground, fence(height, 5.f), fence(6.f, 0.1f, 0.7f + ledge)});
            CHECK(found && !found->ends && found->on_top == Stance::Upright);
            if (!found)
                continue;
            CHECK(found->holds > ledge - 0.4f && found->holds < ledge - 0.16f);
            for (const float speed : {0.f, 1.5f, 5.f})
                if (const auto onto = parkour().Choose(*found, {.speed = speed, .weight = 0.5f}))
                    CHECK(onto->move->motion.Feet(1.f, onto->place).z < found->distance + ledge - 0.16f);
        }
    // Someone stands on it.
    Block creature = Block::Box({-0.3f, 1.f, 1.2f}, {0.3f, 2.8f, 1.8f});
    creature.bears = false;
    const auto taken = find({ground, fence(1.f, 5.f), creature});
    CHECK(taken && taken->holds < 0.35f);
}

TEST(parkour, what_is_no_obstacle)
{
    CHECK(!xr_strcmp(miss_of({ground}), "nothing there"));
    CHECK(!xr_strcmp(miss_of({ground, fence(6.f)}), "a wall"));
    // A window sill with no room for a man, and one with it.
    CHECK(!find({ground, fence(1.f), Block::Box({-3.f, 1.6f, 0.7f}, {3.f, 5.f, 0.9f})}));
    CHECK(find({ground, fence(1.f), Block::Box({-3.f, 2.1f, 0.7f}, {3.f, 5.f, 0.9f})}));
    // Under a ceiling nobody gets higher.
    CHECK(!find({ground, fence(1.8f), Block::Box({-3.f, 2.2f, -3.f}, {3.f, 3.f, 3.f})}));
    // Stairs, a slope and a mound are walked up.
    CHECK(!find({ground, fence(0.2f, 5.f, 0.4f), fence(0.4f, 5.f, 0.7f), fence(0.6f, 5.f, 1.f), fence(0.8f, 5.f, 1.3f)}));
    CHECK(!find({ground, Block::Slope(0.3f, 2.f, 0.f, 1.5f)}));
    // A pole, and what stands too much aslant.
    CHECK(!find({ground, Block::Box({-0.04f, 0.f, 0.7f}, {0.04f, 1.f, 0.78f})}));
    CHECK(!find({ground, fence(1.f, 0.2f, 0.4f).Turn(deg2rad(65.f))}));
    Block loose = fence(1.f);
    loose.bears = false;
    CHECK(!xr_strcmp(miss_of({ground, loose}), "it gives way"));
}

TEST(parkour, he_goes_over_a_fence_aslant_no_more_than_so)
{
    ObstacleSearch search = searches();
    for (const float angle : {-45.f, -20.f, 20.f, 45.f})
    {
        const Yard yard{ground, fence(1.f, 0.2f, 0.5f).Turn(deg2rad(angle))};
        const auto found = search.Find(BodyFrame(), yard);
        CHECK(found);
        if (!found)
            continue;
        const Fvector across = Fvector().setHP(0.f, 0.f);
        Fvector square;
        Fmatrix().rotateY(deg2rad(angle)).transform_dir(square, across);
        CHECK(std::acos(clampr(found->way.dotproduct(square), -1.f, 1.f)) < search.aslant + deg2rad(3.f));
    }
}

TEST(parkour, the_ground_behind_a_fence_is_looked_at)
{
    const auto deep = find({fence(1.f), Block::Box({-20.f, -5.f, 0.3f}, {20.f, -1.5f, 20.f})});
    CHECK(deep && deep->spots == Obstacle::most_spots);
    if (deep)
        CHECK_NEAR(deep->Behind(0.6f)->floor, -1.5f, 0.02f);
    const auto abyss = find({fence(1.f)});
    CHECK(abyss && !abyss->spots);
    const auto walled = find({ground, fence(1.f), fence(4.f, 1.f, 1.2f)}); // a wall right behind it
    CHECK(walled && !walled->spots);
    const auto roofed = find({ground, fence(0.8f), Block::Box({-3.f, 1.73f, 0.5f}, {3.f, 3.f, 5.f})});
    const auto under_roof = roofed ? roofed->Behind(0.4f) : std::nullopt;
    CHECK(under_roof && under_roof->stance == Stance::Crouched);

    // Another fence, a creature and an edge farther on: only who ends before them goes over.
    Block creature = Block::Box({-0.3f, 0.f, 1.9f}, {0.3f, 1.8f, 2.5f});
    creature.bears = false;
    const Block near_ground = Block::Box({-20.f, -5.f, 0.3f}, {20.f, 0.f, 1.9f});
    for (const Yard& yard : {Yard{ground, fence(1.f), fence(1.f, 0.2f, 1.9f)}, Yard{ground, fence(1.f), creature},
             Yard{near_ground, fence(1.f)}})
    {
        const auto found = find(yard);
        CHECK(found && found->Behind(0.6f) && !found->Behind(1.35f));
        if (!found)
            continue;
        const auto choice = parkour().Choose(*found, {.speed = 5.f, .weight = 0.5f});
        CHECK(choice && choice->move->motion.Feet(1.f, choice->place).z < 1.9f - 0.16f);
    }
    // The ground goes up behind it, and he with it.
    const auto uphill = find({ground, fence(1.f), Block::Slope(1.f, 5.f, 0.f, 1.6f)});
    CHECK(uphill && uphill->Behind(1.35f) && uphill->Behind(1.35f)->floor > 0.45f);
}

TEST(parkour, who_only_walks_on_is_not_led_over_an_edge)
{
    const Block below = Block::Box({-20.f, -9.f, 0.3f}, {20.f, -1.8f, 20.f});
    for (const float speed : {1.5f, 5.f})
    {
        const Parkour::Asker walks{.speed = speed, .by_itself = true}, jumps{.speed = speed};
        for (const float thick : {0.2f, 0.4f})
        {
            const auto parapet = find({below, fence(0.6f, thick)}), curb = find({ground, fence(0.6f, thick)});
            CHECK(parapet && curb);
            if (!parapet || !curb)
                continue;
            CHECK(!parkour().Choose(*parapet, walks));
            CHECK(parkour().Choose(*parapet, jumps).has_value() == (speed > 3.5f || thick > 0.3f));
            CHECK(parkour().Choose(*curb, walks).has_value() == (speed > 3.5f || thick > 0.3f));
        }
    }
}

TEST(parkour, where_he_ends_is_looked_at_again)
{
    BodyFrame there;
    there.position = {0.f, 0.f, 3.f};
    CHECK(ObstacleSearch::HasRoom(there, Stance::Upright, Yard{ground}));
    CHECK(ObstacleSearch::HasRoom(there, Stance::Upright, Yard{ground, fence(0.18f, 1.f, 2.5f)}));
    CHECK(!ObstacleSearch::HasRoom(there, Stance::Upright, Yard{ground, fence(1.f, 0.1f, 3.f)}));
    const Yard low{ground, Block::Box({-3.f, 1.3f, 2.f}, {3.f, 3.f, 4.f})};
    CHECK(!ObstacleSearch::HasRoom(there, Stance::Upright, low) && ObstacleSearch::HasRoom(there, Stance::Low, low));
}

TEST(parkour, the_motions_that_ship_are_whole)
{
    CHECK(parkour() && parkour().Moves().size() == 13 && parkour().Sliding());
    const CInifile settings(GRIZZLY_TESTS_FOLDER
        "/../../packaging/dead-air-x64/compatibility/gamedata/configs/items/items/items_anm_parkour.ltx");
    for (const ParkourMove& move : parkour().Moves())
    {
        CHECK(!move.hands.size() || settings.line_exist(parkour().hands, move.hands));
        CHECK(!move.events.empty() && move.events.back().share < 1.f);
        CHECK(move.stamina > 0.f && move.stamina_by_weight > 0.f && move.stamina + move.stamina_by_weight < 0.5f);
    }
}

// From a stand, at a walk and on the run there is a motion over a fence of every height, and one onto a roof of it.
TEST(parkour, every_height_has_its_motion)
{
    for (const float speed : {0.f, 1.5f, 5.f})
        for (float height = 0.36f; height < 2.54f; height += 0.02f)
        {
            Obstacle obstacle = open_obstacle(height, 0.2f, true);
            const Parkour::Asker asker{.speed = speed, .weight = 0.5f, .stamina = 1.f};
            const auto over = parkour().Choose(obstacle, asker);
            // What is low is stepped onto, thin as it is, only on the run is it passed over.
            CHECK(over.has_value() == (speed > 3.5f || height > 0.68f));
            CHECK(!over || over->move->motion.GoesOver());
            obstacle = open_obstacle(height, 1.2f, false);
            const auto onto = parkour().Choose(obstacle, asker);
            CHECK(onto && !onto->move->motion.GoesOver());
            // Who has no breath left stays below.
            CHECK(!parkour().Choose(obstacle, {.speed = speed, .weight = 0.5f, .stamina = 0.02f}));
            // Nor who has enough only for a cost his outfit does not raise.
            const float enough = onto ? onto->stamina + 0.03f : 0.f;
            CHECK(!onto || onto->stamina < 0.03f ||
                !parkour().Choose(obstacle, {.weight = 0.5f, .stamina = enough, .costs = 40.f}));
        }
}

TEST(parkour, the_higher_the_harder)
{
    const auto choose = [](float height, float speed, float weight) {
        return *parkour().Choose(
            open_obstacle(height, 1.2f, false, 0.6f), {.speed = speed, .weight = weight, .stamina = 1.f});
    };
    for (const float speed : {0.f, 5.f})
        for (float height = 0.4f; height < 2.4f; height += 0.4f)
        {
            CHECK(choose(height, speed, 0.5f).stamina <= choose(height + 0.4f, speed, 0.5f).stamina + 1e-5f);
            CHECK(choose(height, speed, 0.2f).stamina < choose(height, speed, 0.9f).stamina);
            CHECK(choose(height, speed, 0.2f).seconds < choose(height, speed, 0.9f).seconds);
        }
}

// Every motion says how far the view turns in it. The view never passes that, is free on the way back, and comes back by
// and by if it was beyond.
TEST(parkour, a_motion_holds_the_view)
{
    for (const ParkourMove& move : parkour().Moves())
    {
        CHECK(move.look.aside > 0.f && move.look.aside < deg2rad(60.f) && move.look.up_and_down > 0.f);
        CHECK(move.hands.empty() || move.look.aside < deg2rad(30.f));
    }
    CHECK(parkour().Sliding().look.aside < deg2rad(60.f));

    const float most = deg2rad(25.f);
    for (const float way : {1.f, -1.f})
    {
        CHECK_NEAR(LookLimit::Turn(0.f, way * 0.01f, most), way * 0.01f, 2e-4f);
        CHECK_NEAR(LookLimit::Turn(-way * most, way * 0.01f, most), way * 0.01f, 1e-4f);
        float off = 0.f;
        for (u32 i = 0; i < 100; ++i)
            off += LookLimit::Turn(off, way * 0.05f, most);
        CHECK(off * way <= most && off * way > most * 0.99f);
        CHECK(fis_zero(LookLimit::Turn(way * PI_DIV_2, way * 0.05f, most)));
        CHECK_NEAR(LookLimit::Turn(0.f, way * PI, most), way * most, 2e-3f);
        CHECK_NEAR(LookLimit::Back(way * PI_DIV_2, most, 0.5f), way * (most + PI_DIV_2) * 0.5f, 1e-5f);
        CHECK_NEAR(LookLimit::Back(way * 0.1f, most, 0.f), way * 0.1f, 1e-6f);
    }
}

// Where the eye would be, had it no place of its own: the back goes up from the hips, bent as PosedBody bends it.
Fvector eye_of_body(const BodyPose& pose)
{
    constexpr float back[] = {0.1f, 0.13f, 0.13f, 0.16f, 0.08f}, over_head = 0.126f; // metres
    Fmatrix turn, bend, bank;
    turn.rotation(Fvector{1.f, 0.f, 0.f}, pose.hips.turn);
    bank.rotation(Fvector{0.f, 0.f, 1.f}, -pose.hips.bank);
    turn.mulA_43(bank);
    bend.rotation(Fvector{1.f, 0.f, 0.f}, pose.curl / float(std::size(back)));
    Fvector place = pose.hips.place;
    for (const float bone : back)
    {
        place.mad(turn.j, bone);
        turn.mulB_43(bend);
    }
    return place.mad(turn.j, over_head);
}

// Whatever the obstacle, he begins where he stands and ends on his feet where he is to be, his legs and arms are long
// enough, no foot is inside of what he climbs, the eye is where the head of the body is, and nothing jumps.
TEST(parkour, a_motion_fits_every_obstacle_it_is_for)
{
    constexpr float leg = 1.08f; // metres
    constexpr u32 parts = 100;
    for (const ParkourMove& move : parkour().Moves())
    {
        const bool over = move.motion.GoesOver(), runs = move.speed > 0.f;
        const float written = move.motion.Distance();
        for (const float height : {move.lowest, (move.lowest + move.highest) * 0.5f, move.highest})
            for (const float distance : {runs ? written * 0.8f : 0.3f, written, runs ? written * 1.15f : written + 0.35f})
                for (const float depth : over ? std::initializer_list<float>{0.05f, move.deepest} : std::initializer_list<float>{0.35f, flt_max})
                    for (const float ground : over ? std::initializer_list<float>{-0.4f, 0.f} : std::initializer_list<float>{0.f})
                    {
                        const float beyond = ObstacleMotion::DownTo(ground, height);
                        const ObstacleMotion::Place place{.distance = distance, .top = height, .depth = depth, .beyond = beyond,
                            .entered = runs ? move.motion.Enters(distance) : 0.f};
                        const auto share_of = [&](u32 i) { return place.entered + (1.f - place.entered) * float(i) / float(parts); };
                        // Coming in late he is in the middle of his first stride.
                        const Fvector start = move.motion.Feet(place.entered, place);
                        CHECK_NEAR(start.z, 0.f, 0.02f);
                        CHECK(_abs(start.y) < 0.12f);
                        const Fvector end = move.motion.Feet(1.f, place);
                        CHECK_NEAR(end.y, over ? beyond : height, 0.02f);
                        if (over)
                            CHECK(end.z > distance + depth + 0.15f);
                        else
                            CHECK(end.z > distance && (depth > 1.f || end.z < distance + depth));

                        BodyPose before = move.motion.At(place.entered, place);
                        const float tick = move.motion.Seconds(place) * (1.f - place.entered) / float(parts);
                        float worst_leg = 0.f, leg_at = 0.f, worst_step = 0.f, step_at = 0.f, worst_eye = 0.f, deepest_foot = 0.f, eye_off = 0.f;
                        for (u32 i = 0; i <= parts; ++i)
                        {
                            const BodyPose now = move.motion.At(share_of(i), place);
                            for (const BodyPose::Side side : {BodyPose::Left, BodyPose::Right})
                            {
                                const Fvector& foot = now.feet[side].place;
                                if (const float length = foot.distance_to(now.hips.place); length > worst_leg)
                                {
                                    worst_leg = length;
                                    leg_at = share_of(i) * move.motion.Seconds();
                                }
                                if (const float speed = foot.distance_to(before.feet[side].place) / tick; speed > worst_step)
                                {
                                    worst_step = speed;
                                    step_at = share_of(i) * move.motion.Seconds();
                                }
                                if (foot.z > distance + 0.02f && foot.z < distance + depth - 0.02f)
                                    deepest_foot = _max(deepest_foot, height - foot.y);
                            }
                            worst_eye = _max(worst_eye, now.eye.place.distance_to(before.eye.place) / tick);
                            eye_off = _max(eye_off, now.eye.place.distance_to(eye_of_body(now)));
                            before = now;
                        }
                        const bool good = worst_leg < leg && worst_step < (runs ? 15.f : 12.f) && worst_eye < 8.f && deepest_foot < 0.05f && eye_off < 0.13f;
                        if (!good)
                            printf("  %s: height %.2f, distance %.2f, depth %.2f, beyond %.1f: leg %.2f at %.2f, foot %.1f m/s at %.2f, eye %.1f m/s, foot %.2f inside, eye %.2f off the head\n",
                                move.name.c_str(), height, distance, _min(depth, 9.f), beyond, worst_leg, leg_at, worst_step, step_at,
                                worst_eye, deepest_foot, eye_off);
                        CHECK(good);
                    }
    }
}

// Palms stay on the edge while the body goes over them, however high it is.
TEST(parkour, palms_stay_where_they_are_put)
{
    for (const ParkourMove& move : parkour().Moves())
    {
        if (!move.hands.size())
            continue;
        const float written = move.motion.Distance();
        float table_top = 0.f;
        for (const ParkourMove::Event& event : move.events)
            if (event.sign == ParkourMove::Sign::LeftPalm)
                table_top = move.motion.Written(event.share + 0.02f).hands[BodyPose::Left].y;
        CHECK(table_top > 0.f);
        for (const float height : {move.lowest, move.highest})
        {
            const ObstacleMotion::Place place{.distance = written * 0.9f, .top = height, .depth = 0.3f,
                .entered = move.motion.Enters(written * 0.9f)};
            for (const ParkourMove::Event& event : move.events)
            {
                if (event.sign != ParkourMove::Sign::LeftPalm)
                    continue;
                const Fvector palm = move.motion.At(event.share + 0.02f, place).hands[BodyPose::Left];
                CHECK_NEAR(palm.y, height, 0.12f);
                CHECK(_abs(palm.z - place.distance) < 0.35f);
            }
        }
    }
}

TEST(parkour, under_a_beam_and_where_nobody_stands_up_he_stays_low)
{
    const ParkourMove* climb = nullptr;
    for (const ParkourMove& move : parkour().Moves())
        if (!xr_strcmp(move.name.c_str(), "parkour_climb_high"))
            climb = &move;
    CHECK(climb);
    if (!climb)
        return;
    const ObstacleMotion::Place place{.distance = 0.5f, .top = 1.3f, .depth = flt_max, .headroom = 1.25f, .ends_at = 1.1f};
    for (float share = 0.f; share <= 1.f; share += 0.02f)
    {
        const BodyPose pose = climb->motion.At(share, place);
        if (pose.eye.place.z > 0.6f)
            CHECK(pose.eye.place.y < 1.3f + 1.25f);
    }
    CHECK_NEAR(climb->motion.At(1.f, place).eye.place.y, 1.3f + 1.09f, 0.03f);
}
