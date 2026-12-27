// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What hangs on a body, without a game: the springs of a tail and a pouch, which bones of a skeleton are found to be such,
// and the way of a clip that is bent to its mark.
#include "xrCore/xrCore.h"

#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Animation/Dangling.h"
#include "xrCore/Animation/PoseLayers.h"
#include "xrCore/Animation/WayBend.h"
#include "xrCore/xr_ini.h"
#include "object/dangling_parts.h"

#include "check.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

namespace
{
constexpr float degree = PI / 180.f;
constexpr float arm = 0.2f;
const Fvector upright{0.f, 1.f, 0.f};

// A pouch that hangs from the joint straight down, on a body whose axes are those of the world.
dangling::Link pouch(const float frequency = 2.f, const float damping = 0.3f, const float most = 1.f)
{
    dangling::Link link;
    link.arm.set(0.f, -arm, 0.f);
    link.down.set(0.f, -1.f, 0.f);
    link.frequency = frequency;
    link.damping = damping;
    link.most = most;
    return link;
}

dangling::Shown at(const Fvector& place)
{
    dangling::Shown shown;
    shown.on.c = place;
    return shown;
}

// About the axis to the right: positive when the end of the pouch goes back.
float swung_back(const dangling::Swings& swings, const size_t link = 0)
{
    const Fmatrix& turn = swings.turn(link);
    return std::atan2(turn.j.z, turn.j.y);
}

float turned(const Fmatrix& turn) { return std::acos(clampr((turn.i.x + turn.j.y + turn.k.z - 1.f) * 0.5f, -1.f, 1.f)); }

float steady_goal(const float acceleration, const float frequency)
{
    const float omega = PI_MUL_2 * frequency;
    return acceleration / (arm * omega * omega);
}

template <typename Way>
std::vector<float> swing_along(const dangling::Link& link, const Way& way, const int fps, const int frames, const int every)
{
    dangling::Swings swings;
    swings.set({&link, 1});
    std::vector<float> seen;
    for (int frame = 0; frame <= frames; ++frame)
    {
        const dangling::Shown shown = at({0.f, 0.f, way(float(frame) / float(fps))});
        swings.move({&shown, 1}, upright, 1.f / float(fps));
        if (frame && frame % every == 0)
            seen.push_back(swung_back(swings));
    }
    return seen;
}

// Metres after a start and before a stop, both of less than half a second, at four metres a second between them.
float start_and_stop(const float seconds)
{
    const auto speed = [](const double t) {
        const double up = clampr(t / 0.4, 0., 1.), down = clampr((t - 2.) / 0.3, 0., 1.);
        return 4. * (up * up * (3. - 2. * up) - down * down * (3. - 2. * down));
    };
    constexpr int pieces = 400;
    const double piece = double(seconds) / pieces;
    double gone = 0.;
    for (int i = 0; i < pieces; ++i)
        gone += (speed(piece * i) + speed(piece * (i + 1))) * 0.5 * piece;
    return float(gone);
}

// A skeleton whose bones all have the axes of the model.
struct Rig
{
    std::vector<std::unique_ptr<CBoneData>> owned;
    std::vector<CBoneData*> bones;
    std::vector<Fvector> places;

    u16 add(const pcstr name, const u16 parent, const Fvector& place, const Fvector& skin = {0.f, 0.f, 0.f})
    {
        const u16 id = u16(bones.size());
        CBoneData& bone = *owned.emplace_back(std::make_unique<CBoneData>(id));
        bone.name = name;
        bone.SetParentID(parent);
        bone.obb.invalidate();
        bone.obb.m_translate = skin;
        if (skin.magnitude() > 0.f)
            bone.obb.m_halfsize.set(0.02f, 0.02f, 0.02f);
        bone.bind_transform.identity();
        bone.bind_transform.c = place;
        if (parent != BI_NONE)
            bone.bind_transform.c.sub(places[parent]);
        bone.m2b_transform.identity();
        bones.push_back(&bone);
        places.push_back(place);
        return id;
    }

    void both(const pcstr left, const pcstr right, const u16 on_left, const u16 on_right, const Fvector& place,
        const Fvector& skin, u16* const made = nullptr)
    {
        const u16 l = add(left, on_left, {-place.x, place.y, place.z}, {-skin.x, skin.y, skin.z});
        const u16 r = add(right, on_right, place, skin);
        if (made)
        {
            made[0] = l;
            made[1] = r;
        }
    }

    std::vector<dangling::Part> parts(const pcstr user_data = nullptr) const
    {
        std::unique_ptr<CInifile> told;
        if (user_data)
        {
            IReader text(const_cast<char*>(user_data), std::strlen(user_data));
            told = std::make_unique<CInifile>(&text);
        }
        const auto found = dangling::find_parts(bones, told.get(), "a test");
        return {found.begin(), found.end()};
    }

    const dangling::Part* find(const std::vector<dangling::Part>& among, const pcstr name) const
    {
        for (const dangling::Part& part : among)
            if (!xr_strcmp(bones[part.bone]->name.c_str(), name))
                return &part;
        return nullptr;
    }
};

struct Body
{
    Rig rig;
    u16 pelvis, spine, head;
    u16 legs[2], arms[2];

    explicit Body(const float height)
    {
        const u16 root = rig.add("bip01", BI_NONE, {0.f, height, 0.f});
        pelvis = rig.add("bip01_pelvis", root, {0.f, height, 0.f}, {0.f, 0.f, 0.05f});
        spine = rig.add("bip01_spine", pelvis, {0.f, height + 0.2f, 0.f}, {0.f, 0.1f, 0.f});
        const u16 neck = rig.add("bip01_neck", spine, {0.f, height + 0.4f, 0.f}, {0.f, 0.05f, 0.f});
        head = rig.add("bip01_head", neck, {0.f, height + 0.5f, 0.f}, {0.f, 0.05f, 0.05f});
        rig.both("bip01_l_thigh", "bip01_r_thigh", pelvis, pelvis, {0.1f, height, 0.f}, {0.f, -0.2f, 0.f}, legs);
        rig.both("bip01_l_calf", "bip01_r_calf", legs[0], legs[1], {0.1f, height * 0.5f, 0.f}, {0.f, -0.2f, 0.f});
        rig.both("bip01_l_upperarm", "bip01_r_upperarm", spine, spine, {0.2f, height + 0.3f, 0.f}, {0.1f, 0.f, 0.f}, arms);
        rig.both("bip01_l_hand", "bip01_r_hand", arms[0], arms[1], {0.6f, height + 0.3f, 0.f}, {0.05f, 0.f, 0.f});
    }
};
} // namespace

TEST(dangling, an_even_push_holds_it_at_the_angle_of_the_spring)
{
    const dangling::Link link = pouch();
    // Evenly at 5 m/s for a second, then 2 m/s faster in every second.
    const auto way = [](const float t) { return 5.f * t + (t > 1.f ? (t - 1.f) * (t - 1.f) : 0.f); };
    const std::vector<float> seen = swing_along(link, way, 60, 300, 1);

    const float wanted = steady_goal(2.f, link.frequency);
    float highest = 0.f;
    for (size_t i = 0; i < seen.size(); ++i)
    {
        if (i < 59)
            CHECK_NEAR(seen[i], 0.f, 2e-3f, "an even speed swings nothing");
        highest = std::max(highest, seen[i]);
    }
    CHECK_NEAR(seen.back(), wanted, wanted * 0.03f);
    // It passes the angle once as a spring of this damping does, a little less for the speed is smoothed.
    CHECK_NEAR(highest / wanted, 1.32f, 0.04f);
}

TEST(dangling, it_swings_alike_at_any_frame_rate)
{
    const dangling::Link link = pouch();
    const std::vector<float> at_30 = swing_along(link, start_and_stop, 30, 120, 5);
    const std::vector<float> at_60 = swing_along(link, start_and_stop, 60, 240, 10);
    const std::vector<float> at_144 = swing_along(link, start_and_stop, 144, 576, 24);
    CHECK(at_30.size() == at_144.size() && at_60.size() == at_144.size());
    float most = 0.f;
    for (const float angle : at_144)
        most = std::max(most, std::abs(angle));
    CHECK(most > 10.f * degree);
    for (size_t i = 0; i < at_144.size(); ++i)
    {
        CHECK_NEAR(at_30[i], at_144[i], most * 0.05f, "30 frames a second, moment %zu", i);
        CHECK_NEAR(at_60[i], at_144[i], most * 0.02f, "60 frames a second, moment %zu", i);
    }
}

TEST(dangling, a_jump_of_the_body_does_not_throw_it)
{
    const dangling::Link link = pouch();
    dangling::Swings swings;
    swings.set({&link, 1});
    constexpr float frame = 1.f / 60.f;
    const auto step = [&](const float z, const float seconds) {
        const dangling::Shown shown = at({0.f, 0.f, z});
        swings.move({&shown, 1}, upright, seconds);
    };

    float z = 0.f, speed = 0.f;
    for (int i = 0; i < 30; ++i, speed += 8.f * frame)
        step(z += speed * frame, frame);
    CHECK(turned(swings.turn(0)) > 5.f * degree);

    step(z += 1.6f, frame);
    CHECK_NEAR(turned(swings.turn(0)), 0.f, 1e-3f);
    for (int i = 0; i < 30; ++i)
    {
        step(z += speed * frame, frame);
        CHECK_NEAR(turned(swings.turn(0)), 0.f, 2e-3f, "frame %d after the jump", i);
    }

    // A pause changes nothing, a long frame is a jump.
    for (int i = 0; i < 30; ++i, speed += 8.f * frame)
        step(z += speed * frame, frame);
    const float before = turned(swings.turn(0));
    CHECK(before > 5.f * degree);
    step(z, 0.f);
    CHECK(turned(swings.turn(0)) == before);
    step(z, 0.4f);
    CHECK_NEAR(turned(swings.turn(0)), 0.f, 1e-3f);
}

TEST(dangling, no_push_takes_it_out_of_its_cone_or_into_the_body)
{
    constexpr float most = 16.f * degree;
    dangling::Link link = pouch(2.5f, 0.3f, most);
    link.away.set(1.f, 0.f, 0.f);

    tests::Random random{7};
    dangling::Swings swings;
    swings.set({&link, 1});
    float in = 0.f, out = 0.f, z = 0.f;
    Fvector place{}, speed{};
    for (int i = 0; i < 6000; ++i)
    {
        const float seconds = random(1.f / 160.f, 1.f / 25.f);
        speed.lerp(speed, {random(-9.f, 9.f), random(-9.f, 9.f), random(-9.f, 9.f)}, 0.2f);
        place.mad(speed, seconds);
        const dangling::Shown shown = at(place);
        swings.move({&shown, 1}, upright, seconds);
        const Fmatrix& turn = swings.turn(0);
        CHECK(_valid(turn));
        Fvector end;
        turn.transform_dir(end, {0.f, -1.f, 0.f});
        CHECK(turned(turn) <= most + 1e-4f, "%f degrees", turned(turn) / degree);
        out = std::max(out, end.x);
        if (std::abs(end.z) < 0.01f)
            in = std::max(in, -end.x);
        z = std::max(z, std::abs(end.z));
    }
    CHECK(out > std::sin(most) * 0.7f);
    CHECK(z > std::sin(most) * 0.7f);
    CHECK(in < std::sin(most * 0.3f), "%f", in);
}

TEST(dangling, the_weight_pulls_what_the_motion_does_not_hold)
{
    const dangling::Link link = pouch(2.f, 0.35f, 1.f);
    dangling::Swings swings;
    swings.set({&link, 1});
    // The body leans to its side by 20 degrees, the pouch hangs back to the ground by a part of it.
    dangling::Shown shown;
    shown.on.rotation({0.f, 0.f, 1.f}, 20.f * degree);
    swings.move({&shown, 1}, upright, 1.f / 60.f);
    Fvector end;
    Fmatrix().mul_43(shown.on, swings.turn(0)).transform_dir(end, {0.f, -1.f, 0.f});
    CHECK(end.x > 0.f && end.x < std::sin(15.f * degree), "%f", end.x);

    // One a motion has turned hangs right already, and leans with the body alone.
    shown.on.identity();
    shown.about.rotation({1.f, 0.f, 0.f}, 40.f * degree);
    swings.forget();
    swings.move({&shown, 1}, upright, 1.f / 60.f);
    CHECK_NEAR(turned(swings.turn(0)), 0.f, 1e-3f);
}

TEST(dangling, a_motion_that_moves_the_bone_leaves_the_spring_a_small_share)
{
    const dangling::Link link = pouch();
    const auto swung = [&](const float by_motion) {
        dangling::Swings swings;
        swings.set({&link, 1});
        dangling::Shown shown;
        shown.about.rotation({0.f, 1.f, 0.f}, by_motion);
        for (int i = 0; i < 240; ++i)
        {
            const float t = float(i) / 60.f;
            shown.on.c.set(0.f, 0.f, t * t);
            swings.move({&shown, 1}, upright, 1.f / 60.f);
        }
        return turned(swings.turn(0));
    };
    const float alone = swung(0.f), moved = swung(30.f * degree);
    CHECK_NEAR(alone, steady_goal(2.f, link.frequency), 3e-3f);
    CHECK_NEAR(moved / alone, 0.45f, 0.03f);
}

TEST(dangling, a_link_of_a_chain_goes_with_the_one_it_hangs_on)
{
    std::array<dangling::Link, 2> links{pouch(), pouch()};
    links[1].over = 0;
    dangling::Swings swings;
    swings.set(links);
    std::array<dangling::Shown, 2> shown;
    shown[1].about.c.set(0.f, -0.4f, 0.f);
    for (int i = 0; i < 300; ++i)
    {
        const float t = float(i) / 60.f;
        shown[0].on.c.set(0.f, 0.f, t * t);
        swings.move(shown, upright, 1.f / 60.f);
    }
    // At rest under an even push the lower one hangs in the axes of the upper, which has turned: its weight, of which it
    // was bound to hang, draws it back by a part.
    const float upper = swung_back(swings, 0), lower = swung_back(swings, 1);
    CHECK_NEAR(upper, steady_goal(2.f, 2.f), 3e-3f);
    CHECK(lower < upper && lower > -upper, "%f and %f", upper, lower);
}

TEST(dangling, a_person_has_a_pouch_when_it_has_a_skin_and_nothing_else)
{
    Body body(1.f);
    body.rig.add("eyelid_1", body.head, {0.03f, 1.55f, 0.1f}, {0.f, 0.f, 0.01f});
    body.rig.add("jaw_1", body.head, {0.f, 1.5f, 0.05f}, {0.f, -0.02f, 0.06f});
    body.rig.add("wpn_body", body.arms[1], {0.6f, 1.3f, 0.f}, {0.f, -0.2f, 0.2f});
    body.rig.both("bone01", "bone02", body.arms[0], body.arms[1], {0.4f, 1.3f, 0.f}, {0.f, -0.1f, 0.f});
    const u16 bag = body.rig.add("bip01_tail", body.pelvis, {-0.2f, 1.05f, 0.f});
    CHECK(body.rig.parts().empty());

    body.rig.bones[bag]->obb.m_translate.set(-0.01f, -0.12f, 0.f);
    const std::vector<dangling::Part> parts = body.rig.parts();
    CHECK(parts.size() == 1 && parts[0].bone == bag && parts[0].parent == body.pelvis);
    if (parts.empty())
        return;
    const dangling::Link& link = parts[0].link;
    CHECK(link.over == dangling::on_the_body);
    CHECK_NEAR(link.arm.y, -0.12f, 1e-4f);
    CHECK_NEAR(link.down.y, -1.f, 1e-5f);
    CHECK(link.away.x < -0.9f, "it lies against the left side: %f", link.away.x);
    CHECK_NEAR(link.away.dotproduct(link.arm), 0.f, 1e-5f);
    CHECK_NEAR(link.bound.c.distance_to({-0.2f, 0.05f, 0.f}), 0.f, 1e-5f);
    CHECK(link.frequency >= 1.5f && link.frequency <= 5.f);
}

TEST(dangling, a_beast_has_a_tail_and_two_ears_and_no_eyes_or_jaw)
{
    Body body(0.6f);
    const u16 tail = body.rig.add("bip01_tail", body.pelvis, {0.f, 0.6f, -0.1f}, {0.f, -0.02f, -0.05f});
    const u16 tail1 = body.rig.add("bip01_tail1", tail, {0.f, 0.58f, -0.2f}, {0.f, -0.02f, -0.05f});
    body.rig.add("bip01_tail2", tail1, {0.f, 0.56f, -0.3f});
    body.rig.both("ponytail1", "ponytail2", body.head, body.head, {0.08f, 1.2f, 0.f}, {0.06f, 0.05f, 0.f});
    body.rig.both("bone04", "bone06", body.head, body.head, {0.05f, 1.15f, 0.1f}, {0.f, 0.f, 0.016f});
    body.rig.add("bone01", body.head, {0.f, 1.1f, 0.05f}, {0.f, -0.02f, 0.1f});
    const u16 mask = body.rig.add("bone20", body.head, {0.f, 1.1f, 0.12f}, {0.f, -0.05f, 0.f});
    const u16 hose = body.rig.add("bone21", mask, {0.f, 1.f, 0.12f}, {0.f, -0.05f, 0.f});
    body.rig.add("bone22", hose, {0.f, 0.9f, 0.12f}, {0.f, -0.05f, 0.f});

    const std::vector<dangling::Part> parts = body.rig.parts();
    CHECK(parts.size() == 8, "%zu", parts.size());
    for (const pcstr name :
        {"bip01_tail", "bip01_tail1", "bip01_tail2", "ponytail1", "ponytail2", "bone20", "bone21", "bone22"})
        CHECK(body.rig.find(parts, name), "%s", name);
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const dangling::Link& link = parts[i].link;
        CHECK(link.over == dangling::on_the_body || (link.over < i && parts[link.over].bone == parts[i].parent));
        CHECK(link.arm.magnitude() > 0.01f && link.most > 0.f && link.frequency > 0.f);
    }
    const dangling::Part* const last = body.rig.find(parts, "bip01_tail2");
    const dangling::Part* const first = body.rig.find(parts, "bip01_tail");
    if (!last || !first)
        return;
    CHECK(first->link.over == dangling::on_the_body && last->link.over != dangling::on_the_body);
    CHECK(first->link.frequency < last->link.frequency, "what is longer swings slower");
    CHECK(last->link.arm.z < -0.04f, "without a skin of its own it goes on as the bone before it");
    CHECK_NEAR(first->link.away.magnitude(), 0.f, 0.f, "a tail that lies on nothing is free");
}

TEST(dangling, the_user_data_of_the_model_has_the_last_word)
{
    Body body(0.6f);
    const u16 tail = body.rig.add("bip01_tail", body.pelvis, {0.f, 0.6f, -0.1f}, {0.f, -0.02f, -0.05f});
    body.rig.add("bip01_tail1", tail, {0.f, 0.58f, -0.2f}, {0.f, -0.02f, -0.05f});
    const u16 left = body.rig.add("bone07", body.head, {0.f, 1.1f, 0.05f}, {0.f, -0.02f, 0.1f});

    CHECK(body.rig.parts("[other]\nfind = false\n").size() == 2);
    CHECK(body.rig.parts("[dangling]\nfind = false\n").empty());
    CHECK(body.rig.parts("[dangling]\nbip01_tail = false\n").empty());
    CHECK(body.rig.parts("[dangling]\nbip01_tail1 = false\n").size() == 1);

    const std::vector<dangling::Part> parts =
        body.rig.parts("[dangling]\nfind = false\nbone07 = 2.5, 0.3, 20\nbip01_tail =\n");
    CHECK(parts.size() == 2, "%zu", parts.size());
    const dangling::Part* const told = body.rig.find(parts, "bone07");
    CHECK(told && told->bone == left);
    if (told)
    {
        CHECK_NEAR(told->link.frequency, 2.5f, 1e-5f);
        CHECK_NEAR(told->link.damping, 0.3f, 1e-5f);
        CHECK_NEAR(told->link.most, 20.f * degree, 1e-5f);
    }
    // What cannot be read changes nothing of the bone.
    CHECK(body.rig.parts("[dangling]\nbone07 = 2.5, 0.3\nno_such_bone = false\n").size() == 2);
}

TEST(dangling, the_way_is_bent_by_the_steps_and_ends_on_the_mark)
{
    // He steps for half a second, stands for a second and steps again.
    std::array<float, 20> speeds{};
    for (size_t i = 0; i < speeds.size(); ++i)
        speeds[i] = i < 5 || i >= 15 ? 1.f : 0.03f;
    WayBend bend;
    CHECK(bend.set(0.2f, 2.2f, speeds));
    CHECK(bend.closed(0.f) == 0.f && bend.closed(0.2f) == 0.f);
    CHECK(bend.closed(2.2f) == 1.f && bend.closed(9.f) == 1.f);
    CHECK_NEAR(bend.closed(2.1999f), 1.f, 1e-3f);
    CHECK_NEAR(bend.closed(0.75f), 0.5f, 1e-4f, "the pause slides nothing");
    CHECK_NEAR(bend.closed(1.65f), 0.5f, 1e-4f, "the pause slides nothing");
    float before = 0.f;
    for (float t = 0.2f; t < 2.2f; t += 0.01f)
    {
        CHECK(bend.closed(t) >= before - 1e-6f);
        before = bend.closed(t);
    }

    // The clip goes a metre and turns about; the man began 25 cm and 30 degrees beside the place it begins at.
    const auto root = [](const float t) {
        const float part = clampr((t - 0.2f) / 2.f, 0.f, 1.f);
        Fmatrix place = Fmatrix().rotation({0.f, 1.f, 0.f}, PI * part);
        place.c.set(0.f, 0.f, part);
        return place;
    };
    Fmatrix own = Fmatrix().rotation({0.f, 1.f, 0.f}, 30.f * degree);
    own.c.set(-0.2f, 0.f, -0.15f);
    const Fmatrix mark = root(2.2f);
    CHECK(WayBend::reaches(Fmatrix().mul_43(own, mark), mark));
    const auto place_at = [&](const float t) {
        Fmatrix place = Fmatrix().mul_43(own, root(t));
        poses::blend(place, root(t), bend.closed(t));
        return place;
    };
    CHECK(place_at(0.2f).c.distance_to(own.c) < 1e-5f);
    CHECK(place_at(2.2f).c.distance_to(mark.c) == 0.f && place_at(2.2f).k.distance_to(mark.k) == 0.f);
    Fvector last = place_at(0.2f).c;
    for (float t = 0.21f; t < 2.2f; t += 0.01f)
    {
        const Fvector now = place_at(t).c;
        CHECK(now.distance_to(last) < 0.03f, "at %f he goes %f in a hundredth of a second", t, now.distance_to(last));
        last = now;
    }
}

TEST(dangling, a_way_is_not_bent_too_far_or_without_a_step)
{
    Fmatrix ends = Fidentity;
    ends.c.set(0.f, 0.f, 0.74f);
    CHECK(WayBend::reaches(ends, Fidentity));
    ends.c.set(0.f, 0.f, 0.76f);
    CHECK(!WayBend::reaches(ends, Fidentity));
    CHECK(WayBend::reaches(Fmatrix().rotation({0.f, 1.f, 0.f}, 59.f * degree), Fidentity));
    CHECK(!WayBend::reaches(Fmatrix().rotation({0.f, 1.f, 0.f}, -61.f * degree), Fidentity));

    WayBend bend;
    const std::array<float, 10> stands{0.02f, 0.05f, 0.07f, 0.02f, 0.f, 0.f, 0.01f, 0.03f, 0.07f, 0.02f};
    CHECK(!bend.set(0.f, 2.f, stands));
    CHECK(!bend.set(0.f, 2.f, {}));
    CHECK(!bend.set(1.f, 1.f, stands));
}
