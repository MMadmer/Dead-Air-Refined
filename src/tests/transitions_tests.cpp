// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How one motion gives way to another: a person of ten bones and its motions are made here, no game is needed.
#include "Layers/Vulkan/Render/stdafx.h"

#include "Layers/Vulkan/Render/SkeletonAnimated.h"
#include "xrCore/Animation/SkeletonMotions.hpp"
#include "xrCore/FMesh.hpp"
#include "xrCore/MotionFlags.h"

#include "check.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <tuple>
#include <utility>
#include <vector>

using Skeleton = xray::render::CKinematicsAnimated;

namespace
{
constexpr float step = 1.f / 120.f;

Fquaternion bent(const float angle)
{
    Fvector across{1.f, 0.f, 0.f};
    return Fquaternion().rotation(across, angle);
}

float apart(const Fmatrix& a, const Fmatrix& b)
{
    float most = 0.f;
    for (const auto axis : {&Fmatrix::i, &Fmatrix::j, &Fmatrix::k, &Fmatrix::c})
        most = std::max(most, (a.*axis).distance_to(b.*axis));
    return most;
}

enum Limb : u16
{
    world,
    hip,
    pelvis,
    left_thigh,
    left_calf,
    left_foot,
    right_thigh,
    right_calf,
    right_foot,
    back,
    bone_count,
};

struct BoundBone
{
    const char* name;
    const char* parent;
    Fvector place;
    bool knee{};
};
constexpr BoundBone skeleton[bone_count]{
    {"world", "", {0.f, 0.f, 0.f}},
    {"hip", "world", {0.f, 0.f, 0.f}},
    {"pelvis", "hip", {0.f, 0.95f, 0.f}},
    {"left_thigh", "pelvis", {-0.1f, 0.f, 0.f}},
    {"left_calf", "left_thigh", {0.f, -0.45f, 0.f}, true},
    {"left_foot", "left_calf", {0.f, -0.45f, 0.f}},
    {"right_thigh", "pelvis", {0.1f, 0.f, 0.f}},
    {"right_calf", "right_thigh", {0.f, -0.45f, 0.f}, true},
    {"right_foot", "right_calf", {0.f, -0.45f, 0.f}},
    {"back", "pelvis", {0.f, 0.3f, 0.f}},
};

// `way`: the share of the motion that is behind. The keys are those of the bound person.
void legs(BoneKey* keys, const float way, float (*thigh)(float phase), float (*calf)(float phase))
{
    for (const auto& [upper, lower, phase] :
        {std::tuple{left_thigh, left_calf, way * PI_MUL_2}, std::tuple{right_thigh, right_calf, way * PI_MUL_2 + PI}})
    {
        keys[upper].Q = bent(thigh(phase));
        keys[lower].Q = bent(calf(phase));
    }
}

void walk(BoneKey* keys, const float way)
{
    legs(keys, way, [](const float phase) { return 0.5f * std::sin(phase); },
        [](const float phase) { return -0.5f + 0.4f * std::cos(phase); });
    keys[back].Q = bent(0.1f * std::sin(way * PI_MUL_2));
}

// The knees are all but straight once in a step and come there fast.
void run(BoneKey* keys, const float way)
{
    legs(keys, way, [](const float phase) { return 0.2f + 0.8f * std::sin(phase); },
        [](const float phase) { return -0.72f + 0.7f * std::cos(phase); });
}

void stand(BoneKey* keys, const float way)
{
    legs(keys, way, [](const float phase) { return 0.02f * std::sin(phase); }, [](float) { return -0.05f; });
}

void squat(BoneKey* keys, const float way)
{
    const float down = way * way * (3.f - 2.f * way);
    keys[pelvis].T.y -= 0.4f * down;
    for (const auto& [upper, lower] : {std::pair{left_thigh, left_calf}, std::pair{right_thigh, right_calf}})
    {
        keys[upper].Q = bent(1.f * down);
        keys[lower].Q = bent(-1.8f * down);
    }
}

// The body itself goes straight on. Each foot stands for half a second where it is, and for half a second it is carried to
// where it stands next: the legs reach it, however long they have to be.
constexpr float stride_speed = 1.4f, stride_seconds = 1.5f;
void stride(BoneKey* keys, const float way)
{
    const float seconds = way * stride_seconds;
    keys[hip].T.z = stride_speed * seconds;
    for (const auto& [foot, phase] : {std::pair{left_foot, seconds + 0.25f}, std::pair{right_foot, seconds + 0.75f}})
    {
        const float turn = std::floor(phase), part = phase - turn;
        const float swings = clampr(part * 2.f - 1.f, 0.f, 1.f), forward = swings * swings * (3.f - 2.f * swings);
        const float begins = seconds - part + 0.25f; // the middle of its stand: the body is over it
        const float stands = stride_speed * (begins + forward);
        keys[foot].T.y = -0.45f + 0.1f * std::sin(swings * PI);
        keys[foot].T.z = stands - keys[hip].T.z;
    }
}

struct MadeMotion
{
    const char* name;
    u32 frames;
    bool stops;
    void (*pose)(BoneKey* keys, float way);
};
constexpr MadeMotion made_motions[]{
    {"walk", 31, false, walk},
    {"run", 21, false, run},
    {"stand", 31, false, stand},
    {"squat", 31, true, squat},
    {"stride", 46, true, stride},
};

void write_motions(CMemoryWriter& file)
{
    file.open_chunk(OGF_S_SMPARAMS);
    file.w_u16(xrOGF_SMParamsVersion);
    file.w_u16(2);
    // What stands under the skeleton has no track, as in the game.
    for (const auto& [name, first, last] : {std::tuple{"legs", hip, right_foot}, std::tuple{"torso", back, back}})
    {
        file.w_stringZ(name);
        file.w_u16(u16(last - first + 1));
        for (u16 bone = first; bone <= last; ++bone)
        {
            file.w_stringZ(skeleton[bone].name);
            file.w_u32(bone - 1u);
        }
    }
    file.w_u16(u16(std::size(made_motions)));
    for (u16 i = 0; i < std::size(made_motions); ++i)
    {
        file.w_stringZ(made_motions[i].name);
        file.w_u32(made_motions[i].stops ? esmStopAtEnd : 0);
        file.w_u16(0);
        file.w_u16(i);
        for (const float value : {1.f, 1.f, 2.f, 2.f}) // the speed, the power, how it comes and how it goes
            file.w_float(value);
        file.w_u32(0);
    }
    file.close_chunk();

    file.open_chunk(OGF_S_MOTIONS);
    file.open_chunk(0);
    file.w_u32(u32(std::size(made_motions)));
    file.close_chunk();
    for (u32 i = 0; i < std::size(made_motions); ++i)
    {
        const MadeMotion& motion = made_motions[i];
        std::vector<std::array<BoneKey, bone_count>> frames(motion.frames);
        for (u32 frame = 0; frame < motion.frames; ++frame)
        {
            for (u16 bone = 0; bone < bone_count; ++bone)
            {
                frames[frame][bone].Q = bent(0.f);
                frames[frame][bone].T = skeleton[bone].place;
            }
            motion.pose(frames[frame].data(), float(frame) / float(motion.frames - 1));
        }
        file.open_chunk(i + 1);
        file.w_stringZ(motion.name);
        file.w_u32(motion.frames);
        for (u16 bone = hip; bone < bone_count; ++bone)
        {
            file.w_u8(flTKeyPresent | flTKey16IsBit);
            file.w_u32(0);
            for (const auto& frame : frames)
            {
                for (const float value : {frame[bone].Q.x, frame[bone].Q.y, frame[bone].Q.z, frame[bone].Q.w})
                    file.w_s16(s16(iFloor(value * KEY_Quant + 0.5f)));
            }
            constexpr float farthest = 3.f;
            file.w_u32(0);
            for (const auto& frame : frames)
            {
                for (const float value : {frame[bone].T.x, frame[bone].T.y, frame[bone].T.z})
                    file.w_s16(s16(iFloor(value / farthest * KEY_Quant + 0.5f)));
            }
            const float width = farthest * KEY_QuantI;
            file.w_fvector3(Fvector{width, width, width});
            file.w_fvector3(Fvector{0.f, 0.f, 0.f});
        }
        file.close_chunk();
    }
    file.close_chunk();
}

void write_model(CMemoryWriter& file)
{
    ogf_header header{};
    header.format_version = xrOGF_FormatVersion;
    header.type = MT_SKELETON_ANIM;
    file.open_chunk(OGF_HEADER);
    file.w(&header, sizeof(header));
    file.close_chunk();
    file.open_chunk(OGF_CHILDREN_L);
    file.w_u32(0);
    file.close_chunk();

    file.open_chunk(OGF_S_BONE_NAMES);
    file.w_u32(bone_count);
    for (const BoundBone& bone : skeleton)
    {
        constexpr u8 box[sizeof(Fobb)]{};
        file.w_stringZ(bone.name);
        file.w_stringZ(bone.parent);
        file.w(box, sizeof(box));
    }
    file.close_chunk();

    file.open_chunk(OGF_S_IKDATA);
    for (const BoundBone& bone : skeleton)
    {
        const SBoneShape shape;
        file.w_u32(1);
        file.w_stringZ("default_object");
        file.w(&shape, sizeof(shape));
        file.w_u32(jtJoint);
        for (u32 axis = 0; axis < 3; ++axis)
        {
            // A knee bends back by two radians and not forward.
            file.w_float(bone.knee && axis == 0 ? -2.f : -0.4f);
            file.w_float(bone.knee && axis == 0 ? 0.f : 0.4f);
            file.w_float(1.f);
            file.w_float(1.f);
        }
        file.w_float(1.f);
        file.w_float(1.f);
        file.w_u32(0);
        for (u32 i = 0; i < 3; ++i) // the breaking force and moment, the friction
            file.w_float(0.f);
        file.w_fvector3(Fvector{0.f, 0.f, 0.f});
        file.w_fvector3(bone.place);
        file.w_float(1.f);
        file.w_fvector3(Fvector{0.f, 0.f, 0.f});
    }
    file.close_chunk();
    write_motions(file);
}

gait::Legs told_legs()
{
    gait::Legs legs;
    for (const auto& [thigh, calf, foot] :
        {std::tuple{left_thigh, left_calf, left_foot}, std::tuple{right_thigh, right_calf, right_foot}})
    {
        gait::Leg leg;
        leg.thigh = thigh;
        leg.calf = calf;
        leg.foot = foot;
        leg.tip.set(0.f, -0.05f, 0.15f);
        leg.heel.set(0.f, -0.05f, -0.05f);
        leg.side.set(foot == left_foot ? -0.04f : 0.04f, -0.05f, 0.05f);
        legs.legs.push_back(leg);
    }
    legs.root = hip;
    legs.pelvis = pelvis;
    legs.length = 0.95f;
    return legs;
}

// The model all the persons of a test are copies of.
struct Cast
{
    Skeleton model;
    MotionID walk, run, stand, squat, stride;

    Cast()
    {
        tests::start_file_system();
        CMemoryWriter file;
        write_model(file);
        IReader reader(file.pointer(), file.size());
        model.Load("tests\\person", &reader, 0);
        walk = model.ID_Cycle_Safe("walk");
        run = model.ID_Cycle_Safe("run");
        stand = model.ID_Cycle_Safe("stand");
        squat = model.ID_Cycle_Safe("squat");
        stride = model.ID_Cycle_Safe("stride");
    }
    ~Cast() { model.Release(); }
    // Every motion is there and is read as it was written.
    bool ready()
    {
        const bool all = model.LL_BoneCount() == bone_count && walk.valid() && run.valid() && stand.valid() &&
            squat.valid() && stride.valid();
        CHECK(all);
        return all;
    }
};

using Pose = std::array<Fmatrix, bone_count>;

struct Person
{
    Skeleton model;

    explicit Person(Cast& cast)
    {
        model.Copy(&cast.model);
        model.Spawn();
        model.LL_HoldTracks(true);
    }

    // It alone, at this moment of it.
    BlendRef cut(const MotionID id, const float seconds)
    {
        return model.PlayCycle(0, id, CycleStart{.seconds = seconds, .within = 0.f});
    }
    BlendRef change(const MotionID id, const float seconds)
    {
        return model.PlayCycle(0, id, CycleStart{.seconds = seconds});
    }
    void go(const float seconds) { model.LL_AdvanceTracks(seconds); }
    void go(const float seconds, const u32 frames_a_second)
    {
        for (int frame = iFloor(seconds * float(frames_a_second) + 0.5f); frame > 0; --frame)
            go(1.f / float(frames_a_second));
    }

    Pose pose()
    {
        model.CalculateBones_Invalidate();
        model.CalculateBones(TRUE);
        Pose places;
        for (u16 bone = 0; bone < bone_count; ++bone)
            places[bone] = model.LL_GetTransform(bone);
        return places;
    }
};

float farthest(const Pose& a, const Pose& b)
{
    float most = 0.f;
    for (u16 bone = 0; bone < bone_count; ++bone)
        most = std::max(most, apart(a[bone], b[bone]));
    return most;
}

// The joints alone, however they are turned.
float moved(const Pose& a, const Pose& b)
{
    float most = 0.f;
    for (u16 bone = 0; bone < bone_count; ++bone)
    {
        const float way = a[bone].c.distance_to(b[bone].c);
        if (!_valid(way))
            return way;
        most = std::max(most, way);
    }
    return most;
}

// How far a thigh or a calf is bent about what it hangs on.
float bend_of(const Pose& pose, const u16 bone, const u16 parent)
{
    Fquaternion turn;
    turn.set(Fmatrix().mul_43(Fmatrix().invert(pose[parent]), pose[bone]));
    return 2.f * std::atan2(turn.w < 0.f ? -turn.x : turn.x, std::fabs(turn.w));
}
std::array<float, 4> bends(const Pose& pose)
{
    return {bend_of(pose, left_thigh, pelvis), bend_of(pose, left_calf, left_thigh), bend_of(pose, right_thigh, pelvis),
        bend_of(pose, right_calf, right_thigh)};
}

// One joint that is taken over, all of it about one axis.
struct OneJoint
{
    BoneSet one;
    BoneKey now, after, comes, bound;
    poses::Hinge hinge;
    poses::CarriedJoint joint;

    OneJoint(const float at, const float speed, const float to, const poses::Hinge& hinge = {}) : hinge(hinge)
    {
        constexpr float seconds = 1.f / 60.f;
        one.set(0);
        for (BoneKey* const key : {&now, &after, &comes, &bound})
            *key = {.Q = bent(0.f), .T = {0.f, 0.f, 0.f}, .unused = 0.f};
        now.Q = bent(at);
        after.Q = bent(at + speed * seconds);
        comes.Q = bent(to);
        poses::carry_on(one, {.now = &now, .before = &now, .after = &after, .seconds = seconds, .comes = &comes,
            .gives_way = 0.25f, .bound = &bound, .hinges = &this->hinge}, &joint);
    }
    float rests() const
    {
        const float sign = joint.rest.Q.w < 0.f ? -1.f : 1.f;
        return 2.f * std::atan2(joint.rest.Q.x * sign, joint.rest.Q.w * sign);
    }
};
} // namespace

// The one that goes to what comes is let go for longer, and none begins at another speed than it had.
TEST(transitions, a_joint_is_let_go_by_where_it_goes)
{
    const OneJoint there(0.f, 2.f, 0.3f), away(0.f, 2.f, -0.3f), stays(0.2f, 2.f, 0.2f), still(0.2f, 0.f, 0.9f);
    CHECK_NEAR(there.rests(), 0.4328f, 0.003f);
    CHECK_NEAR(away.rests(), 0.144f, 0.003f);
    CHECK_NEAR(stays.rests(), 0.344f, 0.003f);
    CHECK_NEAR(still.rests(), 0.2f, 0.0005f);
    for (const float speed : {0.5f, 2.f, 6.f, 12.f, -3.f, -18.f})
    {
        for (const float to : {-1.2f, -0.1f, 0.05f, 0.6f, 2.f})
        {
            const OneJoint joint(0.1f, speed, to);
            const float way = joint.rests() - 0.1f, there_is = std::max((to - 0.1f) * (speed < 0.f ? -1.f : 1.f), 0.f);
            CHECK_NEAR(way * joint.joint.turn_pace, speed, 0.01f * std::fabs(speed) + 0.02f, "to %g", to);
            CHECK(std::fabs(way) < std::max(0.452f, 1.46f * there_is), "%g at %g to %g", way, speed, to);
        }
    }
    CHECK(std::fabs(OneJoint(0.f, 90.f, 0.f).rests()) < 0.452f, "a key that jumps");
}

// A knee that is bent back and goes forward comes no further than straight, one that bends is as free as any other.
TEST(transitions, a_knee_is_not_carried_past_straight)
{
    const poses::Hinge knee{0, 1.f, 0.f}, turned_knee{0, -1.f, 0.f};
    CHECK_NEAR(OneJoint(-0.1f, 4.f, -0.4f, knee).rests(), 0.f, 0.002f);
    CHECK_NEAR(OneJoint(0.1f, -4.f, 0.4f, turned_knee).rests(), 0.f, 0.002f);
    CHECK_NEAR(OneJoint(0.05f, 4.f, -0.4f, knee).rests(), 0.054f, 0.002f);
    CHECK_NEAR(OneJoint(-0.1f, 4.f, -0.4f).rests(), 0.188f, 0.003f);
    CHECK_NEAR(OneJoint(-0.1f, -4.f, 0.f, knee).rests(), OneJoint(-0.1f, -4.f, 0.f).rests(), 0.0001f);
}

// What comes is nearly a half of a turn away, and the joint goes on past it: it does not leap over to the other side.
TEST(transitions, a_turn_goes_round_the_side_it_began_on)
{
    const OneJoint taken(0.f, 6.f, deg2rad(-170.f));
    const CKeyQR key{.x = s16(iFloor(taken.comes.Q.x * KEY_Quant)), .y = 0, .z = 0,
        .w = s16(iFloor(taken.comes.Q.w * KEY_Quant))};
    const ClipSet::Track track{.number = 0, .turns = &key, .one_turn = true};
    ClipSet set;
    set.add(1, {&track, 1}, 1);
    set.finish();
    constexpr u16 bones[]{0};
    constexpr float shares[MAX_CHANNELS]{1.f, 1.f, 1.f, 1.f};
    const auto at = [&](const float seconds) {
        const poses::GivingWay pose = poses::GivingWay(1.f, 2.f).after(seconds);
        const float amount = std::min(seconds * 2.f, 1.f);
        const poses::PlayedMotion motion{.clips = &set, .bones = bones, .whole = true, .takes_over = true,
            .weight = amount * amount * (3.f - 2.f * amount)};
        Fmatrix place;
        poses::mix({.motions = {&motion, 1}, .channel_shares = shares, .bound = &taken.bound,
            .carried = {pose ? &taken.joint : nullptr, pose.age(), pose.weight()}}, taken.one, &place);
        return place;
    };
    Fmatrix last = at(0.f), must;
    must.mk_xform(taken.comes.Q, Fvector{0.f, 0.f, 0.f});
    CHECK(apart(last, Fidentity) < 1e-4f);
    for (u32 frame = 1; frame <= 130; ++frame)
    {
        const Fmatrix now = at(float(frame) / 240.f);
        CHECK(apart(now, last) < 0.07f, "%g rad at the frame %u", apart(now, last), frame);
        last = now;
    }
    CHECK(apart(last, must) < 1e-3f);
}

// The way over the ground and the turn go, height and lean and all that hangs on the bone stay.
TEST(transitions, only_the_way_over_the_ground_is_taken_out)
{
    const Fmatrix lean = Fmatrix().setHPB(0.3f, -0.2f, 0.1f);
    BoneKey root;
    root.Q.set(lean);
    root.T.set(0.7f, 1.1f, -0.4f);
    const CKeyQR turns[]{{s16(iFloor(root.Q.x * KEY_Quant)), s16(iFloor(root.Q.y * KEY_Quant)), s16(iFloor(root.Q.z * KEY_Quant)),
        s16(iFloor(root.Q.w * KEY_Quant))}, {0, 0, 0, 32767}};
    const ClipSet::Track tracks[]{{.number = 0, .turns = &turns[0], .one_turn = true, .base = root.T},
        {.number = 1, .turns = &turns[1], .one_turn = true, .base = {0.f, 0.5f, 0.f}}};
    ClipSet set;
    set.add(1, tracks, 2);
    set.finish();
    constexpr u16 bones[]{0, 1};
    constexpr float shares[MAX_CHANNELS]{1.f, 1.f, 1.f, 1.f};
    const BoneKey bound[2]{};
    BoneSet both;
    both.set(0);
    both.set(1);
    const poses::GroundWay way{.bone = 0, .place = {0.5f, 0.f, -0.1f}, .heading = 0.8f};
    const poses::PlayedMotion motion{.clips = &set, .bones = bones, .whole = true, .weight = 1.f, .taken_out = way};
    Fmatrix places[2];
    poses::mix({.motions = {&motion, 1}, .channel_shares = shares, .bound = bound}, both, places);

    // Brought again to the place and the heading the model had come to, the bone is where the motion has it.
    Fmatrix came = Fmatrix().rotateY(way.heading), must = lean;
    came.c = way.place;
    must.c = root.T;
    const Fmatrix again = Fmatrix().mul_43(came, places[0]);
    CHECK(apart(again, must) < 1e-3f, "%g", apart(again, must));
    CHECK(apart(places[1], Fmatrix().translate(0.f, 0.5f, 0.f)) < 1e-3f);
}

// At any moment of a motion another one takes over: the pose stays, and every joint goes on at the speed it had.
TEST(transitions, a_change_is_seen_neither_in_the_pose_nor_in_its_speed)
{
    Cast cast;
    if (!cast.ready())
        return;
    Person changed(cast), plain(cast);
    float would_stop = 0.f;
    for (const MotionID from : {cast.walk, cast.run, cast.stand})
    {
        for (const MotionID to : {cast.walk, cast.run, cast.stand, cast.squat})
        {
            if (from == to)
                continue;
            for (u32 i = 0; i < 24; ++i)
            {
                const float at = float(i) * 0.0413f;
                changed.cut(from, at);
                plain.cut(from, at);
                const Pose shown = changed.pose();
                changed.change(to, to == cast.squat ? 0.f : float(i) * 0.13f);
                const float leaps = farthest(changed.pose(), shown);
                CHECK(leaps < 1e-4f, "at %g: a joint is %g away at once", at, leaps);
                changed.go(step);
                plain.go(step);
                const Pose goes = changed.pose(), must = plain.pose();
                CHECK(moved(goes, must) < 0.02f, "at %g: a joint is %g from its way", at, moved(goes, must));
                would_stop = std::max(would_stop, moved(shown, must));
            }
        }
    }
    CHECK(would_stop > 0.05f, "a pose that stops at a change would be seen: %g", would_stop);
}

// Between two motions no joint goes far from both, no knee bends forward, and then the second one alone is there.
TEST(transitions, a_joint_stays_near_both_motions)
{
    Cast cast;
    if (!cast.ready())
        return;
    Person changed(cast), alone(cast);
    for (const MotionID from : {cast.walk, cast.run, cast.stand})
    {
        for (const MotionID to : {cast.walk, cast.run, cast.stand})
        {
            for (u32 i = 0; i < 24; ++i)
            {
                const float at = float(i) * 0.0413f, begins = float(i) * 0.13f;
                changed.cut(from, at);
                const std::array<float, 4> shown = bends(changed.pose());
                changed.change(to, begins);
                alone.cut(to, begins);
                for (u32 frame = 0; frame < 48; ++frame)
                {
                    changed.go(step);
                    alone.go(step);
                    const std::array<float, 4> is = bends(changed.pose()), motion = bends(alone.pose());
                    for (u32 joint = 0; joint < 4; ++joint)
                    {
                        const float beside = 0.5f * (std::fabs(is[joint] - shown[joint]) + std::fabs(is[joint] - motion[joint]) -
                            std::fabs(shown[joint] - motion[joint]));
                        CHECK(beside < 0.45f, "at %g, %u frames later: the joint %u is %g beside", at, frame, joint, beside);
                        CHECK(joint % 2 == 0 || is[joint] < 0.01f, "at %g, %u frames later: a knee bends to %g", at, frame,
                            is[joint]);
                    }
                }
                CHECK(farthest(changed.pose(), alone.pose()) < 1e-3f && changed.model.LL_PartBlendsCount(0) == 1);
            }
        }
    }
}

// The pose of a moment is the same however many frames came before it.
TEST(transitions, a_change_is_the_same_at_any_frame_rate)
{
    Cast cast;
    if (!cast.ready())
        return;
    std::vector<Pose> poses_at[3];
    constexpr u32 rates[]{15, 60, 240};
    for (u32 i = 0; i < 3; ++i)
    {
        Person person(cast);
        person.cut(cast.walk, 0.1f);
        const auto see = [&](const float seconds) {
            person.go(seconds, rates[i]);
            poses_at[i].push_back(person.pose());
        };
        see(4.f / 15.f);
        person.change(cast.run, 0.4f);
        see(1.f / 15.f);
        see(2.f / 15.f);
        // Before the second one is in.
        person.change(cast.stand, 0.2f);
        see(1.f / 15.f);
        person.change(cast.squat, 0.3f);
        see(1.f / 15.f);
        see(2.f / 15.f);
        see(4.f / 15.f);
    }
    for (u32 i = 1; i < 3; ++i)
    {
        for (size_t moment = 0; moment < poses_at[0].size(); ++moment)
        {
            const float off = farthest(poses_at[0][moment], poses_at[i][moment]);
            CHECK(off < 1e-3f, "%u frames a second, the moment %zu: %g away", rates[i], moment, off);
        }
    }
}

// One change after another, at any time of the one before.
TEST(transitions, changes_in_a_row_do_not_leap)
{
    Cast cast;
    if (!cast.ready())
        return;
    tests::Random random{17};
    Person person(cast), alone(cast);
    const MotionID motions[]{cast.walk, cast.run, cast.stand, cast.squat};
    person.cut(cast.walk, 0.f);
    BlendRef plays;
    for (u32 change = 0; change < 600; ++change)
    {
        const Pose shown = person.pose();
        plays = person.change(motions[random.below(4)], random(0.f, 1.f));
        Pose last = person.pose();
        CHECK(farthest(shown, last) < 1e-4f, "change %u: a joint is %g away at once", change, farthest(shown, last));
        for (u32 frame = random.below(40); frame; --frame)
        {
            person.go(step);
            const Pose now = person.pose();
            CHECK(moved(last, now) < 0.25f, "after the change %u a joint goes %g in a frame", change, moved(last, now));
            last = now;
        }
    }
    person.go(0.5f, 120);
    CHECK(plays && person.model.LL_PartBlendsCount(0) == 1);
    if (!plays)
        return;
    alone.cut(plays->motionID, plays->timeCurrent);
    CHECK(farthest(person.pose(), alone.pose()) < 1e-3f);
}

TEST(transitions, a_motion_begins_where_it_is_told)
{
    Cast cast;
    if (!cast.ready())
        return;
    Person person(cast);
    const auto begins = [&](const MotionID id, const float seconds) { return person.cut(id, seconds)->timeCurrent; };
    CHECK_NEAR(begins(cast.walk, 0.3f), 0.3f, 1e-6f);
    CHECK_NEAR(begins(cast.walk, 1.25f), 0.25f, 1e-3f, "a loop goes round");
    CHECK_NEAR(begins(cast.walk, -0.25f), 0.75f, 1e-3f, "and back");
    CHECK_NEAR(begins(cast.squat, 7.f), 1.f, 1e-3f, "one that stops has nothing past its end");
    CHECK(begins(cast.squat, -7.f) == 0.f && begins(cast.walk, std::numeric_limits<float>::quiet_NaN()) == 0.f);

    // It ends sooner by as much as it left out, and says so once.
    u32 told = 0;
    const BlendRef squats = person.model.PlayCycle(BI_NONE, cast.squat, CycleStart{.seconds = 0.6f},
        [](CBlend* blend) { ++*static_cast<u32*>(blend->CallbackParam); }, &told);
    CHECK(squats && squats->bone_or_part == 0 && squats->timeCurrent == 0.6f, "it plays on the part its file names");
    if (!squats)
        return;
    const float left = (squats->last() - 0.6f) / squats->speed;
    float passed = 0.f;
    for (; !told && passed < 2.f; passed += step)
        person.go(step);
    CHECK(passed >= left - 1e-3f && passed < left + step + 1e-3f, "%g s of %g", passed, left);
    person.go(1.f, 60);
    CHECK(told == 1);

    // A tenth of a second to come in, whatever its file says, and none at all.
    person.cut(cast.walk, 0.2f);
    person.model.PlayCycle(0, cast.run, CycleStart{.within = 0.1f});
    person.go(0.09f, 100);
    CHECK(person.model.LL_PartBlendsCount(0) == 2);
    person.go(0.02f, 100);
    CHECK(person.model.LL_PartBlendsCount(0) == 1);
    CHECK_NEAR(person.model.LL_PartBlend(0, 0)->blendAmount, 1.f, 1e-6f);
    person.cut(cast.stand, 0.f);
    CHECK(person.model.LL_PartBlendsCount(0) == 1);
}

// The nearest moment of the motion that plays is the one it is at.
TEST(transitions, a_nearest_moment_is_the_one_it_was_taken_from)
{
    Cast cast;
    if (!cast.ready())
        return;
    Person person(cast);
    BoneSet counted;
    for (const u16 bone : {left_calf, left_foot, right_calf, right_foot, left_thigh, right_thigh})
        counted.set(bone);
    for (const MotionID id : {cast.walk, cast.run})
    {
        const float turn = float(person.model.LL_MotionFrames(id) - 1) * SAMPLE_SPF;
        for (u32 i = 0; i < 40; ++i)
        {
            const float at = std::fmod(float(i) * 0.0243f, turn);
            person.cut(id, at);
            float cost = -1.f, other = -1.f;
            const float found = person.model.LL_NearestMoment(id, 0, counted, 0.f, turn, &cost);
            const float off = std::fabs(found - at);
            CHECK(std::min(off, turn - off) < SAMPLE_SPF / 3.f, "%g s is found at %g", at, found);
            CHECK(cost >= 0.f && cost < 0.005f, "it costs %g", cost);
            person.model.LL_NearestMoment(cast.stand, 0, counted, 0.f, 1.f, &other);
            CHECK(other > 4.f * cost, "another motion costs %g, this one %g", other, cost);
        }
        person.cut(id, 0.6f * turn);
        const float inside = person.model.LL_NearestMoment(id, 0, counted, 0.1f, 0.3f);
        CHECK(inside >= 0.1f - 1e-4f && inside <= 0.3f + SAMPLE_SPF / 2.f, "%g s", inside);
    }

    // The body of this one goes over the ground: where it is does not count.
    person.model.LL_TellLegs(told_legs());
    for (const float at : {0.35f, 0.5f, 0.61f, 0.8f})
    {
        person.cut(cast.stride, at);
        const float found = person.model.LL_NearestMoment(cast.stride, 0, counted, 0.2f, 1.f);
        CHECK(std::fabs(found - at) < SAMPLE_SPF / 3.f, "%g s is found at %g", at, found);
    }

    // The end of one that stops is no place to begin at.
    person.cut(cast.squat, 1.f);
    person.go(1.f);
    const float latest = person.model.LL_NearestMoment(cast.squat, 0, counted, 0.f, 10.f);
    CHECK(latest > 0.5f && latest <= 1.f - 0.3f * person.model.LL_GetMotionDef(cast.squat)->Speed() + 1e-3f, "%g s", latest);
}

// The body of a motion that is played in place stays over its point from the first moment, and what is asked of the motion
// itself is answered as ever.
TEST(transitions, a_motion_in_place_holds_the_body_over_its_point)
{
    Cast cast;
    if (!cast.ready())
        return;
    Person person(cast), other(cast);
    CHECK(!person.model.LL_Legs() && !person.model.LL_Gait(cast.stride));
    person.model.LL_TellLegs(told_legs());
    const gait::Legs* const legs = person.model.LL_Legs();
    gait::Legs shorter = told_legs();
    shorter.length = 0.5f;
    other.model.LL_TellLegs(shorter);
    CHECK(legs && legs == other.model.LL_Legs() && legs->length == 0.95f, "the copies share the legs that are told first");

    for (const bool in_place : {true, false})
    {
        person.cut(cast.walk, 0.3f);
        const Pose shown = person.pose();
        person.model.PlayCycle(0, cast.stride, CycleStart{.seconds = 0.2f, .in_place = in_place});
        CHECK(farthest(person.pose(), shown) < 1e-4f, "%g away at once", farthest(person.pose(), shown));
        if (in_place)
        {
            const gait::Gait* const gait = person.model.LL_Gait(cast.stride);
            CHECK(gait && gait->known() && gait->travels, "its way is known before it is shown");
        }
        float farthest_way = 0.f;
        for (u32 frame = 0; frame < 140; ++frame)
        {
            person.go(step);
            const Fvector place = person.pose()[hip].c;
            farthest_way = std::max(farthest_way, std::hypot(place.x, place.z));
        }
        CHECK(in_place ? farthest_way < 0.02f : farthest_way > 1.f, "the body goes %g m", farthest_way);
    }
    Fmatrix place;
    person.model.LL_MotionPlace(cast.stride, 1.f, hip, place);
    CHECK_NEAR(place.c.z, stride_speed, 0.01f);
}

TEST(transitions_bench, a_nearest_moment_is_found)
{
    Cast cast;
    if (!cast.ready())
        return;
    Person person(cast);
    person.cut(cast.walk, 0.4f);
    BoneSet counted;
    for (u16 bone = hip; bone < bone_count; ++bone)
        counted.set(bone);
    constexpr u32 rounds = 5000;
    float sum = 0.f;
    const tests::Stopwatch watch;
    for (u32 round = 0; round < rounds; ++round)
        sum += person.model.LL_NearestMoment(cast.walk, 0, counted, 0.f, 2.f);
    printf("  a moment among %u frames by %u bones: %.2f us (%g)\n", person.model.LL_MotionFrames(cast.walk) - 1, counted.count(),
        watch.ms() * 1000. / rounds, sum);
}
