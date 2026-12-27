// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The store of the keys of motions and the mix of them, over made up clips: no game is needed.
#include "xrCore/xrCore.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Animation/BoneTree.h"
#include "xrCore/Animation/MotionMix.h"
#include "xrCore/Animation/SkeletonMotionDefs.hpp"

#include "check.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

namespace
{
std::mt19937 dice(7);

float between(const float least, const float most) { return std::uniform_real_distribution(least, most)(dice); }

Fquaternion any_turn()
{
    Fquaternion turn;
    turn.set(between(-1.f, 1.f), between(-1.f, 1.f), between(-1.f, 1.f), between(-1.f, 1.f));
    return turn.normalize();
}

CKeyQR stored(const Fquaternion& turn)
{
    const auto key = [](const float x) { return s16(clampr(iFloor(x * KEY_Quant + 0.5f), -32767, 32767)); };
    return {.x = key(turn.x), .y = key(turn.y), .z = key(turn.z), .w = key(turn.w)};
}

Fquaternion read(const CKeyQR& key)
{
    Fquaternion turn;
    turn.set(float(key.w) * KEY_QuantI, float(key.x) * KEY_QuantI, float(key.y) * KEY_QuantI, float(key.z) * KEY_QuantI);
    return turn;
}

enum class Kind : u8
{
    Still,
    Repeats, // a key a frame, all of them the same
    Small,
    Wide,
};

// A track of a file and what it says.
struct MadeTrack
{
    std::vector<CKeyQR> turns;
    std::vector<CKeyQT8> small_places;
    std::vector<CKeyQT16> places;
    ClipSet::Track track;

    MadeTrack(const u16 number, const u32 frames, const Kind turning, const Kind moving)
    {
        Fquaternion turn = any_turn();
        for (u32 frame = 0; frame < (turning == Kind::Still ? 1 : frames); ++frame)
        {
            turns.push_back(stored(turn));
            if (turning == Kind::Repeats)
                continue;
            Fvector axis{between(-1.f, 1.f), between(-1.f, 1.f), between(-1.f, 1.f)};
            turn.mul(Fquaternion().rotation(axis.normalize_safe(), between(0.f, 0.5f)), Fquaternion(turn));
        }
        const auto key = [](const int most) { return std::uniform_int_distribution(-most, most)(dice); };
        for (u32 frame = 0; frame < frames; ++frame)
        {
            if (moving == Kind::Small)
                small_places.push_back({s8(key(127)), s8(key(127)), s8(key(127))});
            else if (moving != Kind::Still)
                places.push_back(moving == Kind::Repeats && frame ? places[0] : CKeyQT16{s16(key(32767)), s16(key(32767)), s16(key(32767))});
        }
        // The places are within a metre and a half of the base, whatever the width of a key.
        const float step = moving == Kind::Small ? 0.01f : 0.00004f;
        track = {.number = number, .turns = turns.data(), .one_turn = turning == Kind::Still,
            .places = places.empty() ? nullptr : places.data(), .small_places = small_places.empty() ? nullptr : small_places.data(),
            .scale = {between(0.f, step), between(0.f, step), between(0.f, step)},
            .base = {between(-1.f, 1.f), between(-1.f, 1.f), between(-1.f, 1.f)}};
    }

    Fquaternion turn(const u32 frame) const { return read(turns[turns.size() == 1 ? 0 : frame]); }
    Fvector place(const u32 frame) const
    {
        const auto at = [&](const auto& key) -> Fvector {
            return {float(key.x1) * track.scale.x + track.base.x, float(key.y1) * track.scale.y + track.base.y,
                float(key.z1) * track.scale.z + track.base.z};
        };
        return !places.empty() ? at(places[frame]) : !small_places.empty() ? at(small_places[frame]) : track.base;
    }
};

struct MadeClip
{
    u32 frames;
    std::vector<MadeTrack> tracks;

    MadeClip(const u32 frames, const u16 count) : frames(frames)
    {
        tracks.reserve(count);
        for (u16 i = 0; i < count; ++i)
            tracks.emplace_back(i, frames, i % 5 == 1 ? Kind::Still : i % 5 == 3 ? Kind::Repeats : Kind::Wide, Kind(i % 4));
    }
    void add_to(ClipSet& set, const u32 track_count) const
    {
        std::vector<ClipSet::Track> list;
        for (const MadeTrack& made : tracks)
            list.push_back(made.track);
        set.add(frames, list, track_count);
    }
};

std::vector<u16> straight(const u16 count)
{
    std::vector<u16> bones(count);
    for (u16 i = 0; i < count; ++i)
        bones[i] = i;
    return bones;
}

// The shorter way round by the sines.
Fquaternion turned(const Fquaternion& a, Fquaternion b, const float share)
{
    double cosine = double(a.x) * b.x + double(a.y) * b.y + double(a.z) * b.z + double(a.w) * b.w;
    const double sign = cosine < 0.0 ? -1.0 : 1.0;
    const double angle = std::acos(std::min(cosine * sign, 1.0)), sine = std::sin(angle);
    const double from = sine < 1e-6 ? 1.0 - share : std::sin((1.0 - share) * angle) / sine;
    const double to = sign * (sine < 1e-6 ? share : std::sin(share * angle) / sine);
    Fquaternion turn;
    turn.set(float(a.w * from + b.w * to), float(a.x * from + b.x * to), float(a.y * from + b.y * to), float(a.z * from + b.z * to));
    return turn;
}

float apart(const Fquaternion& a, const Fquaternion& b)
{
    return std::max({std::fabs(a.x - b.x), std::fabs(a.y - b.y), std::fabs(a.z - b.z), std::fabs(a.w - b.w)});
}
bool same(const Fquaternion& a, const Fquaternion& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; }
} // namespace

TEST(clips, a_set_of_bones_counts_past_a_word)
{
    for (const u32 bones : {1u, 63u, 64u, 65u, 128u, 200u, 256u, 300u})
    {
        BoneSet shown;
        for (u32 bone = 0; bone < bones; ++bone)
            shown.set(bone);
        const u32 fit = std::min(bones, BoneSet::capacity);
        CHECK(shown.count() == fit, "%u bones", bones);
        u32 next = 0;
        shown.for_each([&](const u16 bone) { CHECK(bone == next++); });
        CHECK(next == fit);
        shown.set(0, false);
        CHECK(shown.count() == fit - 1, "%u bones, one hidden", bones);
        CHECK(!shown.test(0) && shown.test(64) == bones > 64, "%u bones: the first is not the sixty-fifth", bones);
        CHECK((BoneSet::all() - shown).count() == BoneSet::capacity - fit + 1);
        CHECK((BoneSet::all() & shown) == shown && shown.empty() == (bones == 1));
    }
}

TEST(clips, a_tree_goes_from_a_bone_to_what_hangs_on_it)
{
    vecBones bones;
    for (u16 id = 0; id < 6; ++id)
        bones.push_back(xr_new<CBoneData>(id));
    const auto hang = [&](const u16 bone, const u16 parent) {
        bones[bone]->SetParentID(parent);
        if (parent != BI_NONE)
            bones[parent]->children.push_back(bones[bone]);
    };
    // The root is not the first of them, and a parent may come after its child.
    hang(2, BI_NONE);
    hang(0, 4);
    hang(1, 2);
    hang(4, 2);
    // These two hang on each other.
    hang(3, 5);
    hang(5, 3);

    const BoneTree tree(bones, 2);
    CHECK(tree.root() == 2 && tree.from(2).size() == 4 && tree.parent(2) == BI_NONE);
    BoneSet made;
    for (const auto& [bone, parent] : tree.from(2))
    {
        CHECK(parent == tree.parent(bone) && (parent == BI_NONE || made.test(parent)), "bone %u comes before its parent", bone);
        made.set(bone);
    }
    CHECK(tree.from(4).size() == 2 && tree.from(4)[0].bone == 4 && tree.from(4)[1].bone == 0);
    CHECK(tree.from(1).size() == 1);
    for (CBoneData* bone : bones)
        xr_delete(bone);
}

TEST(clips, a_clip_gives_back_the_keys_of_its_file)
{
    const MadeClip first(9, 11), second(1, 11), third(31, 6);
    ClipSet set;
    for (const MadeClip* clip : {&first, &second, &third})
        clip->add_to(set, 11);
    set.finish();
    CHECK(set.size() == 3 && set.whole(0) && set.whole(1) && !set.whole(2));

    const std::vector<u16> bones = straight(11);
    u8 wanted[ClipSet::key_count]{};
    std::fill_n(wanted, 11, u8(1));
    u32 number = 0;
    for (const MadeClip* clip : {&first, &second, &third})
    {
        CHECK(set.frames(number) == clip->frames);
        for (u32 frame = 0; frame < clip->frames; ++frame)
        {
            const ClipSet::Moment now = set.at(number, (float(frame) + 0.25f) * SAMPLE_SPF);
            CHECK(now.frame == frame && now.next == (frame + 1) % clip->frames);
            BoneKey keys[ClipSet::key_count], on_key[ClipSet::key_count];
            set.sample(number, {frame, now.next, 0.f}, bones.data(), wanted, on_key);
            set.sample(number, now, bones.data(), wanted, keys);
            for (u16 i = 0; i < clip->tracks.size(); ++i)
            {
                const MadeTrack& track = clip->tracks[i];
                CHECK(same(on_key[i].Q, track.turn(frame)), "clip %u, frame %u, track %u", number, frame, i);
                CHECK(on_key[i].T.similar(track.place(frame), 1e-7f), "clip %u, frame %u, track %u", number, frame, i);
                CHECK(apart(keys[i].Q, turned(track.turn(frame), track.turn(now.next), now.share)) < 4e-5f, "clip %u, frame %u, track %u",
                    number, frame, i);
                Fvector place;
                place.lerp(track.place(frame), track.place(now.next), now.share);
                CHECK(keys[i].T.similar(place, 2e-6f), "clip %u, frame %u, track %u", number, frame, i);
            }
        }
        ++number;
    }
    // A clip turns over at its end.
    CHECK(set.at(0, 9.f * SAMPLE_SPF).frame == 0 && set.at(0, 8.5f * SAMPLE_SPF).next == 0);
}

// Only the bones that are asked have to be read, and a clip leaves alone those it does not tell.
TEST(clips, what_a_clip_does_not_tell_stays)
{
    const MadeClip clip(5, 7);
    ClipSet set;
    clip.add_to(set, 9);
    set.finish();
    std::vector<u16> bones = straight(9);
    bones[2] = ClipSet::nobody;
    u8 wanted[ClipSet::key_count]{};
    wanted[6] = wanted[7] = wanted[2] = 1;
    BoneKey keys[ClipSet::key_count];
    for (BoneKey& key : keys)
        key.T.set(5.f, 5.f, 5.f);
    set.sample(0, {2, 3, 0.f}, bones.data(), wanted, keys);
    CHECK(keys[6].T.similar(clip.tracks[6].place(2), 1e-7f) && same(keys[6].Q, clip.tracks[6].turn(2)));
    CHECK(keys[7].T.x == 5.f && keys[2].T.x == 5.f);
}

TEST(clips, a_track_that_stands_still_is_one_key)
{
    static constexpr u32 frames = 400;
    const auto bytes = [](const Kind turning, const Kind moving) {
        ClipSet set;
        std::vector<MadeTrack> tracks;
        tracks.reserve(8);
        std::vector<ClipSet::Track> list;
        for (u16 i = 0; i < 8; ++i)
            list.push_back(tracks.emplace_back(i, frames, turning, moving).track);
        set.add(frames, list, 8);
        set.finish();
        return set.bytes();
    };
    CHECK(bytes(Kind::Repeats, Kind::Repeats) == bytes(Kind::Still, Kind::Still));
    CHECK(bytes(Kind::Still, Kind::Still) < 1024);
    CHECK(bytes(Kind::Wide, Kind::Wide) < 8 * frames * (sizeof(CKeyQR) + sizeof(CKeyQT16)) + 1024);
}

// Of two motions the weights decide, and what a channel above adds is what it changed since its first frame.
TEST(clips, motions_are_mixed_by_their_weights)
{
    constexpr u16 count = 6;
    const MadeClip clip(8, count);
    ClipSet set;
    clip.add_to(set, count);
    set.finish();
    const std::vector<u16> tracks = straight(count);
    std::vector<BoneKey> bound(count);
    BoneSet bones;
    for (u16 i = 0; i < count; ++i)
        bones.set(i);
    const float shares[MAX_CHANNELS]{1.f, 1.f, 0.5f, 1.f};
    const auto motion = [&](const u32 frame, const float weight, const u8 channel = 0) {
        return poses::PlayedMotion{.clips = &set, .bones = tracks.data(), .channel = channel, .whole = true,
            .seconds = float(frame) * SAMPLE_SPF, .weight = weight};
    };
    const auto place = [&](std::initializer_list<poses::PlayedMotion> motions, const u16 bone) {
        Fmatrix places[BoneSet::capacity];
        poses::mix({.motions = {motions.begin(), motions.size()}, .channel_shares = shares, .bound = bound.data()}, bones, places);
        return places[bone];
    };
    const auto close = [](const Fmatrix& a, const Fmatrix& b) { return a.i.similar(b.i, 1e-3f) && a.j.similar(b.j, 1e-3f) &&
        a.k.similar(b.k, 1e-3f) && a.c.similar(b.c, 1e-3f); };
    for (u16 bone = 0; bone < count; ++bone)
    {
        const MadeTrack& track = clip.tracks[bone];
        Fmatrix must;
        must.mk_xform(track.turn(3), track.place(3));
        CHECK(close(place({motion(3, 0.2f)}, bone), must), "bone %u: a motion alone is whole whatever its weight", bone);
        CHECK(close(place({motion(3, 1.f), motion(6, 0.f)}, bone), must), "bone %u: a motion of no weight", bone);

        must.mk_xform(turned(track.turn(3), track.turn(6), 0.25f), Fvector().lerp(track.place(3), track.place(6), 0.25f));
        CHECK(close(place({motion(3, 0.75f), motion(6, 0.25f)}, bone), must), "bone %u: a quarter of the second motion", bone);

        Fvector moved;
        moved.sub(track.place(6), track.place(0)).mul(0.5f).add(track.place(3));
        CHECK(place({motion(3, 1.f), motion(6, 1.f, 2)}, bone).c.similar(moved, 1e-3f), "bone %u: half of a change", bone);
    }
    const Fmatrix nothing = place({}, 0);
    CHECK(close(nothing, Fidentity), "without a motion a bone stands on its parent");
}

// A pose that gives way goes on the way it went, slower and slower, while a motion comes in over it.
TEST(clips, a_pose_goes_on_and_gives_way)
{
    const poses::GivingWay pose(0.5f, 2.f);
    CHECK(pose && pose.weight() == 1.f && pose.age() == 0.f && std::fabs(pose.left() - 0.25f) < 1e-6f);
    CHECK(std::fabs(pose.after(0.1f).amount() - 0.3f) < 1e-6f && std::fabs(pose.after(0.1f).age() - 0.1f) < 1e-6f);
    CHECK(pose.after(0.1f).weight() < 1.f && std::fabs(pose.after(0.1f).after(0.1f).weight() - pose.after(0.2f).weight()) < 1e-5f);
    CHECK(std::fabs(pose.after(0.2f).after(-0.1f).amount() - 0.3f) < 1e-6f, "back as far as it went");
    CHECK(pose.after(0.1f).after(-1.f).amount() == 0.5f && pose.after(0.1f).after(-1.f).age() == 0.f, "and no further");
    CHECK(!pose.after(0.26f) && pose.after(0.26f).weight() == 0.f && !poses::GivingWay());

    constexpr u16 count = 6;
    constexpr float frame = 1.f / 60.f;
    BoneSet bones;
    std::vector<BoneKey> now(count), soon(count);
    std::vector<poses::CarriedJoint> joints(count);
    const std::vector<poses::Hinge> hinges(count);
    // Every joint turns by a quarter of a radian a second and goes up by a third of a metre.
    const auto gone = [&](const u16 bone, const float seconds) {
        Fvector axis{1.f, 0.f, 0.f};
        BoneKey key;
        key.Q.mul(Fquaternion().rotation(axis, 0.24f * seconds), now[bone].Q);
        key.T.add(now[bone].T, Fvector{0.f, 0.3f * seconds, 0.f});
        return key;
    };
    for (u16 i = 0; i < count; ++i)
    {
        bones.set(i);
        now[i].Q = any_turn();
        now[i].T.set(between(-1.f, 1.f), between(-1.f, 1.f), between(-1.f, 1.f));
        soon[i] = gone(i, frame);
    }
    // What comes is where the joints are already, so they stop as soon as any do.
    poses::carry_on(bones, {.now = now.data(), .before = now.data(), .after = soon.data(), .seconds = frame,
        .comes = now.data(), .gives_way = pose.left(), .bound = now.data(), .hinges = hinges.data()}, joints.data());

    const MadeClip clip(8, count);
    ClipSet set;
    clip.add_to(set, count);
    set.finish();
    const std::vector<u16> tracks = straight(count);
    const float shares[MAX_CHANNELS]{1.f, 1.f, 1.f, 1.f};
    for (const float age : {0.f, 0.036f, 0.072f, 0.5f})
    {
        for (const float weight : {0.f, 1.f})
        {
            const poses::PlayedMotion motion{.clips = &set, .bones = tracks.data(), .whole = true, .weight = weight};
            Fmatrix places[BoneSet::capacity];
            poses::mix({.motions = {&motion, 1}, .channel_shares = shares, .bound = now.data(),
                .carried = {joints.data(), age, 1.f}}, bones, places);
            for (u16 i = 0; i < count; ++i)
            {
                const BoneKey stands = gone(i, 0.072f * (1.f - std::exp(-age / 0.072f)));
                Fmatrix must;
                must.mk_xform(turned(stands.Q, clip.tracks[i].turn(0), weight / 2.f),
                    Fvector().lerp(stands.T, clip.tracks[i].place(0), weight / 2.f));
                CHECK(places[i].i.similar(must.i, 1e-3f) && places[i].j.similar(must.j, 1e-3f) && places[i].c.similar(must.c, 1e-3f),
                    "a motion of weight %g over the pose %g s later: bone %u", weight, age, i);
            }
        }
    }
}

TEST(clips_bench, a_pose_of_a_person)
{
    constexpr u16 count = 46;
    const MadeClip clip(60, count);
    ClipSet set;
    clip.add_to(set, count);
    set.finish();
    const std::vector<u16> tracks = straight(count);
    std::vector<BoneKey> bound(count);
    BoneSet bones;
    for (u16 i = 0; i < count; ++i)
        bones.set(i);
    const float shares[MAX_CHANNELS]{1.f, 1.f, 1.f, 1.f};
    for (const u32 playing : {1u, 2u, 4u})
    {
        constexpr u32 rounds = 20000;
        Fmatrix places[BoneSet::capacity];
        float sum = 0.f;
        const auto began = std::chrono::steady_clock::now();
        for (u32 round = 0; round < rounds; ++round)
        {
            poses::PlayedMotion motions[4];
            for (u32 i = 0; i < playing; ++i)
                motions[i] = {.clips = &set, .bones = tracks.data(), .whole = true, .seconds = float((round * 7 + i * 13) % 1900) / 1000.f,
                    .weight = 1.f / float(i + 1)};
            poses::mix({.motions = {motions, playing}, .channel_shares = shares, .bound = bound.data()}, bones, places);
            sum += places[round % count].c.x;
        }
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - began).count();
        printf("  %u motions of %u bones: %.2f us a pose (%g)\n", playing, count, us / rounds, sum);
    }
}
