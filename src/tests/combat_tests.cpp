// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The goldens are of release 1.6.8: its dispersion, its flight, what its bullets lost at faces and in walls, and the shots
// its weapons fired at different frame rates.
#include "xrCore/xrCore.h"

#include "xrGame/combat/Ballistics.h"
#include "xrGame/combat/FireClock.h"

#include "check.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include <vector>

namespace
{
constexpr combat::BounceLoss game_loss{.65f, .5f};

// The rows of a golden, its words as they stand; "-" is a hole.
std::vector<std::vector<std::string>> rows(const char* name)
{
    std::vector<std::vector<std::string>> table;
    std::ifstream file(tests::golden_folder() + "/combat/" + name);
    for (std::string line; std::getline(file, line);)
    {
        if (line.empty() || line[0] == '#')
            continue;
        std::istringstream words(line);
        auto& row = table.emplace_back();
        for (std::string word; words >> word;)
            row.push_back(word);
    }
    CHECK(!table.empty(), "%s", name);
    return table;
}

float number(const std::string& word) { return float(std::atof(word.c_str())); }

Fvector aimed(float degrees, bool up = true)
{
    const float a = deg2rad(degrees);
    return up ? Fvector{0.f, std::sin(a), std::cos(a)} : Fvector{std::sin(a), 0.f, std::cos(a)};
}

combat::Flight flight_of(float speed, const Fvector& direction, const Fvector& wind = {})
{
    combat::Flight flight;
    flight.velocity.mul(direction, speed);
    flight.wind = wind;
    flight.gravity = 9.81f;
    flight.drag = 1.5f;
    return flight;
}

// Holds the trigger for a minute of frames and counts the shots.
template <typename Frame>
int shots_of_a_minute(float interval, Frame&& frame)
{
    combat::FireClock clock;
    int shots = 0;
    for (double time = 0; time < 60.;)
    {
        const float dt = frame();
        time += dt;
        clock.advance(dt, true);
        while (clock.due())
        {
            CHECK(clock.age() <= std::max(dt, 1e-4f) + 1e-4f);
            clock.shot(interval);
            ++shots;
        }
    }
    return shots;
}
} // namespace

TEST(combat, the_rate_of_fire_is_the_configured_one)
{
    // Every rate of the game's weapons, at steady frames and at frames of any length.
    tests::Random random;
    for (const auto& row : rows("rates.txt"))
        for (size_t mode = 0; mode < 3; ++mode)
        {
            const float rpm = number(row[mode]);
            if (rpm < 1.f)
                continue;
            for (const float fps : {24.f, 30.f, 60.f, 144.f, 240.f})
                CHECK_NEAR(shots_of_a_minute(60.f / rpm, [&] { return 1.f / fps; }), rpm, rpm * .002f + 2.f, "%g rpm at %g fps", rpm, fps);
            CHECK_NEAR(shots_of_a_minute(60.f / rpm, [&] { return random(.002f, .09f); }), rpm, rpm * .002f + 2.f, "%g rpm", rpm);
        }
    for (const auto& row : rows("rate_of_fire.txt"))
    {
        const float fps = number(row[1]);
        CHECK(shots_of_a_minute(60.f / number(row[0]), [&] { return 1.f / fps; }) >= int(number(row[2])));
    }
}

TEST(combat, only_a_held_trigger_is_owed_time)
{
    combat::FireClock clock;
    clock.advance(5.f, false);
    CHECK(clock.due());
    CHECK(clock.age() == 0.f);
    // The trigger goes down within this frame.
    clock.advance(.05f, true);
    CHECK(clock.age() == 0.f);
    clock.shot(.1f);
    CHECK(!clock.due());
    // A frame of two seconds does not empty the magazine.
    clock.advance(2.f, true);
    int shots = 0;
    for (; clock.due(); ++shots)
        clock.shot(.1f);
    CHECK(shots <= 2, "%d", shots);
    // The interval goes on between two bursts.
    clock.shot(.5f);
    clock.advance(.2f, false);
    CHECK(!clock.due());
    clock.advance(.6f, false);
    CHECK(clock.due());
    CHECK(clock.age() == 0.f);
}

TEST(combat, neighbouring_bullets_draw_apart)
{
    // The first draw of a bullet decides whether it may hit the actor: over the bullets of a fight it is as even as over
    // the draws of one.
    constexpr int bullets = 100000;
    double sum = 0, squares = 0, neighbours = 0;
    float last = .5f;
    for (int i = 0; i < bullets; ++i)
    {
        combat::RandomStream stream(12345, u64(i));
        const float drawn = stream.unit();
        CHECK(drawn >= 0.f && drawn < 1.f);
        sum += drawn;
        squares += (drawn - .5) * (drawn - .5);
        neighbours += (drawn - .5) * (last - .5);
        last = drawn;
        CHECK(combat::RandomStream(12345, u64(i)).unit() == drawn);
    }
    CHECK_NEAR(sum / bullets, .5, .005);
    CHECK_NEAR(squares / bullets, 1. / 12., .002);
    CHECK_NEAR(neighbours / bullets, 0., .002);
}

TEST(combat, dispersion)
{
    for (const auto& row : rows("dispersion.txt"))
    {
        const float dispersion = number(row[0]);
        const Fvector ahead = Fvector().set(.3f, -.2f, .9f).normalize();
        Fvector right, up;
        Fvector::generate_orthonormal_basis(ahead, up, right);
        combat::RandomStream random(1, 2);
        constexpr int shots = 200000;
        std::vector<float> angles(shots);
        double sum = 0, across = 0, along = 0;
        for (float& angle : angles)
        {
            const Fvector shot = combat::scatter(ahead, dispersion, random);
            CHECK_NEAR(shot.magnitude(), 1.f, 1e-4f);
            const float x = shot.dotproduct(right), y = shot.dotproduct(up);
            angle = std::atan2(std::hypot(x, y), shot.dotproduct(ahead)) / dispersion;
            sum += angle;
            across += _sqr(double(x / dispersion));
            along += _sqr(double(y / dispersion));
        }
        std::sort(angles.begin(), angles.end());
        const double got[]{sum / shots, angles[shots / 10], angles[shots / 4], angles[shots / 2], angles[shots * 3 / 4], angles[shots * 9 / 10],
            angles[shots / 100 * 99], angles.back(), std::sqrt(across / shots), std::sqrt(along / shots)};
        for (size_t i = 0; i < std::size(got); ++i)
            CHECK_NEAR(got[i], number(row[i + 1]), .006, "column %d at %g", int(i + 1), dispersion);
    }
    // Straight up and straight down as well.
    combat::RandomStream random(3, 4);
    for (const Fvector ahead : {Fvector{0.f, 1.f, 0.f}, Fvector{0.f, -1.f, 0.f}})
        for (int i = 0; i < 100; ++i)
            CHECK(combat::scatter(ahead, .1f, random).dotproduct(ahead) >= std::cos(.1f) - 1e-4f);
}

TEST(combat, flight)
{
    for (const auto& row : rows("flight.txt"))
    {
        const combat::Flight flight =
            flight_of(number(row[0]), aimed(number(row[1])), {number(row[2]), number(row[3]), number(row[4])});
        const float time = number(row[5]);
        const Fvector at = flight.position(time);
        const Fvector was = {number(row[6]), number(row[7]), number(row[8])};
        CHECK(at.distance_to(was) < .25f, "%s m/s, %s degrees, %s s: %g %g %g", row[0].c_str(), row[1].c_str(), row[5].c_str(), VPUSH(at));
        if (row[9] != "-")
            CHECK_NEAR(flight.velocity_at(time).magnitude(), number(row[9]), .5f);
    }
}

TEST(combat, chords_keep_to_the_arc)
{
    for (const float speed : {60.f, 330.f, 900.f})
        for (const float pitch : {0.f, 40.f, 89.f, -90.f})
            for (const float dt : {.004f, .016f, .1f})
            {
                const combat::Flight flight = flight_of(speed, aimed(pitch), {8.f, 0.f, -3.f});
                float flown = 0.f;
                for (float time = 0.f; time < 2.f && flown < 500.f;)
                {
                    const combat::Chord c = combat::chord(flight, time, time + dt, 500.f - flown);
                    CHECK(c.end > time);
                    if (c.end <= time)
                        return;
                    CHECK(Fvector().mad(c.from, c.direction, c.length).distance_to(flight.position(c.end)) < .01f);
                    for (const float part : {.25f, .5f, .75f})
                    {
                        const Fvector on_chord = Fvector().mad(c.from, c.direction, c.length * part);
                        CHECK(on_chord.distance_to(flight.position(c.time_at(c.length * part))) < combat::chord_error * 1.1f);
                    }
                    flown += c.length;
                    time = c.end;
                }
                CHECK(flown <= 500.01f);
            }
}

TEST(combat, impact)
{
    // The same wall is met at the same moment, height and speed at any frame rate.
    for (const auto& row : rows("impact.txt"))
    {
        const float speed = number(row[0]), dt = 1.f / number(row[1]), wall = number(row[2]);
        const combat::Flight flight = flight_of(speed, {0.f, 0.f, 1.f});
        if (row[3] == "-" || number(row[3]) > flight.fall_time())
            continue;
        for (float time = 0.f; time < 3.f;)
        {
            const combat::Chord c = combat::chord(flight, time, time + dt, 5000.f);
            time = c.end;
            if (c.from.z + c.direction.z * c.length < wall)
                continue;
            const float distance = (wall - c.from.z) / c.direction.z, moment = c.time_at(distance);
            CHECK_NEAR(moment, number(row[3]), .001f, "%g m/s, %g m", speed, wall);
            CHECK_NEAR(c.from.y + c.direction.y * distance, number(row[4]), combat::chord_error, "%g m/s, %g m", speed, wall);
            CHECK_NEAR(flight.velocity_at(moment).magnitude() / speed, number(row[5]), .005f, "%g m/s, %g m", speed, wall);
            break;
        }
    }
}

TEST(combat, strike)
{
    for (const auto& row : rows("strike.txt"))
    {
        const combat::Bullet bullet{.armor_piercing = number(row[2]), .may_bounce = true};
        const combat::Surface surface{number(row[0]), number(row[1]), true};
        const Fvector direction = aimed(number(row[3]), false);
        combat::RandomStream random(5, 6);
        constexpr int shots = 4000;
        int count[3]{};
        double speed[3]{};
        for (int i = 0; i < shots; ++i)
        {
            const combat::Strike s = combat::strike(bullet, direction, 800.f, {0.f, 0.f, -1.f}, surface, game_loss, random);
            ++count[int(s.outcome)];
            speed[int(s.outcome)] += s.speed / 800.f;
        }
        const int bounced = count[int(combat::Outcome::bounced)], passed = count[int(combat::Outcome::passed)];
        // A released bullet that had got through a face could meet it once more and bounce then; the golden counts both, and
        // the mean speed tells how many bounced at once.
        const float kept = number(row[8]);
        const float at_once = number(row[4]) * (number(row[5]) - kept) / (game_loss.kept - kept);
        // Four deviations of two samples of 4000.
        CHECK_NEAR(bounced, at_once, 180, "%s %s %s", row[0].c_str(), row[2].c_str(), row[3].c_str());
        CHECK_NEAR(count[int(combat::Outcome::stopped)], number(row[6]), 180, "%s %s %s", row[0].c_str(), row[2].c_str(), row[3].c_str());
        if (bounced)
            CHECK_NEAR(speed[int(combat::Outcome::bounced)] / bounced, game_loss.kept, .001);
        if (passed && number(row[7]) > 0.f)
            CHECK_NEAR(speed[int(combat::Outcome::passed)] / passed, kept, .001);
    }
}

TEST(combat, wall)
{
    for (const auto& row : rows("wall.txt"))
    {
        const combat::Bullet bullet{.armor_piercing = number(row[2])};
        const combat::Surface surface{number(row[0]), number(row[1])};
        const float thickness = number(row[3]);
        combat::RandomStream random(7, 8);
        combat::Strike s = combat::strike(bullet, {0.f, 0.f, 1.f}, 800.f, {0.f, 0.f, -1.f}, surface, game_loss, random);
        s = combat::leave(bullet, s, surface.density, thickness, surface);
        // The released bullet slowed down in the air before the wall and inside it as well, and a bullet all but stopped
        // was bent into any direction by its last face.
        CHECK_NEAR(s.speed / 800.f, number(row[4]), .02f, "%s %s %s %s", row[0].c_str(), row[1].c_str(), row[2].c_str(), row[3].c_str());
        CHECK((s.speed > 0.f) == (s.outcome == combat::Outcome::passed));
    }
}

TEST(combat, a_bend_follows_the_loss)
{
    combat::RandomStream random(9, 10);
    const Fvector direction = Fvector().set(.2f, .1f, -.8f).normalize();
    float last = -1.f;
    for (const float kept : {1.f, .8f, .5f, .2f, 0.f})
    {
        double sum = 0;
        for (int i = 0; i < 20000; ++i)
        {
            const float cosine = combat::bend(direction, 800.f, 800.f * kept, random).dotproduct(direction);
            CHECK(cosine >= std::cos(deg2rad(4.1f)));
            sum += std::acos(std::min(1.f, cosine));
        }
        const float mean = rad2deg(float(sum / 20000));
        CHECK(mean > last, "%g at %g", mean, kept);
        last = mean;
    }
}

TEST(combat, a_beam_keeps_its_speed)
{
    combat::RandomStream random(11, 12);
    const combat::Bullet beam{.armor_piercing = 2.f, .beam_wear = .5f, .beam = true, .may_bounce = true};
    const combat::Surface concrete{1.f, 100.f, true};
    const Fvector direction = aimed(80.f, false);
    combat::Strike s = combat::strike(beam, direction, 800.f, {0.f, 0.f, -1.f}, concrete, game_loss, random);
    CHECK(s.outcome == combat::Outcome::passed && s.speed == 800.f && s.direction.similar(direction));
    CHECK_NEAR(s.armor_piercing, 1.5f, 1e-5f);
}

TEST(combat, solids_pair_their_faces)
{
    using combat::Face;
    const auto exit = [](std::initializer_list<Face> faces) { return combat::solid_exit(faces.begin(), int(faces.size())); };
    constexpr bool front = true, back = false;
    CHECK(exit({}) == -1);
    // A wall, and a wall with a pipe in it.
    CHECK(exit({{.2f, 1, back}}) == 0);
    CHECK(exit({{.05f, 1, front}, {.1f, 2, back}, {.2f, 3, back}}) == 2);
    // A sheet before a wall: nothing closes the sheet but the end of what stands behind it.
    CHECK(exit({{3.f, 1, front}}) == -1);
    // Two slabs side by side are one solid, two with air between them are two.
    CHECK(exit({{.2f, 1, back}, {.2005f, 2, front}, {.4f, 3, back}}) == 2);
    CHECK(exit({{.2f, 1, back}, {.3f, 2, front}, {.4f, 3, back}}) == 0);
}
