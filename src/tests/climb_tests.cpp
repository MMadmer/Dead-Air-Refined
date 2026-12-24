// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Bodies on walls and ceilings: their headings there (BodyLevel.h), their leaps from one surface to another (Leap.h), and
// ways over a level that is drawn here, gone from end to end.
#include "xrCore/xrCore.h"

#include "boxed_level.h"
#include "check.h"

#include "Common/math/BallSweep.h"
#include "Common/world/BodyLevel.h"
#include "xrNav/ClimbBody.h"
#include "xrNav/Foothold.h"
#include "xrNav/Mover.h"

#include <algorithm>
#include <initializer_list>
#include <map>
#include <string_view>

namespace
{
constexpr float Gravity = 9.81f;
constexpr Fvector Up{0.f, 1.f, 0.f}, Down{0.f, -1.f, 0.f}, Right{1.f, 0.f, 0.f}, Left{-1.f, 0.f, 0.f}, Ahead{0.f, 0.f, 1.f},
    Back{0.f, 0.f, -1.f};

Fvector any_direction(tests::Random& random)
{
    Fvector result;
    do
        result.set(random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f));
    while (result.square_magnitude() < .01f || result.square_magnitude() > 1.f);
    return result.normalize();
}

// What a body with a heading has when it has gone over surfaces with these "up", evenly from each to the next.
float heading_over(std::initializer_list<Fvector> ups)
{
    constexpr int steps = 12;
    float heading = 0.f;
    Fvector up = *ups.begin();
    for (const Fvector& next : ups)
    {
        const Fvector begin = up;
        for (int step = 1; step <= steps; ++step)
        {
            const Fvector now = Fvector().lerp(begin, next, float(step) / steps).normalize();
            heading += BodyLevel::turned(up, now);
            up = now;
        }
    }
    return angle_normalize_signed(heading);
}

// An elevation with a character for a metre. What is # is solid and goes on across the drawing, and the lowest row is the
// ground. A letter is a place on the solid next to it: below it, above it, to the left or to the right, the first there is.
class DrawnLevel : public tests::BoxedLevel
{
    std::map<char, Nav::SurfacePlace> m_places;

public:
    DrawnLevel(const std::initializer_list<std::string_view> rows)
    {
        const std::span<const std::string_view> drawing(rows.begin(), rows.size());
        const auto solid = [&](const size_t row, const size_t column) {
            return row < drawing.size() && column < drawing[row].size() && drawing[row][column] == '#';
        };
        ground();
        for (size_t row = 0; row + 1 < drawing.size(); ++row)
        {
            const float y = float(drawing.size() - 2 - row), left = -float(drawing[row].size() / 2);
            for (size_t column = 0; column < drawing[row].size(); ++column)
            {
                if (solid(row, column))
                {
                    const size_t begin = column;
                    while (solid(row, column + 1))
                        ++column;
                    const Fvector low{left + float(begin), y, -22.4f}, high{left + float(column + 1), y + 1.f, 22.4f};
                    if (y > 0.f)
                        box(low, high);
                    else
                        building(low, high);
                }
                else if (const char letter = drawing[row][column]; letter != ' ')
                {
                    const Fvector ups[]{Up, Down, Right, Left};
                    const bool there[]{solid(row + 1, column), solid(row - 1, column), solid(row, column - 1), solid(row, column + 1)};
                    const Fvector up = ups[std::ranges::find(there, true) - std::begin(there)];
                    const Fvector middle{left + float(column) + .5f, y + .5f, .3f};
                    m_places[letter] = {Fvector().mad(middle, up, -.5f), up};
                }
            }
        }
    }

    const Nav::SurfacePlace& operator[](const char letter) const { return m_places.at(letter); }

    tests::Faces around(const Fvector& place, const float reach) const
    {
        Fbox box;
        box.set(place, place);
        box.grow(reach);
        return level(box);
    }
    tests::Faces around(const Nav::Leap& leap) const { return level(Nav::Foothold::box_of(leap, tests::Crawler)); }
};

// What a body met on its way over a level.
struct Crawled
{
    bool arrives{}, on_floor{}, on_wall{}, on_ceiling{}, in_air{};
};

// Goes a line frame by frame, as a creature does.
Crawled crawl(const DrawnLevel& level, const Nav::SurfacePlace& from, const xr_vector<Nav::PathPoint>& line)
{
    constexpr float speed = 3.f, frame = 1.f / 60.f, radius = tests::Crawler;
    // Over an edge a body leans before it is there.
    constexpr float nearest = .6f * radius;
    Crawled result;
    Nav::ClimbBody body;
    body.put(from);
    float heading = 0.f;
    u32 point = 0;
    for (int frames = 0; frames < 3600 && !result.arrives; ++frames)
    {
        const Nav::SurfacePlace before = body.now();
        const Fvector looked = BodyLevel::from_level(before.up, Fvector().setHP(heading, 0.f));
        if (body.in_air())
        {
            result.in_air = true;
            body.fly(frame);
        }
        else
        {
            result.on_floor |= before.up.y > .99f;
            result.on_wall |= std::fabs(before.up.y) < .01f;
            result.on_ceiling |= before.up.y < -.99f;
            const Nav::Step step = Nav::advance(line, before.position, point, speed * frame);
            const MotionTarget target = Nav::target_of(step, line, point, speed);
            if (target.mode == Locomotion::Forced)
            {
                const auto landing = Nav::Foothold::below(level.around(before.position, 8.f), before, radius, 8.f);
                CHECK(landing);
                if (!landing)
                    return result;
                body.leap(Nav::Leap::fall(before, *landing, Gravity));
                body.rest();
            }
            else
                body.go({target.point, Nav::up_at(line, point, target.point)}, frame);
            result.arrives = target.last && target.point.similar(line.back().position, .01f);
        }
        heading += body.turned();

        // It goes through nothing, and looks where it looked.
        const Nav::SurfacePlace& now = body.now();
        const Fvector middle = Fvector().mad(now.position, now.up, radius);
        const tests::Faces faces = level.around(now.position, 2.f * radius);
        CHECK(std::ranges::none_of(faces, [&](const auto& face) { return BallSweep::distance_sqr(middle, face) < _sqr(nearest); }),
            "at %f %f", now.position.x, now.position.y);
        const auto angle = [](const Fvector& a, const Fvector& b) { return std::acos(clampr(a.dotproduct(b), -1.f, 1.f)); };
        const Fvector looks = BodyLevel::from_level(now.up, Fvector().setHP(heading, 0.f));
        CHECK(angle(looked, looks) < angle(before.up, now.up) + .02f, "at %f %f", now.position.x, now.position.y);

        // Who is found at the same place again is on the same surface.
        const bool flat = std::max({std::fabs(now.up.x), std::fabs(now.up.y), std::fabs(now.up.z)}) > .9999f;
        if (body.in_air() || !flat)
            continue;
        CHECK(Nav::Foothold::bears(faces, now, radius));
        const auto again = Nav::Foothold::nearest(faces, now.position, radius, radius);
        CHECK(again && again->up.similar(now.up, .02f), "at %f %f", now.position.x, now.position.y);
    }
    return result;
}
} // namespace

TEST(climb, the_level_of_a_surface)
{
    tests::Random random;
    for (int round = 0; round < 200; ++round)
    {
        const Fvector up = any_direction(random), direction = any_direction(random);
        const Fmatrix level = BodyLevel::axes(up);
        CHECK(level.j.similar(up, 1e-5f));
        CHECK_NEAR(level.i.dotproduct(level.j), 0.f, 1e-4f);
        CHECK_NEAR(level.i.magnitude(), 1.f, 1e-4f);
        CHECK(Fvector().crossproduct(level.i, level.j).similar(level.k, 1e-4f));
        CHECK(BodyLevel::to_level(up, up).similar(Up, 1e-4f));
        CHECK(BodyLevel::from_level(up, BodyLevel::to_level(up, direction)).similar(direction, 1e-4f));
    }
    // On the ground the world is what it is.
    const Fvector direction{.3f, -.5f, .8f};
    CHECK(BodyLevel::to_level(Up, direction).similar(direction, 1e-6f));
}

TEST(climb, a_heading_goes_with_the_body)
{
    // Over the floor, a wall, the ceiling, the wall across and down again: ahead is where it was.
    CHECK_NEAR(heading_over({Up, Back, Down, Ahead, Up}), 0.f, .01f);
    CHECK_NEAR(heading_over({Up, Right, Down, Left, Up}), 0.f, .01f);
    CHECK_NEAR(heading_over({Up, Right, Up}), 0.f, .01f);
    // Round a corner of a box it is turned by a right angle, one way or the other.
    CHECK_NEAR(std::fabs(heading_over({Up, Right, Ahead, Up})), PI_DIV_2, .01f);
    CHECK_NEAR(heading_over({Up, Right, Ahead, Up}), -heading_over({Up, Ahead, Right, Up}), .01f);

    // On any way the direction in the world is the one that was carried along.
    tests::Random random;
    Fvector up = Up, direction = Ahead;
    float heading = direction.getH();
    for (int step = 0; step < 300; ++step)
    {
        const Fvector next = Fvector().mad(up, any_direction(random), .2f).normalize();
        heading += BodyLevel::turned(up, next);
        direction = BodyLevel::carried(up, next, direction).normalize();
        up = next;
        CHECK_NEAR(direction.dotproduct(up), 0.f, 1e-3f);
        CHECK(BodyLevel::from_level(up, Fvector().setHP(heading, 0.f)).similar(direction, .01f), "step %d", step);
    }
}

TEST(climb, the_least_leap)
{
    using Nav::Leap;

    // Straight down from a ceiling it only lets go.
    const std::optional<Leap> drop = Leap::least({{0.f, 3.f, 0.f}, Down}, {{0.f, 0.f, 0.f}, Up}, Gravity);
    CHECK(drop);
    if (drop)
    {
        CHECK_NEAR(drop->duration(), std::sqrt(6.f / Gravity), .001f);
        CHECK_NEAR(drop->velocity(0.f).magnitude(), 0.f, .01f);
    }
    // From a wall it falls too, however little there is under it.
    for (const float deep : {4.f, .5f, 0.f})
    {
        const Leap fall = Leap::fall({{0.f, deep, 0.f}, Right}, {{.5f, 0.f, 0.f}, Up}, Gravity);
        CHECK(fall.velocity(0.f).x > 0.f && fall.velocity(fall.duration()).y < 0.f, "%f", deep);
        CHECK(fall.at(fall.duration()).similar(fall.to().position, .001f), "%f", deep);
        if (deep > 0.f)
            CHECK_NEAR(fall.velocity(0.f).y, 0.f, .01f);
    }
    // Never up into the ceiling it hangs from.
    const std::optional<Leap> aside = Leap::least({{0.f, 3.f, 0.f}, Down}, {{4.f, 0.f, 0.f}, Up}, Gravity);
    CHECK(aside);
    if (aside)
        CHECK(aside->velocity(0.f).y < .01f);
    // From wall to wall.
    const std::optional<Leap> across = Leap::least({{0.f, 2.f, 0.f}, Right}, {{3.f, 2.f, 0.f}, Left}, Gravity);
    CHECK(across);
    if (across)
    {
        CHECK_NEAR(across->duration(), std::sqrt(6.f / Gravity), .001f);
        CHECK(across->at(across->duration()).similar({3.f, 2.f, 0.f}, .001f));
        CHECK(across->hastened(2.f).at(across->duration() / 2.f).similar({3.f, 2.f, 0.f}, .001f));
    }
    // Onto a wall that looks away, and onto a ceiling that is lower than the feet.
    CHECK(!Leap::least({{0.f, 0.f, 0.f}, Up}, {{3.f, 0.f, 0.f}, Right}, Gravity));
    CHECK(!Leap::least({{0.f, 3.f, 0.f}, Up}, {{3.f, 0.f, 0.f}, Down}, Gravity));

    tests::Random random;
    int leaps = 0;
    for (int round = 0; round < 500; ++round)
    {
        const Nav::SurfacePlace from{any_direction(random) * random(0.f, 5.f), any_direction(random)};
        const Nav::SurfacePlace to{any_direction(random) * random(0.f, 5.f), any_direction(random)};
        const std::optional<Leap> leap = Leap::least(from, to, Gravity);
        if (!leap)
            continue;
        ++leaps;
        const float time = leap->duration();
        CHECK(leap->at(0.f).similar(from.position, .001f));
        CHECK(leap->at(time).similar(to.position, .01f));
        CHECK(leap->velocity(0.f).dotproduct(from.up) > -.01f);
        CHECK(leap->velocity(time).dotproduct(to.up) < .01f);
    }
    CHECK(leaps > 50, "%d", leaps);
}

TEST(climb, up_turns_evenly_in_a_leap)
{
    for (const Fvector& to : {Up, Right, Down, Back})
    {
        const Nav::Leap leap({{0.f, 3.f, 0.f}, Down}, {{2.f, 0.f, 1.f}, to}, Gravity, 1.f);
        const float whole = std::acos(clampr(Down.dotproduct(to), -1.f, 1.f));
        for (int step = 0; step <= 10; ++step)
        {
            const Fvector up = leap.up(step * .1f);
            CHECK_NEAR(up.magnitude(), 1.f, 1e-4f);
            CHECK_NEAR(std::acos(clampr(up.dotproduct(Down), -1.f, 1.f)), whole * step * .1f, .01f, "step %d", step);
        }
        CHECK(leap.up(1.f).similar(to, .001f));
        CHECK(leap.up(7.f).similar(to, .001f));
    }
}

TEST(climb, over_a_roof_and_under_it)
{
    DrawnLevel yard{
        "                    ",
        "     ###########    ",
        "     ###     b      ",
        "     ###            ",
        "     ###            ",
        "     ###            ",
        "  a  ###          c ",
        "####################",
    };
    xr_vector<Nav::PathPoint> line;

    // Up the wall, over the roof and round both of its edges.
    CHECK(yard.find(yard['a'], yard['b'], line) == Nav::Outcome::Found);
    const Crawled there = crawl(yard, yard['a'], line);
    CHECK(there.arrives && there.on_floor && there.on_wall && there.on_ceiling && !there.in_air);

    // Down by the wall inside.
    CHECK(yard.find(yard['b'], yard['c'], line, {.drop = 0.f}) == Nav::Outcome::Found);
    const Crawled down = crawl(yard, yard['b'], line);
    CHECK(down.arrives && down.on_ceiling && down.on_wall && down.on_floor && !down.in_air);

    // Or it lets go.
    CHECK(yard.find(yard['b'], yard['c'], line, {.drop = 6.f}) == Nav::Outcome::Found);
    const Crawled dropped = crawl(yard, yard['b'], line);
    CHECK(dropped.arrives && dropped.on_ceiling && dropped.in_air && dropped.on_floor);
}

TEST(climb, from_wall_to_wall)
{
    const DrawnLevel gap{
        "##        ##",
        "##        ##",
        "##        ##",
        "##        ##",
        "##a      b##",
        "##        ##",
        "##   c    ##",
        "############",
    };
    const DrawnLevel barred{
        "##        ##",
        "##        ##",
        "##   ##   ##",
        "##   ##   ##",
        "##a      b##",
        "##        ##",
        "##   c    ##",
        "############",
    };
    constexpr float radius = tests::Crawler;
    for (const auto& [from, to] : {std::pair('a', 'b'), std::pair('b', 'a'), std::pair('c', 'a')})
    {
        const auto leap = Nav::Leap::least(gap[from], gap[to], Gravity);
        CHECK(leap && Nav::Foothold::lets_through(gap.around(*leap), *leap, radius), "%c %c", from, to);
    }
    const auto across = Nav::Leap::least(barred['a'], barred['b'], Gravity);
    CHECK(across && !Nav::Foothold::lets_through(barred.around(*across), *across, radius));
    CHECK(across && across->up(across->duration() / 2.f).similar(Up, .001f), "its feet are down half-way");

    // The wall is held on to from a little way off, on the side one is on, and only where there is room.
    const Nav::SurfacePlace& wall = gap['a'];
    const auto held = Nav::Foothold::nearest(gap.around(wall.position, 1.f), wall.position + wall.up * .3f, .5f, radius);
    CHECK(held && held->position.similar(wall.position, .01f) && held->up.similar(wall.up, .001f));
    CHECK(!Nav::Foothold::nearest(gap.around(wall.position, 2.f), wall.position + wall.up, .5f, radius));
    const Fvector corner{wall.position.x + .1f, 0.f, .3f};
    CHECK(!Nav::Foothold::nearest(gap.around(corner, 1.f), corner, .05f, radius));
    CHECK(!Nav::Foothold::bears(gap.around(wall.position, 1.f), {wall.position + wall.up, wall.up}, radius));
}

TEST(climb, a_body_in_the_air)
{
    // Turned right over in one long frame it looks where it does after many short ones.
    const Nav::Leap leap({{0.f, 4.f, 0.f}, Down}, {{1.f, 0.f, .5f}, Up}, Gravity, 1.f);
    float headings[2]{};
    for (const int frames : {1, 50})
    {
        Nav::ClimbBody body;
        body.put(leap.from());
        body.leap(leap);
        float& heading = headings[frames > 1];
        int flown = 0;
        for (; body.in_air() && flown < 100; ++flown)
        {
            body.fly(1.01f / float(frames));
            heading += body.turned();
        }
        CHECK(flown == frames, "%d", flown);
        CHECK(body.now().position.similar(leap.to().position) && body.now().up.similar(Up));
    }
    CHECK_NEAR(angle_normalize_signed(headings[0] - headings[1]), 0.f, .01f);
}
