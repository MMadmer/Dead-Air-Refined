// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Effects play as they were authored: every action and every shape of a domain, run over the same random numbers, ends
// with the particles the engine of 1.6 ended with (golden/particles.txt).
#include "check.h"

#include "xrCore/xrCore.h"
#include "xrParticles/particle_effect.h"
#include "xrParticles/particle_span.h"

#include <array>
#include <bit>
#include <fstream>
#include <sstream>
#include <vector>

namespace
{
constexpr u32 rotates = 1u << 1, vertex_b_tracks = 1u << 31;
constexpr u32 step_ms = 33;

struct Domain
{
    u32 words[17]{};
    Domain(u32 shape, std::initializer_list<float> numbers)
    {
        words[0] = shape;
        size_t i = 1;
        for (const float n : numbers)
            words[i++] = std::bit_cast<u32>(n);
    }
};

// Writes an action list as the archive holds it.
struct List
{
    std::vector<u32> words{0};

    List& action(u32 type, u32 flags = 0)
    {
        ++words[0];
        words.insert(words.end(), {type, flags, type});
        return *this;
    }
    List& operator<<(float n) { return words.push_back(std::bit_cast<u32>(n)), *this; }
    List& operator<<(u32 n) { return words.push_back(n), *this; }
    List& operator<<(const Domain& d) { return words.insert(words.end(), d.words, d.words + 17), *this; }
};

struct Moment
{
    u32 count;
    float sums[14]; // place, velocity, size, rotation, age, colour
};

Fmatrix place_of_effect()
{
    Fmatrix m;
    m.setHPB(0.7f, -0.4f, 0.2f);
    m.c.set(3.f, 1.f, -2.f);
    return m;
}

const Fvector velocity_of_effect{0.5f, 0.f, 1.f};

void wind(const Fvector&, Fvector& velocity) { velocity.set(2.f, 0.f, -1.f); }

struct Player
{
    particles::Behaviour behaviour;
    particles::Effect effect;
    particles::World world{&wind, nullptr, nullptr, nullptr};

    Player(const void* bytes, size_t size, u32 max, float wind_share, u32 seed)
    {
        string256 why;
        CHECK(behaviour.program.load({static_cast<const std::byte*>(bytes), size}, why), "%s", why);
        behaviour.max_particles = max;
        behaviour.wind_share = wind_share;
        effect.set(behaviour);
        effect.place(place_of_effect(), velocity_of_effect);
        effect.play();
        effect.set_random({seed, seed});
    }
    void stop() { effect.stop(true); }
    void step() { effect.advance(step_ms, world); }
    Moment look() const
    {
        Moment now{};
        for (const particles::Particle& m : effect.particles())
        {
            const Fcolor c(m.color);
            const float numbers[14]{m.pos.x, m.pos.y, m.pos.z, m.vel.x, m.vel.y, m.vel.z, m.size.x, m.size.y,
                m.rotation, m.age, c.r, c.g, c.b, c.a};
            for (int i = 0; i < 14; ++i)
                now.sums[i] += numbers[i];
            ++now.count;
        }
        return now;
    }
};

constexpr float sqrt_half = 0.70710678f;

// By their numbers in a list, with the numbers the constructors of the authoring tools give them.
const Domain domains[]{
    {0, {0.2f, 0.4f, -0.1f}}, // a point
    {1, {-1.f, 0.f, 0.5f, 2.f, 0.3f, -1.f}}, // a line
    {2, {-1.f, -0.5f, -1.f, 0.f, 1.f, 0.f, 3.f, 0.f, 0.f, 0.f, 0.f, 2.f, 0.5f, 0.f, 3.f, 2.f}}, // a triangle
    {3, {0.f, -0.3f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.3f}}, // a plane
    {4, {-0.5f, -0.2f, -1.f, 0.5f, 0.6f, 1.f}}, // a box
    {5, {0.f, 0.2f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.9f, 0.3f, 0.81f, 0.09f}}, // a sphere
    {6, {0.f, -0.5f, 0.f, 0.f, 2.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.8f, 0.2f, 0.64f, 0.25f}}, // a cylinder
    {7, {0.f, -0.5f, 0.f, 0.f, 2.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 1.2f, 0.4f, 1.44f, 0.25f}}, // a cone
    {8, {0.f, 0.3f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.5f, 0.7978846f, 0.25f, -2.f}}, // a blob
    {9, {0.f, -0.4f, 0.f, 0.f, 1.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 2.f, 0.1f, 0.4f, 0.01f}}, // a disc
    {10, {-1.f, -0.5f, -1.f, 0.f, sqrt_half, sqrt_half, 3.f, 0.f, 0.f, 0.f, 2.f, -2.f, 1.0606602f, 0.f, 3.f, 2.828427f}}, // a rectangle
};
const Domain box(float x, float y, float z, float to_x, float to_y, float to_z) { return {4, {x, y, z, to_x, to_y, to_z}}; }

List& source(List& list, const Domain& from, const Domain& velocity, u32 flags = 0, float rate = 60.f)
{
    return list.action(21, flags | vertex_b_tracks) << from << velocity << box(0.f, 0.f, 0.f, 3.f, 0.f, 0.f)
        << box(0.1f, 0.2f, 0.1f, 0.4f, 0.5f, 0.3f) << box(0.2f, 0.3f, 0.4f, 1.f, 0.9f, 0.8f) << 0.8f << rate << 0.f << 0.1f
        << 0.f << 0.f << 0.f << 0.3f;
}

class Report
{
    std::ostringstream m_text;

public:
    void play(const char* name, const List& list, u32 max = 64, float wind_share = 0.f)
    {
        Player player(list.words.data(), list.words.size() * sizeof(u32), max, wind_share, 20261224);
        for (u32 step = 1; step <= 45; ++step)
        {
            if (step == 36)
                player.stop();
            player.step();
            if (step != 3 && step != 15 && step != 35 && step != 45)
                continue;
            const Moment now = player.look();
            m_text << name << ' ' << step << ' ' << now.count;
            char number[32];
            for (const float n : now.sums)
            {
                snprintf(number, sizeof(number), " %.6g", n);
                m_text << number;
            }
            m_text << '\n';
        }
    }
    std::string text() const { return m_text.str(); }
};

std::string every_action()
{
    Report report;
    const Domain start = box(-0.6f, 0.f, -0.6f, 0.6f, 0.8f, 0.6f);
    const Domain speeds = box(-1.f, -2.f, -1.f, 1.f, 1.f, 1.f);
    const auto end = [](List& list) -> List& { return (list.action(10) << 0.9f << 0u).action(12); };

    for (const Domain& domain : domains)
    {
        for (const u32 flags : {0u, rotates})
        {
            List list;
            report.play(("born_in_" + std::to_string(domain.words[0]) + (flags ? "_turned" : "")).c_str(),
                end(source(list, domain, domain, flags)));
        }
        List sink;
        source(sink, start, speeds).action(19, rotates) << u32(domain.words[0] & 1) << domain;
        report.play(("sink_" + std::to_string(domain.words[0])).c_str(), end(sink));
    }
    for (const u32 shape : {2u, 3u, 5u, 9u, 10u})
    {
        List avoid, bounce;
        source(avoid, start, speeds).action(0) << domains[shape] << 1.5f << 2.f << 0.01f;
        source(bounce, start, speeds).action(1, rotates) << domains[shape] << 0.8f << 0.5f << 0.04f;
        report.play(("avoid_" + std::to_string(shape)).c_str(), end(avoid));
        report.play(("bounce_" + std::to_string(shape)).c_str(), end(bounce));
    }

    const auto one = [&](const char* name, auto&& write, float wind_share = 0.f) {
        List list;
        source(list, start, speeds, rotates);
        write(list);
        report.play(name, end(list), 64, wind_share);
    };
    constexpr float everywhere = 1.0e16f;
    one("copy_vertex_b", [](List& l) { l.action(3) << 1u; });
    one("damping", [](List& l) { l.action(4) << 0.2f << 0.5f << 0.9f << 0.1f << 4.f; });
    one("explosion", [](List& l) { l.action(5) << 0.f << 0.5f << 0.f << 3.f << 4.f << 0.8f << 0.f << 0.1f; });
    one("follow", [](List& l) { l.action(6) << 0.7f << 0.1f << everywhere; });
    one("follow_near", [](List& l) { l.action(6) << 0.7f << 0.1f << 0.8f; });
    one("gravitate", [](List& l) { l.action(7) << 0.05f << 0.1f << everywhere; });
    one("gravitate_near", [](List& l) { l.action(7) << 0.05f << 0.1f << 0.7f; });
    one("gravity", [](List& l) { l.action(8) << 0.f << -9.8f << 0.3f; });
    one("jet", [&](List& l) { l.action(9, rotates) << 0.f << 0.f << 0.f << domains[7] << 2.f << 0.3f << everywhere; });
    one("jet_near", [&](List& l) { l.action(9) << 0.f << 0.f << 0.f << domains[5] << 2.f << 0.3f << 0.9f; });
    one("kill_young", [](List& l) { l.action(10) << 0.05f << 1u; });
    one("match_velocity", [](List& l) { l.action(11) << 0.02f << 0.2f << everywhere; });
    one("match_velocity_near", [](List& l) { l.action(11) << 0.02f << 0.2f << 0.7f; });
    one("orbit_line", [](List& l) { l.action(13, rotates) << 0.f << 0.f << 0.f << 0.f << 1.f << 0.f << 3.f << 0.2f << everywhere; });
    one("orbit_line_near", [](List& l) { l.action(13) << 0.f << 0.f << 0.f << 0.f << 1.f << 0.f << 3.f << 0.2f << 0.6f; });
    one("orbit_point", [](List& l) { l.action(14) << 0.f << 1.f << 0.f << 3.f << 0.2f << everywhere; });
    one("orbit_point_near", [](List& l) { l.action(14) << 0.f << 1.f << 0.f << 3.f << 0.2f << 0.9f; });
    one("random_accel", [&](List& l) { l.action(15, rotates) << domains[6]; });
    one("random_displace", [&](List& l) { l.action(16) << domains[8]; });
    one("random_velocity", [&](List& l) { l.action(17, rotates) << domains[9]; });
    one("restore", [](List& l) { l.action(18) << 0.8f; });
    one("sink_velocity", [&](List& l) { l.action(20) << 1u << domains[4]; });
    one("speed_limit", [](List& l) { l.action(22) << 0.8f << 1.2f; });
    one("target_color", [](List& l) { l.action(23) << 1.f << 0.1f << 0.5f << 0.f << 4.f << 0.2f << 0.7f; });
    one("target_size", [](List& l) { l.action(24) << 2.f << 1.f << 3.f << 1.f << 2.f << 3.f; });
    one("target_rotate", [](List& l) { l.action(25) << 6.f << 0.f << 0.f << 2.f; });
    one("target_rotate_d", [](List& l) { l.action(26) << 6.f << 0.f << 0.f << 2.f; });
    one("target_velocity", [](List& l) { l.action(27, rotates) << 0.f << 3.f << 1.f << 2.f; });
    one("target_velocity_d", [](List& l) { l.action(28) << 0.f << 3.f << 1.f << 2.f; });
    one("vortex", [](List& l) { l.action(29, rotates) << 0.f << 0.f << 0.f << 0.f << 1.f << 0.f << 2.f << 0.3f << everywhere; });
    one("vortex_near", [](List& l) { l.action(29) << 0.f << 0.f << 0.f << 0.f << 1.f << 0.f << 2.f << 0.3f << 0.9f; });
    one("turbulence", [](List& l) { l.action(30) << 0.6f << 3u << 1.5f << 0.05f << 0.3f << 0.f << 0.1f; });
    one("scatter", [](List& l) { l.action(31) << 0.f << 0.5f << 0.f << 1.5f << 0.2f << everywhere; });
    one("scatter_near", [](List& l) { l.action(31) << 0.f << 0.5f << 0.f << 1.5f << 0.2f << 0.8f; });
    one("wind", [](List&) {}, 0.6f);
    return report.text();
}

// The same words, and numbers as near as single precision leaves them after so many steps.
void compare(const std::string& expected, const std::string& actual)
{
    std::istringstream a(expected), b(actual);
    std::string line_a, line_b;
    int line = 0;
    while (++line, std::getline(a, line_a))
    {
        CHECK(bool(std::getline(b, line_b)), "line %d is missing", line);
        std::istringstream words_a(line_a), words_b(line_b);
        std::string word_a, word_b;
        for (int word = 0; words_a >> word_a; ++word)
        {
            words_b >> word_b;
            const double x = atof(word_a.c_str()), y = atof(word_b.c_str());
            const bool same = word < 3 ? word_a == word_b : std::fabs(x - y) <= 0.002 + 0.0005 * std::fabs(x);
            CHECK(same, "line %d, number %d: recorded '%s', now '%s'", line, word, line_a.c_str(), line_b.c_str());
            if (!same)
                break;
        }
    }
}
} // namespace

TEST(particles, every_action_plays_as_it_did)
{
    const std::string now = every_action();
    if (tests::recording())
        return tests::golden("particles.txt", now);
    std::ifstream file(tests::golden_folder() + "/particles.txt", std::ios::binary);
    CHECK(bool(file), "the golden is not recorded");
    compare(std::string(std::istreambuf_iterator<char>(file), {}), now);
}

TEST(particles, a_broken_list_is_refused_with_its_reason)
{
    const auto refused = [](const std::vector<u32>& words, size_t size, const char* reason) {
        particles::EffectProgram program;
        string256 why{};
        const bool loaded = program.load({reinterpret_cast<const std::byte*>(words.data()), size}, why);
        CHECK(!loaded && strstr(why, reason), "wanted '%s', got '%s'", reason, why);
    };
    List good;
    source(good, domains[4], domains[5]).action(12);
    const size_t size = good.words.size() * sizeof(u32);
    refused(good.words, 2, "holds no action count");
    refused(good.words, size - 10, "ends before action 2 of 2");
    refused(good.words, size - 4, "action 2 of 2 (type 12) is cut short");
    refused(List().action(2).words, 16, "no type the game knows (2)");
    refused(List().action(77).words, 16, "no type the game knows (77)");
    refused(List().action(8).words, 16, "(type 8) is cut short");
}

// Lists of the first version lack the times of life the colour changes between, wherever the action stands.
TEST(particles, an_old_colour_changes_the_whole_life)
{
    const auto colours = [](std::initializer_list<float> times, bool goes_on = false) {
        List list;
        source(list, domains[4], domains[5]).action(23) << 1.f << 0.1f << 0.5f << 0.f << 4.f;
        for (const float time : times)
            list << time;
        if (goes_on)
            list.action(8) << 0.f << -9.8f << 0.f;
        Player player(list.words.data(), list.words.size() * sizeof(u32), 64, 0.f, 7);
        for (int i = 0; i < 20; ++i)
            player.step();
        const Moment now = player.look();
        return std::array{now.sums[10], now.sums[11], now.sums[12], now.sums[13]};
    };
    CHECK(colours({}) == colours({0.f, 1.f}));
    CHECK(colours({0.3f}) == colours({0.3f, 1.f}));
    CHECK(colours({}) != colours({0.3f, 1.f}));
    CHECK(colours({}, true) == colours({0.f, 1.f}, true));
    CHECK(colours({}, true) == colours({}));
    CHECK(colours({0.3f, 1.f}, true) == colours({0.3f, 1.f}));
}

TEST(particles, an_effect_is_there_as_it_starts)
{
    List list;
    source(list, domains[4], domains[5]).action(12);
    Player player(list.words.data(), list.words.size() * sizeof(u32), 64, 0.f, 7);
    player.effect.advance(0, player.world);
    CHECK(!player.effect.particles().empty());
    CHECK_NEAR(player.effect.between_steps(), 0.f, 0.f);
    player.effect.advance(11, player.world);
    CHECK_NEAR(player.effect.between_steps(), 11.f / 33.f, 1e-6f);
    const size_t before = player.effect.particles().size();
    player.effect.advance(22, player.world);
    CHECK(player.effect.particles().size() > before);
    // A long wait is made up for by three steps and no more.
    const float age = player.effect.particles().front().age;
    player.effect.advance(5000, player.world);
    CHECK_NEAR(player.effect.particles().front().age, age + 3 * particles::Effect::step_seconds, 1e-4f);
}

// What stirs the air near an effect is asked at every particle, for the share the effect gives to the wind.
TEST(particles, each_goes_with_the_air_at_its_own_place)
{
    List list;
    source(list, domains[4], domains[0]).action(12);
    const auto played = [&](float share, bool reached) {
        auto player = std::make_unique<Player>(list.words.data(), list.words.size() * sizeof(u32), 64, share, 7);
        player->world.wind = [](const Fvector&, Fvector& velocity) { velocity.set(0.f, 0.f, 0.f); };
        player->world.stir = [](const Fvector& at, Fvector& velocity) { velocity.set(at.x > 3.f ? 4.f : -4.f, 1.f, 0.f); };
        if (reached)
            player->world.stirred = [](const Fvector&, float) { return true; };
        else
            player->world.stirred = [](const Fvector&, float) { return false; };
        for (int i = 0; i < 20; ++i)
            player->step();
        return player;
    };
    const auto still = played(1.f, false), blown = played(1.f, true), deaf = played(0.f, true);
    CHECK(!still->effect.particles().empty());
    CHECK(still->effect.particles().size() == blown->effect.particles().size());
    CHECK_NEAR(still->look().sums[0], deaf->look().sums[0], 0.f);
    bool left = false, right = false;
    for (size_t i = 0; i < std::min(still->effect.particles().size(), blown->effect.particles().size()); ++i)
    {
        const particles::Particle &a = still->effect.particles()[i], &b = blown->effect.particles()[i];
        if (a.age < 0.2f)
            continue;
        left |= b.pos.x < a.pos.x - 0.1f;
        right |= b.pos.x > a.pos.x + 0.1f;
        // Up with the air for every step it has lived.
        const float steps = (b.pos.y - a.pos.y) / particles::Effect::step_seconds;
        CHECK_NEAR(steps, std::round(steps), 0.01f);
        CHECK(steps > 0.5f && steps < 20.5f);
    }
    CHECK(left && right);
}

TEST(particles, a_picture_between_two_steps)
{
    particles::Look from{}, to{};
    from.pos = {1.f, 2.f, 3.f};
    to.pos = {3.f, 2.f, -1.f};
    from.color = 0xff004080;
    to.color = 0x00ff4000;
    from.frame = 0;
    to.frame = u16(7.5f * 255.f);
    from.vel = {0.f, 4.f, 0.f};
    to.vel = {2.f, 0.f, 0.f};
    const auto same = [](const particles::Look& a, const particles::Look& b) {
        return Fvector(a.pos).similar(b.pos) && a.color == b.color && a.frame == b.frame;
    };
    CHECK(same(particles::between(from, to, 0.f, 8), from));
    CHECK(same(particles::between(from, to, 1.f, 8), to));
    const particles::Look half = particles::between(from, to, 0.5f, 8);
    CHECK_NEAR(half.pos.x, 2.f, 1e-6f);
    CHECK_NEAR(half.pos.z, 1.f, 1e-6f);
    CHECK(Fvector(half.vel).similar({1.f, 2.f, 0.f}));
    CHECK(half.color == 0x7f7f4040, "%08x", half.color);
    // From the first frame back to the last one, not through all of them.
    CHECK(half.frame > to.frame && half.frame <= 8 * 255, "%u", half.frame);
}

// A campfire's flame is a group's effect from 0 to 0: it burns until the group is stopped.
TEST(particles, a_group_begins_with_an_empty_step)
{
    const auto played = [](particles::Span span) {
        float now = 0.f, first = -1.f, last = -1.f;
        bool playing = false;
        for (int frame = 0; frame < 256; ++frame)
        {
            const float step = frame ? 1.f / 64.f : 0.f;
            if (playing ? span.ends(now, step) : span.begins(now, step))
            {
                playing = !playing;
                (playing ? first : last) = now + step;
            }
            now += step;
        }
        return std::pair{first, last};
    };
    CHECK((played({0.f, 0.f}) == std::pair{0.f, -1.f}));
    CHECK((played({0.f, 1.f}) == std::pair{0.f, 1.f}));
    CHECK((played({0.5f, 2.f}) == std::pair{0.5f, 2.f}));
    CHECK((played({0.5f, 0.f}) == std::pair{0.5f, -1.f}));
}
