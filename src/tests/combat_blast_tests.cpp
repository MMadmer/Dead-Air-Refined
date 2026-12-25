// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The blast against the release 1.6.8, which looked at a thing along five random rays, three things a frame.
#include "xrCore/xrCore.h"

#include "check.h"

#include "xrGame/base/combat/Blast.h"

#include <vector>

namespace
{
struct Thing
{
    const char* name;
    Fvector half;
    float volume;
    // Of a body of many parts: the middles of the largest, in its box.
    std::vector<Fvector> parts;
};

const Thing things[] = {
    {"a man", {.36f, .9f, .31f}, 0.f,
        {{0.f, .1f, 0.f}, {0.f, .28f, .02f}, {0.f, .47f, 0.f}, {0.f, .76f, .03f}, {-.12f, -.25f, 0.f}, {.12f, -.25f, 0.f},
            {-.13f, -.62f, .02f}, {.13f, -.62f, .02f}}},
    {"a crate", {.45f, .4f, .45f}, 0.f, {}},
    {"a tin", {.05f, .07f, .05f}, 0.f, {}},
    {"a plank", {.08f, .03f, 1.1f}, 0.f, {}},
    {"a barrel", {.3f, .45f, .3f}, .02f, {}},
    {"a car", {.95f, .75f, 2.1f}, 1.2f, {}},
};

// The released sampling of a box: a random point of the thing seen from a random point of what explodes.
template <class Passage>
float released_share(const Thing& thing, const Fmatrix& place, const Fvector& centre, const Fvector& half_source,
    const float radius, tests::Random& random, Passage&& passage)
{
    const Fvector& d = thing.half;
    Fmatrix inverse;
    inverse.invert(place);
    const auto inside = [&](const Fvector& p)
    {
        Fvector at;
        inverse.transform_tiny(at, p);
        return _abs(at.x) <= d.x && _abs(at.y) <= d.y && _abs(at.z) <= d.z;
    };
    if (inside(centre))
        return 1.f;
    float volume = d.x * d.y * d.z;
    const float max_side = volume / std::min({d.x, d.y, d.z});
    if (thing.volume > 0.f && thing.volume < volume)
        volume = thing.volume;
    constexpr int rays = 4000;
    double effect = 0.;
    for (int i = 0; i < rays; ++i)
    {
        Fvector to{random(-d.x, d.x), random(-d.y, d.y), random(-d.z, d.z)};
        place.transform_tiny(to);
        const Fvector from{centre.x + random(-half_source.x, half_source.x), centre.y + random(-half_source.y, half_source.y),
            centre.z + random(-half_source.z, half_source.z)};
        if (inside(from))
        {
            effect += 1.;
            continue;
        }
        Fvector direction = Fvector().sub(to, from);
        const float range = direction.magnitude();
        direction.mul(1.f / range);
        const float side = volume *
            (_abs(direction.dotproduct(place.i)) / d.x + _abs(direction.dotproduct(place.j)) / d.y +
                _abs(direction.dotproduct(place.k)) / d.z);
        const float reach = radius * radius;
        effect += _sqrt(side / max_side) * passage(from, direction, range) * (reach / (range * range * 2.f + reach));
    }
    return float(effect / rays);
}

template <class Passage>
void both(const Thing& thing, const float distance, const float radius, const Fvector& half_source, tests::Random& random,
    Passage&& passage, float& released, float& resolved)
{
    const float bearing = random(0.f, PI_MUL_2);
    Fmatrix place;
    place.setHPB(random(0.f, PI_MUL_2), 0.f, 0.f);
    place.c.set(distance * _cos(bearing), thing.half.y, distance * _sin(bearing));
    const Fvector centre{0.f, .1f, 0.f};

    released = released_share(thing, place, centre, half_source, radius, random, passage);
    combat::BlastBody body(place, Fvector().set(0.f, 0.f, 0.f), thing.half, thing.volume);
    std::vector<combat::BlastPart> parts;
    for (const Fvector& part : thing.parts)
    {
        place.transform_tiny(parts.emplace_back().centre, part);
        parts.back().volume = 1.f;
    }
    if (!parts.empty())
        body.look_at(parts);
    resolved = combat::blast_share(combat::BlastSource::box(centre, half_source), radius, body, passage);
}
} // namespace

TEST(combat_blast, in_the_open_a_thing_takes_what_it_took)
{
    tests::Random random{7};
    const auto open = [](const Fvector&, const Fvector&, float) { return 1.f; };
    for (const Thing& thing : things)
        for (const float radius : {4.f, 10.f, 18.f})
            for (float distance = thing.half.magnitude() + .3f; distance < radius; distance *= 1.35f)
            {
                float released, resolved;
                both(thing, distance, radius, {.05f, .05f, .05f}, random, open, released, resolved);
                CHECK(_abs(resolved - released) <= released * .03f, "%s at %.1f of %.0f: %.4f, released %.4f", thing.name,
                    distance, radius, resolved, released);
            }
}

// One wall hides the points a ray to which it crosses below its top: over many heights the mean holds.
TEST(combat_blast, behind_a_cover_the_mean_holds)
{
    for (const Thing& thing : things)
    {
        tests::Random random{21};
        double released_all = 0., resolved_all = 0.;
        for (int i = 0; i < 400; ++i)
        {
            const float distance = random(2.8f, 9.f);
            // Where on the thing the line over the top of the wall ends.
            const float height = 2.f * thing.half.y * (float(i) + .5f) / 400.f;
            constexpr float wall = 1.f;
            const float top = .1f + (height - .1f) * wall / distance;
            const auto passage = [&](const Fvector& from, const Fvector& direction, const float range)
            {
                // A round wall about the blast.
                const float flat = _sqrt(direction.x * direction.x + direction.z * direction.z);
                const float along = wall / flat;
                return along < range && from.y + direction.y * along < top ? .2f : 1.f;
            };
            float released, resolved;
            both(thing, distance, 10.f, {.05f, .05f, .05f}, random, passage, released, resolved);
            released_all += released;
            resolved_all += resolved;
        }
        CHECK(_abs(resolved_all - released_all) <= released_all * .03, "%s: %.4f, released %.4f", thing.name,
            resolved_all / 400., released_all / 400.);
    }
}

TEST(combat_blast, a_large_thing_explodes_all_over)
{
    tests::Random random{3};
    const auto open = [](const Fvector&, const Fvector&, float) { return 1.f; };
    double released_all = 0., resolved_all = 0.;
    for (const Thing& thing : things)
        for (int i = 0; i < 60; ++i)
        {
            float released, resolved;
            both(thing, random(3.2f, 9.f), 10.f, {.95f, .75f, 2.1f}, random, open, released, resolved);
            released_all += released;
            resolved_all += resolved;
            CHECK(_abs(resolved - released) <= released * .07f, "%s: %.4f, released %.4f", thing.name, resolved, released);
        }
    CHECK(_abs(resolved_all - released_all) <= released_all * .01);
}

TEST(combat_blast, what_holds_the_blast_takes_it_whole)
{
    Fmatrix place;
    place.identity();
    const combat::BlastBody body(place, Fvector().set(0.f, 0.f, 0.f), Fvector().set(1.f, 1.f, 1.f));
    const auto none = [](const Fvector&, const Fvector&, float) { return 0.f; };
    const Fvector half{.1f, .1f, .1f};
    CHECK(combat::blast_share(combat::BlastSource::box(Fvector().set(.9f, 0.f, 0.f), half), 5.f, body, none) == 1.f);
    CHECK(combat::blast_share(combat::BlastSource::box(Fvector().set(3.f, 0.f, 0.f), half), 5.f, body, none) == 0.f);
}

TEST(combat_blast, a_flat_thing_has_a_side)
{
    Fmatrix place;
    place.identity();
    const combat::BlastBody sheet(place, Fvector().set(0.f, 0.f, 0.f), Fvector().set(1.f, 0.f, 1.f));
    CHECK_NEAR(sheet.shown(Fvector().set(0.f, 1.f, 0.f)), 1.f, 1e-6f);
    CHECK_NEAR(sheet.shown(Fvector().set(1.f, 0.f, 0.f)), 0.f, 1e-6f);
}

TEST(combat_blast, a_body_has_a_nearest_place)
{
    Fmatrix place;
    place.setHPB(PI_DIV_2, 0.f, 0.f);
    place.c.set(10.f, 0.f, 0.f);
    // Turned by a quarter: its long side goes along the world's x.
    const combat::BlastBody car(place, Fvector().set(0.f, .7f, 0.f), Fvector().set(.9f, .7f, 2.f));
    CHECK_NEAR(car.middle().distance_to(Fvector().set(10.f, .7f, 0.f)), 0.f, 1e-4f);
    CHECK_NEAR(car.nearest(Fvector().set(9.f, .1f, 1.2f)).distance_to(Fvector().set(9.f, .1f, .9f)), 0.f, 1e-4f, "beside it");
    CHECK_NEAR(car.nearest(Fvector().set(7.f, 3.f, -4.f)).distance_to(Fvector().set(8.f, 1.4f, -.9f)), 0.f, 1e-4f, "past a corner");
    CHECK_NEAR(car.nearest(Fvector().set(10.5f, .5f, .2f)).distance_to(Fvector().set(10.5f, .5f, .2f)), 0.f, 1e-4f, "inside");
}

TEST(combat_blast, a_mark_stands_under_the_blast)
{
    const Fvector floor[3] = {{0.f, 0.f, 0.f}, {0.f, 0.f, 4.f}, {4.f, 0.f, 0.f}};
    Fvector foot;
    float distance;
    CHECK(combat::foot_on(Fvector().set(1.f, .5f, 1.f), floor, foot, distance));
    CHECK_NEAR(distance, .5f, 1e-5f);
    CHECK_NEAR(foot.distance_to(Fvector().set(1.f, 0.f, 1.f)), 0.f, 1e-5f);
    CHECK(!combat::foot_on(Fvector().set(1.f, -.5f, 1.f), floor, foot, distance), "from behind");
    CHECK(!combat::foot_on(Fvector().set(3.f, .5f, 3.f), floor, foot, distance), "past the long edge");
    CHECK(!combat::foot_on(Fvector().set(-1.f, .5f, 1.f), floor, foot, distance), "past a short edge");
}
