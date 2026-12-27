// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Skeletons under test: the game's own models without their meshes, posed by their own motions.
#include "Layers/Vulkan/Render/stdafx.h"

#include "Layers/Vulkan/Render/SkeletonAnimated.h"
#include "xrCore/Animation/AnimationBlendSettings.hpp"
#include "xrCore/Animation/PosePhase.h"
#include "xrCore/Animation/SkeletonMotions.hpp"
#include "xrCore/FMesh.hpp"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrGame/item/da_hud_hands.h"

#include "check.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <map>
#include <memory>
#include <span>
#include <sstream>
#include <thread>
#include <utility>
#include <vector>

using Skeleton = xray::render::CKinematicsAnimated;

namespace
{
constexpr u32 frame_ms = 16;

// The models the goldens are recorded from: people, beasts, hands, a weapon in the hands.
constexpr const char* golden_models[] = {
    "actors\\stalker_neutral\\stalker_neutral_1",
    "monsters\\flesh\\flesh",
    "monsters\\dog\\dog",
    "monsters\\krovosos\\krovosos",
    "monsters\\snork\\snork",
    "monsters\\crow\\crow",
    "dynamics\\weapons\\wpn_hand\\wpn_hand_loner_novice",
    "dynamics\\weapons\\wpn_ak74\\wpn_ak74_hud",
};

bool mount()
{
    if (!tests::mount_game())
        return false;
    static const bool prepared = [] {
        string_path data;
        FS.update_path(data, "$game_data$", "");
        for (const auto& [alias, folder] : {std::pair{"$game_meshes$", "meshes\\"}, std::pair{"$level$", "levels\\"}})
        {
            if (!FS.path_exist(alias))
                FS.append_path(alias, data, folder, false);
        }
        return true;
    }();
    return prepared;
}

void step_frame(u32 ms = frame_ms)
{
    ++Device.dwFrame;
    Device.dwTimeGlobal += ms;
    Device.dwTimeDelta = ms;
    Device.fTimeDelta = float(ms) / 1000.f;
    Device.fTimeGlobal = float(Device.dwTimeGlobal) / 1000.f;
}

// The model's file without what needs a device: the meshes, the texture, the level of detail. Named as another model, it
// takes the parts of its motions from that one's settings.
std::unique_ptr<Skeleton> load_original(const char* name, const char* named, std::span<const shared_str> motions)
{
    string_path file;
    if (!FS.exist(file, "$game_meshes$", name, ".ogf"))
        return nullptr;
    IReader* source = FS.r_open(file);
    CMemoryWriter stripped;
    for (const u32 id : {u32(OGF_HEADER), u32(OGF_S_BONE_NAMES), u32(OGF_S_IKDATA), u32(OGF_S_USERDATA),
             u32(OGF_S_MOTION_REFS), u32(OGF_S_MOTION_REFS2), u32(OGF_S_MOTIONS), u32(OGF_S_SMPARAMS)})
    {
        IReader* chunk = source->open_chunk(id);
        if (!chunk)
            continue;
        stripped.open_chunk(id);
        stripped.w(chunk->pointer(), chunk->length());
        stripped.close_chunk();
        chunk->close();
    }
    stripped.open_chunk(OGF_CHILDREN_L);
    stripped.w_u32(0);
    stripped.close_chunk();
    FS.r_close(source);

    IReader reader(stripped.pointer(), stripped.size());
    ogf_header header;
    reader.r_chunk_safe(OGF_HEADER, &header, sizeof(header));
    if (header.type != MT_SKELETON_ANIM)
        return nullptr;
    auto model = std::make_unique<Skeleton>();
    model->Load(named, &reader, 0, motions);
    return model;
}

struct Model
{
    std::unique_ptr<Skeleton> original, instance;

    explicit Model(const char* name) : Model(name, name) {}
    Model(const char* name, const char* named, std::span<const shared_str> motions = {})
        : original(load_original(name, named, motions))
    {
        if (!original)
            return;
        instance = std::make_unique<Skeleton>();
        instance->Copy(original.get());
        instance->Spawn();
    }
    ~Model()
    {
        if (original)
            original->Release();
    }
    explicit operator bool() const { return bool(instance); }
    Skeleton* operator->() const { return instance.get(); }

    std::map<std::string, MotionID> motions(bool fx) const
    {
        std::map<std::string, MotionID> all;
        for (u16 slot = 0; slot < instance->LL_MotionsSlotCount(); ++slot)
        {
            const shared_motions& set = instance->LL_MotionsSlot(slot);
            for (const auto& [motion, index] : fx ? *set.fx() : *set.cycle())
            {
                MotionID id;
                id.set(slot, index);
                all[motion.c_str()] = id;
            }
        }
        return all;
    }
};

// Up to count of them, evenly over the names.
std::vector<std::pair<std::string, MotionID>> pick(const std::map<std::string, MotionID>& all, size_t count)
{
    std::vector<std::pair<std::string, MotionID>> list(all.begin(), all.end()), chosen;
    for (size_t i = 0; i < count && i < list.size(); ++i)
        chosen.push_back(list[list.size() <= count ? i : i * (list.size() - 1) / (count - 1)]);
    return chosen;
}

void evaluate(Skeleton& skeleton)
{
    skeleton.CalculateBones_Invalidate();
    skeleton.CalculateBones(TRUE);
}

// A point beside each bone's joint tells its place and its rotation in three numbers.
void write_pose(std::ostream& out, Skeleton& skeleton)
{
    char text[64];
    for (u16 bone = 0; bone < skeleton.LL_BoneCount(); ++bone)
    {
        Fvector point;
        skeleton.LL_GetTransform(bone).transform_tiny(point, Fvector{0.3f, 0.5f, 0.7f});
        snprintf(text, sizeof(text), " %.4f %.4f %.4f", point.x, point.y, point.z);
        out << text;
    }
    out << '\n';
}

// Lines of words and numbers: the words are equal, the numbers near.
void near_golden(const char* name, const std::string& text, double tolerance)
{
    if (tests::recording())
        return tests::golden(name, text);
    std::ifstream file(tests::golden_folder() + "/" + name, std::ios::binary);
    if (!file)
        return tests::fail(name, 0, "the golden is recorded", "run with --record");
    std::istringstream actual(text);
    std::string a, b;
    for (int line = 1;; ++line)
    {
        const bool has_a = bool(std::getline(file, a)), has_b = bool(std::getline(actual, b));
        if (!has_a && !has_b)
            return;
        std::istringstream words_a(a), words_b(b);
        std::string x, y;
        for (int word = 1; has_a && has_b; ++word)
        {
            const bool more_a = bool(words_a >> x), more_b = bool(words_b >> y);
            if (!more_a && !more_b)
                break;
            double p = 0., q = 0.;
            const bool numbers = more_a && more_b &&
                std::from_chars(x.data(), x.data() + x.size(), p).ptr == x.data() + x.size() &&
                std::from_chars(y.data(), y.data() + y.size(), q).ptr == y.data() + y.size();
            if (more_a != more_b || (numbers ? std::fabs(p - q) > tolerance : x != y))
            {
                tests::fail(name, line, "the golden holds", "word %d: recorded '%s', now '%s'", word,
                    more_a ? x.c_str() : "<end>", more_b ? y.c_str() : "<end>");
                break;
            }
        }
        if (has_a != has_b)
            return tests::fail(name, line, "the golden holds", "the number of lines changed");
    }
}
} // namespace

// Every pose here is what the released engine shows: one motion alone, two motions while one gives way to the other, and
// a motion with an effect over it. Two cycles go on together as those of the hands do, at the rates of the world.
void play_together(Skeleton& model, const MotionID id, const BOOL mix)
{
    CMotionDef& motion = *model.LL_GetMotionDef(id);
    float least = AnimationBlend::g_min_time;
    if (motion.StopAtEnd() && motion.Speed() > EPS_S)
    {
        const float length = float(model.LL_MotionFrames(id)) * SAMPLE_SPF - (SAMPLE_SPF + EPS);
        if (const float plays = length / motion.Speed(); plays > EPS_S)
            least = std::min(least, plays);
    }
    model.LL_KeepAuthoredBlends();
    model.LL_PlayCycle(motion.bone_or_part, id, mix, AnimationBlend::ApplyMinimumTime(motion.Accrue(), least),
        AnimationBlend::ApplyMinimumTime(motion.Falloff(), least), motion.Speed(), motion.StopAtEnd(), nullptr, nullptr);
}

namespace
{
// What a file says of itself, right or not.
struct Damage
{
    u16 version{xrOGF_SMParamsVersion};
    u32 count{1}, frames{7};
    bool has_keys{true};
    size_t settings{size_t(-1)}; // the most bytes of them
};

// A file of motions: a cycle of a few frames over a part of these bones. `tracks`: how many of them the file has.
std::unique_ptr<motions_value> read_cycle(
    const std::vector<const char*>& named, size_t tracks, const vecBones& skeleton, const Damage& damage = {})
{
    CMemoryWriter settings;
    settings.w_u16(damage.version);
    settings.w_u16(1);
    settings.w_stringZ("Torso");
    settings.w_u16(u16(named.size()));
    for (size_t i = 0; i < named.size(); ++i)
    {
        settings.w_stringZ(named[i]);
        settings.w_u32(u32(i));
    }
    settings.w_u16(1);
    settings.w_stringZ("Stand");
    settings.w_u32(0);
    settings.w_u16(0);
    settings.w_u16(0);
    for (const float value : {1.f, 1.f, 2.f, 2.f})
        settings.w_float(value);
    settings.w_u32(0);

    CMemoryWriter file;
    file.open_chunk(OGF_S_SMPARAMS);
    file.w(settings.pointer(), std::min(size_t(settings.size()), damage.settings));
    file.close_chunk();
    file.open_chunk(OGF_S_MOTIONS);
    file.open_chunk(0);
    file.w_u32(damage.count);
    file.close_chunk();
    file.open_chunk(damage.has_keys ? 1 : 2);
    file.w_stringZ("Stand");
    file.w_u32(damage.frames);
    for (size_t i = 0; i < tracks; ++i)
    {
        file.w_u8(flRKeyAbsent);
        constexpr CKeyQR turn{0, 0, 0, 32767};
        file.w(&turn, sizeof(turn));
        file.w_fvector3({float(i), 2.f, 3.f});
    }
    file.close_chunk();
    file.close_chunk();

    IReader reader(file.pointer(), file.size());
    auto set = std::make_unique<motions_value>();
    if (!set->load("tests\\cycle.omf", reader, skeleton))
        set.reset();
    return set;
}

constexpr Fvector untold{-1.f, -1.f, -1.f};

// Where the first motion has a track, or `untold`.
Fvector track_place(const motions_value& set, const u16 track)
{
    std::vector<u16> bones(set.m_tracks.size(), ClipSet::nobody);
    bones[track] = 0;
    u8 wanted[ClipSet::key_count]{1};
    BoneKey keys[ClipSet::key_count];
    keys[0].T = untold;
    set.m_clips.sample(0, {}, bones.data(), wanted, keys);
    return keys[0].T;
}
}

TEST(animation, a_file_of_motions_is_the_same_whichever_skeleton_reads_it)
{
    CBoneData root(0), tail(1);
    root.name = "root";
    root.bind_transform.identity();
    tail.name = "tail";
    tail.SetParentID(0);
    tail.bind_transform.translate(0.f, 5.f, 0.f);

    for (const vecBones& skeleton : {vecBones{&root}, vecBones{&root, &tail}})
    {
        const auto set = read_cycle({"root", "tail"}, 2, skeleton);
        CHECK(set);
        if (!set)
            return;
        CHECK(set->m_cycle.contains("stand") && !set->m_fx.contains("stand"));
        CHECK(set->m_clips.size() == 1 && set->m_clips.frames(0) == 7 && set->m_clips.whole(0));
        CHECK(set->m_parts.size() == 1 && set->m_parts[0].name == "torso" && set->m_parts[0].bones.size() == 2);
        CHECK(set->m_tracks.size() == 2 && set->m_tracks[0] == "root" && set->m_tracks[1] == "tail");
        CHECK(track_place(*set, 1).similar({1.f, 2.f, 3.f}, 1e-6f));
        CHECK(set->m_bytes > sizeof(motions_value));
    }

    // The file ends before the last track: the clip does not tell the bone, and the skeleton leaves it as it is bound.
    const auto cut = read_cycle({"root", "tail"}, 1, {&root, &tail});
    CHECK(cut && !cut->m_clips.whole(0) && track_place(*cut, 1).similar(untold, 1e-6f));
}

TEST(animation, a_damaged_file_of_motions_is_told_and_left_out)
{
    CBoneData root(0);
    root.name = "root";
    root.bind_transform.identity();
    CHECK(!read_cycle({"root"}, 1, {&root}, {.version = xrOGF_SMParamsVersion + 1}));
    CHECK(!read_cycle({"root"}, 1, {&root}, {.count = 1 << 20}));

    // The keys of a motion that are not there or make no sense: the motion is there and tells nothing.
    for (const Damage& damage : {Damage{.has_keys = false}, Damage{.frames = 0}, Damage{.frames = 1 << 30}})
    {
        const auto set = read_cycle({"root"}, 1, {&root}, damage);
        CHECK(set && set->m_cycle.contains("stand") && set->m_clips.size() == 1);
        if (set)
            CHECK(set->m_clips.frames(0) == 1 && !set->m_clips.whole(0) && track_place(*set, 0).similar(untold, 1e-6f));
    }

    // The settings end early: what there is is there.
    for (const size_t left : {size_t(1), size_t(8), size_t(20), size_t(60)})
    {
        const auto set = read_cycle({"root"}, 1, {&root}, {.settings = left});
        CHECK(set && set->m_clips.size() == 1, "%zu bytes of the settings", left);
    }
}

TEST(animation, a_use_of_a_set_is_counted_once)
{
    CBoneData root(0);
    root.name = "root";
    root.bind_transform.identity();
    const auto set = read_cycle({"root"}, 1, {&root});
    CHECK(set);
    if (!set)
        return;
    set->m_users = 1;
    {
        shared_motions first(set.get()), second = first;
        CHECK(set->m_users == 2 && first == second);
        shared_motions third = std::move(first);
        CHECK(set->m_users == 2 && !first && third == second);
        second = shared_motions();
        CHECK(set->m_users == 1);
    }
    CHECK(set->m_users == 0);
}

TEST(animation, every_motion_moves_the_bones_of_its_part)
{
    if (!mount())
        return;
    for (const char* name : golden_models)
    {
        Model model(name);
        if (!model)
            continue;
        const CPartition& parts = model->partitions();
        for (u16 part = 0; part < MAX_PARTS; ++part)
            for (const u32 bone : parts.part(part).bones)
                CHECK(bone < model->LL_BoneCount(), "%s", name);
        for (const bool fx : {false, true})
            for (const auto& [motion, id] : model.motions(fx))
            {
                CHECK(model->LL_MotionFrames(id), "%s: %s", name, motion.c_str());
                xr_vector<Fmatrix> places(model->LL_BoneCount());
                model->LL_MotionPose(id, 0.f, places);
                CHECK(std::ranges::all_of(places, [](const Fmatrix& m) { return _valid(m); }),
                    "%s: %s", name, motion.c_str());
            }
    }
}

TEST(animation, poses_of_the_game)
{
    if (!mount())
        return;
    std::ostringstream out;
    for (const char* name : golden_models)
    {
        Model model(name);
        CHECK(model, "%s", name);
        if (!model)
            continue;
        const auto cycles = pick(model.motions(false), 6), effects = pick(model.motions(true), 6);
        for (size_t i = 0; i < cycles.size(); ++i)
        {
            model->Spawn();
            step_frame(1000);
            model->UpdateTracks();
            play_together(*model.instance, cycles[i].second, FALSE);
            for (u32 frame = 1; frame <= 60; ++frame)
            {
                step_frame();
                if (frame == 30)
                    play_together(*model.instance, cycles[(i + 1) % cycles.size()].second, TRUE);
                if (frame == 45 && !effects.empty())
                    model->PlayFX(effects[i % effects.size()].second, 1.f);
                model->UpdateTracks();
                if (frame != 20 && frame != 35 && frame != 52)
                    continue;
                evaluate(*model.instance);
                out << name << ' ' << cycles[i].first << ' ' << frame;
                write_pose(out, *model.instance);
            }
        }
    }
    near_golden("animation_poses.txt", out.str(), 2e-4);
}

namespace
{
// The legs of a creature as the controller of its feet tells them: golden/creature/legs.txt.
struct Walker
{
    std::string model;
    std::string root, pelvis;
    float length{};
    struct Leg
    {
        std::array<std::string, 4> bones; // the thigh, the calf, the foot, the toe
        Fvector tip, heel, side;
    };
    std::vector<Leg> legs;
};

std::vector<Walker> walkers()
{
    std::vector<Walker> all;
    std::ifstream lines(tests::golden_folder() + "/creature/legs.txt");
    for (std::string line; std::getline(lines, line);)
    {
        std::istringstream words(line);
        Walker walker;
        if (!(words >> walker.model >> walker.root >> walker.pelvis >> walker.length))
            continue;
        for (Walker::Leg leg; words >> leg.bones[0] >> leg.bones[1] >> leg.bones[2] >> leg.bones[3];)
        {
            for (Fvector* const point : {&leg.tip, &leg.heel, &leg.side})
                words >> point->x >> point->y >> point->z;
            walker.legs.push_back(leg);
        }
        all.push_back(std::move(walker));
    }
    return all;
}

void tell_legs(Skeleton& model, const Walker& walker)
{
    const auto bone = [&](const std::string& name) { return name == "-" ? u16(BI_NONE) : model.LL_BoneID(name.c_str()); };
    gait::Legs told{.root = bone(walker.root), .pelvis = bone(walker.pelvis), .length = walker.length};
    for (const Walker::Leg& leg : walker.legs)
    {
        told.legs.push_back({.thigh = bone(leg.bones[0]), .calf = bone(leg.bones[1]), .foot = bone(leg.bones[2]),
            .toe = bone(leg.bones[3]), .tip = leg.tip, .heel = leg.heel, .side = leg.side});
    }
    model.LL_TellLegs(std::move(told));
}
} // namespace

// What the feet of the game's walks, runs and turns tell: the kind of each, how fast it goes and turns, how much of the time
// each foot stands.
TEST(animation, gaits_of_the_game)
{
    if (!mount())
        return;
    static constexpr const char* kinds[] = {"unknown", "idle", "turn", "loop", "start", "stop", "pivot", "other"};
    std::ostringstream out;
    out << std::fixed << std::setprecision(2);
    for (const Walker& walker : walkers())
    {
        Model model(walker.model.c_str());
        CHECK(model, "%s", walker.model.c_str());
        if (!model)
            continue;
        tell_legs(*model.instance, walker);
        out << walker.model << '\n';
        for (const auto& [name, id] : model.motions(false))
        {
            const bool goes = name.find("walk") != std::string::npos || name.find("run") != std::string::npos ||
                name.find("turn") != std::string::npos;
            if (!goes || name.find("attack") != std::string::npos || name.size() > 24)
                continue;
            const gait::Gait* gait = model->LL_Gait(id);
            for (u32 tries = 0; !gait && tries < 2000; ++tries, gait = model->LL_Gait(id))
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            CHECK(gait, "%s %s", walker.model.c_str(), name.c_str());
            if (!gait)
                continue;
            out << "  " << name << ' ' << kinds[size_t(gait->kind)] << ' ' << gait->speed() << ' ' << gait->spin << " stands";
            for (const gait::Foot& foot : gait->feet)
            {
                float stands = 0.f;
                for (const gait::Contact& contact : foot.stands)
                    stands += contact.ends - contact.begins;
                out << ' ' << (gait->seconds > 0.f ? stands / gait->seconds : 1.f);
            }
            out << '\n';
        }
    }
    near_golden("creature/gaits.txt", out.str(), 0.02);
}

// The lengths of the game's motions and the frame each of them ends on.
TEST(animation, timing_of_the_game)
{
    if (!mount())
        return;
    std::ostringstream out;
    for (const char* name : golden_models)
    {
        Model model(name);
        if (!model)
            continue;
        const auto cycles = model.motions(false);
        double length = 0.;
        size_t still = 0; // a motion of speed zero has no end
        for (const auto& [motion, id] : cycles)
        {
            if (const float seconds = model->get_animation_length(id); std::isfinite(seconds))
                length += seconds;
            else
                ++still;
        }
        char text[128];
        snprintf(text, sizeof(text), " cycles %zu seconds %.3f still %zu effects %zu\n", cycles.size(), length, still,
            model.motions(true).size());
        out << name << text;
        for (const auto& [motion, id] : pick(cycles, 40))
        {
            model->Spawn();
            step_frame(1000);
            model->UpdateTracks();
            u32 ended = 0;
            model->PlayCycle(id, TRUE, [](CBlend* blend) { ++*static_cast<u32*>(blend->CallbackParam); }, &ended);
            u32 end_frame = 0;
            for (u32 frame = 1; frame <= 400 && !end_frame; ++frame)
            {
                step_frame();
                model->UpdateTracks();
                if (ended)
                    end_frame = frame;
            }
            BlendRef blend;
            for (u32 part = 0; part < MAX_PARTS && !blend; ++part)
                blend = model->LL_PartBlend(part, 0);
            snprintf(text, sizeof(text), " length %.4f ends %u calls %u time %.4f amount %.4f\n",
                model->get_animation_length(id), end_frame, ended, blend ? blend->timeCurrent : 0.f,
                blend ? blend->blendAmount : 0.f);
            out << motion << text;
        }
    }
    near_golden("animation_timing.txt", out.str(), 2e-4);
}

// Nothing a body stretches out is culled or missed: its bounds hold the box of every joint in every pose.
TEST(animation, bounds_follow_every_pose)
{
    if (!mount())
        return;
    for (const char* name : golden_models)
    {
        Model model(name);
        if (!model)
            continue;
        for (const auto& [motion, id] : pick(model.motions(false), 6))
        {
            model->PlayCycle(id, FALSE);
            for (u32 frame = 1; frame <= 40; ++frame)
            {
                step_frame();
                model->CalculateBones();
                if (frame % 10)
                    continue;
                Fbox bounds = model->GetBox();
                bounds.grow(1e-3f);
                CHECK(model->getVisData().box.contains(model->GetBox()), "%s %s", name, motion.c_str());
                for (u16 bone = 0; bone < model->LL_BoneCount(); ++bone)
                {
                    const Fobb& joint = model->LL_GetBox(bone);
                    Fmatrix place, posed;
                    joint.xform_get(place);
                    posed.mul_43(model->LL_GetTransform(bone), place);
                    for (u32 corner = 0; corner < 8; ++corner)
                    {
                        const Fvector& half = joint.m_halfsize;
                        Fvector point{corner & 1 ? half.x : -half.x, corner & 2 ? half.y : -half.y, corner & 4 ? half.z : -half.z};
                        posed.transform_tiny(point);
                        CHECK(bounds.contains(point), "%s %s frame %u joint %u", name, motion.c_str(), frame, bone);
                    }
                }
            }
        }
    }
}

// What was asked for in one reading, and only that, is made before the next one begins.
TEST(animation, a_drawn_skeleton_is_posed_ahead)
{
    struct Counted final : poses::Posed
    {
        poses::Phase& phase;
        Counted* takes_away{};
        int advanced{}, made{}, bound{}, settled{};

        explicit Counted(poses::Phase& owner) : phase(owner) {}
        void pose_advance() override
        {
            ++advanced;
            if (takes_away)
                phase.forget(*takes_away);
        }
        void pose_make() override { ++made; }
        void pose_bound() override { ++bound; }
        void pose_settle() override { ++settled; }
    };

    poses::Phase phase;
    Counted drawn(phase), gone(phase), idle(phase), taken(phase);
    drawn.takes_away = &taken;

    CHECK(!phase.reading());
    phase.publish();
    const u32 first = phase.reading();
    CHECK(first);
    phase.ask(drawn);
    phase.ask(drawn);
    phase.ask(gone);
    phase.ask(taken);
    phase.settle_later(drawn);
    phase.settle_later(gone);
    phase.forget(gone);
    CHECK(!drawn.made && !drawn.settled);
    phase.release();
    CHECK(!phase.reading());
    CHECK(drawn.settled == 1 && !gone.settled);

    phase.publish();
    CHECK(phase.reading() && phase.reading() != first);
    CHECK(drawn.advanced == 1 && drawn.made == 1 && drawn.bound == 1);
    CHECK(!gone.advanced && !gone.made && !idle.made);
    CHECK(!taken.advanced && !taken.made, "the end of a motion took this one away");
    phase.release();

    phase.publish();
    CHECK(drawn.made == 1 && drawn.settled == 1, "nobody drew it at the reading before");
    phase.release();
}

// However many ask, a skeleton is posed once while poses are read, and nothing moves it until that ends.
TEST(animation, a_pose_stands_still_while_it_is_read)
{
    if (!mount())
        return;
    Model model("monsters\\dog\\dog");
    CHECK(model);
    if (!model)
        return;
    poses::Phase& phase = poses::phase();
    const auto cycles = pick(model.motions(false), 6);
    const auto pose = [&] {
        std::ostringstream out;
        write_pose(out, *model.instance);
        return out.str();
    };

    static std::atomic<int> made;
    made = 0;
    model->Callback([](IKinematics*) { ++made; }, nullptr);
    step_frame();
    model->PlayCycle(cycles.back().second, FALSE);
    phase.publish();
    TaskScheduler->ForEachIndex("poses", 64, [&](size_t) { model->CalculateBones(TRUE); });
    CHECK(made == 1, "%d", made.load());
    const std::string read = pose();
    const u16 last = model->LL_BoneCount() - 1;
    model->LL_SetBoneVisible(last, FALSE, FALSE);
    model->PlayCycle(cycles.front().second, FALSE);
    model->CalculateBones_Invalidate();
    model->CalculateBones(TRUE);
    CHECK(made == 1 && pose() == read);
    phase.release();

    step_frame();
    phase.publish();
    CHECK(made == 2, "the jobs of the reading pose what was drawn, %d", made.load());
    CHECK(pose() != read);
    CHECK_NEAR(model->LL_GetTransform(last).i.magnitude(), 0.f, 0.f);
    phase.release();

    step_frame();
    phase.publish();
    CHECK(made == 2, "nobody drew it and nobody asked for it, %d", made.load());
    phase.release();

    step_frame();
    model->AskPose();
    CHECK(made == 2, "asking poses nothing at once, %d", made.load());
    phase.publish();
    CHECK(made == 3, "the jobs pose what was asked for ahead, %d", made.load());
    phase.release();
}

// The game hears of the end of a motion on its own thread, at once or when nobody reads poses any more.
TEST(animation, the_end_of_a_motion_is_told_once)
{
    if (!mount())
        return;
    Model model("dynamics\\weapons\\wpn_ak74\\wpn_ak74_hud");
    CHECK(model);
    if (!model)
        return;
    poses::Phase& phase = poses::phase();
    // The shortest motion that does end.
    MotionID chosen;
    float shortest = 5.f;
    for (const auto& [motion, id] : model.motions(false))
    {
        const float length = model->get_animation_length(id);
        if (std::isfinite(length) && length > 0.1f && length < shortest && model->LL_GetMotionDef(id)->StopAtEnd())
        {
            chosen = id;
            shortest = length;
        }
    }
    CHECK(chosen.valid());
    if (!chosen.valid())
        return;

    const u32 parts = [&] {
        u32 told = 0;
        model->PlayCycle(chosen, FALSE, [](CBlend* blend) { ++*static_cast<u32*>(blend->CallbackParam); }, &told);
        for (u32 frame = 0; frame < 400; ++frame)
        {
            step_frame();
            model->UpdateTracks();
        }
        return told;
    }();
    CHECK(parts > 0);

    for (const bool ahead : {false, true})
    {
        u32 told = 0, in_publish = 0, in_reading = 0, after = 0;
        model->PlayCycle(chosen, FALSE, [](CBlend* blend) { ++*static_cast<u32*>(blend->CallbackParam); }, &told);
        for (u32 frame = 0; frame < 400; ++frame)
        {
            step_frame();
            const u32 before = told;
            phase.publish();
            in_publish += told - before;
            const u32 published = told;
            model->CalculateBones(ahead);
            in_reading += told - published;
            phase.release();
            after += told - published;
        }
        CHECK(told == parts, "%u of %u", told, parts);
        CHECK(!in_reading);
        CHECK(ahead ? in_publish == parts : after == parts, "in time %u, after %u", in_publish, after);
    }
}

namespace
{
std::vector<Fmatrix> places(Skeleton& model)
{
    model.CalculateBones_Invalidate();
    model.CalculateBones(TRUE);
    std::vector<Fmatrix> all(model.LL_BoneCount());
    for (u16 bone = 0; bone < model.LL_BoneCount(); ++bone)
        all[bone] = model.LL_GetTransform(bone);
    return all;
}

float apart(const Fmatrix& a, const Fmatrix& b)
{
    float most = 0.f;
    for (const auto axis : {&Fmatrix::i, &Fmatrix::j, &Fmatrix::k, &Fmatrix::c})
        most = std::max(most, (a.*axis).distance_to(b.*axis));
    return most;
}

// Where every bone stands when one of them is put elsewhere and carries what hangs on it.
std::vector<Fmatrix> carried(Skeleton& model, std::vector<Fmatrix> all, u16 moved, const Fmatrix& place)
{
    const Fmatrix by = Fmatrix().mul_43(place, Fmatrix().invert(all[moved]));
    const std::function<void(const IBoneData&)> carry = [&](const IBoneData& bone) {
        all[bone.GetSelfID()].mulA_43(by);
        for (u16 child = 0; child < bone.GetNumChildren(); ++child)
            carry(bone.GetChild(child));
    };
    carry(model.GetBoneData(moved));
    return all;
}

void check_places(const std::vector<Fmatrix>& is, const std::vector<Fmatrix>& must, const char* what)
{
    for (size_t bone = 0; bone < is.size(); ++bone)
        CHECK(apart(is[bone], must[bone]) < 1e-4f, "%s: joint %zu is %g away", what, bone, apart(is[bone], must[bone]));
}

// A person in the middle of a motion.
struct Posed
{
    Model model{"actors\\stalker_neutral\\stalker_neutral_1"};
    u16 spine{}, head{};
    std::vector<Fmatrix> bare;

    Posed()
    {
        if (!model)
            return;
        model->PlayCycle(pick(model.motions(false), 5)[2].second, FALSE);
        for (int frame = 0; frame < 20; ++frame)
        {
            step_frame();
            model->UpdateTracks();
        }
        spine = model->LL_BoneID("bip01_spine1");
        head = model->LL_BoneID("bip01_head");
        bare = places(*model.instance);
    }
    explicit operator bool() const { return model && spine != BI_NONE && head != BI_NONE; }
};
} // namespace

// What the game declares over the motions turns a bone where it stands and carries the bones below.
TEST(animation, layers_stand_over_the_motions)
{
    if (!mount())
        return;
    Posed posed;
    CHECK(posed);
    if (!posed)
        return;
    Skeleton& model = *posed.model.instance;
    const u16 spine = posed.spine;
    const Fmatrix turn = Fmatrix().setHPB(0.4f, -0.3f, 0.2f);
    const Fmatrix lean = Fmatrix().setHPB(-0.1f, 0.5f, 0.3f);
    const Fmatrix stands = posed.bare[spine];
    const auto at = [](const Fmatrix& place, const Fvector& position) {
        Fmatrix moved = place;
        moved.c = position;
        return moved;
    };

    poses::LayerId about_bone = model.AddLayer({.bone = spine, .kind = poses::LayerKind::BoneTurn, .value = turn});
    CHECK(about_bone);
    const Fmatrix turned = at(Fmatrix().mul_43(stands, turn), stands.c);
    check_places(places(model), carried(model, posed.bare, spine, turned), "about the bone's axes");

    // The turn about the model's axes comes first, whatever was declared before.
    poses::LayerId about_model = model.AddLayer({.bone = spine, .kind = poses::LayerKind::ModelTurn, .value = lean});
    const Fmatrix both = at(Fmatrix().mul_43(Fmatrix().mul_43(lean, stands), turn), stands.c);
    check_places(places(model), carried(model, posed.bare, spine, both), "about both");

    model.SetLayer(about_model, Fidentity);
    check_places(places(model), carried(model, posed.bare, spine, turned), "a renewed value");
    model.RemoveLayer(about_model);
    CHECK(!about_model);

    Fmatrix put = lean;
    put.c.set(0.3f, 1.4f, -0.2f);
    poses::LayerId place = model.AddLayer({.bone = posed.head, .kind = poses::LayerKind::ModelPlace, .value = put});
    CHECK(apart(places(model)[posed.head], put) < 1e-4f);
    model.RemoveLayer(place);
    place = model.AddLayer({.bone = posed.head, .kind = poses::LayerKind::ParentPlace, .value = put});
    const u16 neck = model.GetBoneData(posed.head).GetParentID();
    const auto with_head = places(model);
    CHECK(apart(with_head[posed.head], Fmatrix().mul_43(with_head[neck], put)) < 1e-4f);

    // A question about the motions alone sees no layer, and the layers it brings are seen by nobody else.
    Fmatrix asked;
    model.Bone_GetAnimPos(asked, spine, u8(-1), true);
    CHECK(apart(asked, stands) < 1e-4f);
    const poses::Layer over[] = {{.bone = spine, .kind = poses::LayerKind::BoneTurn, .value = lean}};
    model.Bone_GetAnimPos(asked, spine, u8(-1), true, over);
    CHECK(apart(asked, at(Fmatrix().mul_43(stands, lean), stands.c)) < 1e-4f);
    model.Bone_GetAnimPos(asked, spine, u8(-1), false);
    CHECK(apart(asked, turned) < 1e-4f);

    CHECK(!model.AddLayer({.bone = model.LL_BoneCount()}) && !model.AddLayer({.bone = BI_NONE}));
    model.RemoveLayer(about_bone);
    model.ClearLayers();
    check_places(places(model), posed.bare, "nothing declared");
}

// A question about the pose to come is answered as the pose comes, and changes nothing of the one there is.
TEST(animation, a_pose_is_known_ahead)
{
    if (!mount())
        return;
    Posed posed;
    CHECK(posed);
    if (!posed)
        return;
    Skeleton& model = *posed.model.instance;
    // In the middle of the way from one motion to another.
    model.PlayCycle(pick(posed.model.motions(false), 5)[3].second, TRUE);
    step_frame();
    model.UpdateTracks();
    const std::vector<Fmatrix> now = places(model);
    std::vector<Fmatrix> ahead(4);
    const u16 bones[] = {model.LL_GetBoneRoot(), posed.spine, posed.head, model.LL_BoneID("bip01_l_foot")};
    constexpr int frames = 12;
    const float seconds = float(frames) * Device.fTimeDelta;
    for (int i = 0; i < 4; ++i)
        model.Bone_GetAnimPos(ahead[i], bones[i], u8(-1), false, {}, seconds);
    check_places(places(model), now, "a question");
    for (int frame = 0; frame < frames; ++frame)
    {
        step_frame();
        model.UpdateTracks();
    }
    const std::vector<Fmatrix> then = places(model);
    for (int i = 0; i < 4; ++i)
        CHECK(apart(ahead[i], then[bones[i]]) < 1e-3f, "joint %u is %g away in %g s", bones[i], apart(ahead[i], then[bones[i]]), seconds);
}

// The body of a bone takes it from the motions by a share, and first hears where they have it.
TEST(animation, a_body_moves_its_bone)
{
    if (!mount())
        return;
    Posed posed;
    CHECK(posed);
    if (!posed)
        return;
    struct Body final : IBoneBody
    {
        Fmatrix told{Fidentity}, stands{Fidentity};
        void pose_bone(Fmatrix& place) override
        {
            told = place;
            place = stands;
        }
    } body;
    Skeleton& model = *posed.model.instance;
    CBoneInstance& head = model.LL_GetBoneInstance(posed.head);
    body.stands = posed.bare[posed.head];
    body.stands.c.y -= 1.f;

    head.link_body(&body, BodyLink::Settling);
    CHECK(head.body_moves_it() && !head.body_hides_motions());
    CHECK(apart(places(model)[posed.head], body.stands) < 1e-4f);
    CHECK(apart(body.told, posed.bare[posed.head]) < 1e-4f);
    CHECK(head.body_link() == BodyLink::Driving && head.body_hides_motions());

    head.link_body(&body, BodyLink::Carried);
    CHECK(head.body() == &body && !head.body_moves_it());
    check_places(places(model), posed.bare, "the bone carries the body");

    // A pose that is held stands still, but for what a body moves.
    head.link_body(&body, BodyLink::Driving);
    model.HoldPose(true);
    for (int frame = 0; frame < 5; ++frame)
        step_frame();
    const auto held = places(model);
    CHECK(apart(held[posed.spine], posed.bare[posed.spine]) < 1e-6f);
    CHECK(apart(held[posed.head], body.stands) < 1e-4f);
    model.HoldPose(false);
    head.unlink_body();
    CHECK(apart(places(model)[posed.spine], posed.bare[posed.spine]) > 1e-4f, "the motions go on");
}

// A bone holds sixteen motions, and one that comes after them takes the place of the weakest.
TEST(animation, a_bone_lets_the_weakest_motion_go)
{
    if (!mount())
        return;
    Posed posed;
    CHECK(posed);
    if (!posed)
        return;
    Skeleton& model = *posed.model.instance;
    const u16 root = model.LL_GetBoneRoot();
    const auto cycles = pick(posed.model.motions(false), 24);
    std::vector<BlendRef> playing;
    u16 part = 0;
    while (part < MAX_PARTS && std::ranges::find(model.partitions().part(part).bones, u32(root)) == model.partitions().part(part).bones.end())
        ++part;
    CHECK(part < MAX_PARTS);
    for (u32 i = 0; i < MAX_BLENDED + 4; ++i)
    {
        const BlendRef blend = model.LL_PlayCycle(part, cycles[i].second, TRUE, nullptr, nullptr, 1);
        CHECK(blend);
        if (!blend)
            return;
        blend->blendAmount = 0.1f + 0.01f * float(i);
        playing.push_back(blend);
    }
    const std::vector<Fmatrix> all = places(model);
    const auto shown = [&](CBlend& motion) {
        const float amount = std::exchange(motion.blendAmount, 0.f);
        const std::vector<Fmatrix> without = places(model);
        motion.blendAmount = amount;
        for (size_t bone = 0; bone < all.size(); ++bone)
            if (apart(all[bone], without[bone]) > 1e-6f)
                return true;
        return false;
    };
    const size_t let_go = 4 + model.LL_PartBlendsCount(part) - playing.size();
    for (u32 i = 0; i < playing.size(); ++i)
        CHECK(shown(*playing[i]) == (i >= let_go), "motion %u", i);
    // Once they are gone the pose is the one there was.
    model.LL_CloseCycle(part, 1 << 1);
    check_places(places(model), posed.bare, "nothing over the cycle");
}

// An effect moves its bone and what hangs on it until it is over.
TEST(animation, an_effect_moves_what_hangs_on_its_bone)
{
    if (!mount())
        return;
    Posed posed;
    CHECK(posed);
    if (!posed)
        return;
    Skeleton& model = *posed.model.instance;
    const auto effects = posed.model.motions(true);
    CHECK(!effects.empty());
    if (effects.empty())
        return;
    const BlendRef effect = model.LL_PlayFX(posed.spine, effects.begin()->second, 100.f, 100.f, 1.f, 1.f);
    CHECK(effect);
    if (!effect)
        return;
    // One step brings it to its whole, the next takes it away; the cycle under it stands.
    for (u32 part = 0; part < MAX_PARTS; ++part)
        if (const BlendRef cycle = model.LL_PartBlend(part, 0))
            cycle->playing = false;
    model.LL_AdvanceTracks(1.f);
    CHECK(effect);
    effect->timeCurrent = effect->timeTotal * 0.5f;
    const std::vector<Fmatrix> moved = places(model);
    const u16 root = model.LL_GetBoneRoot();
    CHECK(apart(moved[root], posed.bare[root]) < 1e-6f);
    CHECK(apart(moved[posed.spine], posed.bare[posed.spine]) > 1e-4f && apart(moved[posed.head], posed.bare[posed.head]) > 1e-4f);
    model.LL_AdvanceTracks(1.f);
    CHECK(!effect);
    check_places(places(model), posed.bare, "the effect is over");
}

// A motion ends by fading away, by a cut, by being closed and with its skeleton, and everyone who holds it sees it.
TEST(animation, who_holds_a_motion_sees_its_end)
{
    if (!mount())
        return;
    Posed posed;
    CHECK(posed);
    if (!posed)
        return;
    Skeleton& model = *posed.model.instance;
    struct Told : IBlendDestroyCallback
    {
        std::vector<BlendRef> gone;
        void BlendDestroy(const BlendRef& motion) override
        {
            CHECK(!motion);
            gone.push_back(motion);
        }
    } told;
    const auto cycles = pick(posed.model.motions(false), 5);
    const auto play = [&](const size_t which, const BOOL mix) {
        return model.LL_PlayCycle(0, cycles[which].second, mix, 2.f, 2.f, 1.f, FALSE, nullptr, nullptr);
    };

    const BlendRef first = play(4, FALSE);
    model.SetBlendDestroyCallback(&told);
    const BlendRef second = play(0, TRUE);
    CHECK(first && second && first != second && told.gone.empty());
    model.LL_AdvanceTracks(0.4f);
    CHECK(first && told.gone.empty());
    model.LL_AdvanceTracks(0.2f);
    CHECK(!first && second && told.gone == std::vector{first});
    const BlendRef third = play(1, FALSE);
    CHECK(!second && third && told.gone == (std::vector{first, second}));
    model.LL_CloseCycle(0, 1 << 0);
    CHECK(!third && told.gone == (std::vector{first, second, third}));

    // Whoever hears of an end may play the next motion at once, and that one goes on.
    struct Next
    {
        Skeleton& model;
        MotionID id;
        u32 calls{};
        BlendRef plays{};
    } next{model, cycles[3].second};
    const BlendRef once = model.LL_PlayCycle(0, cycles[2].second, FALSE, 0.f, 0.f, 1.f, TRUE, [](CBlend* over) {
        Next& next = *static_cast<Next*>(over->CallbackParam);
        ++next.calls;
        next.plays = next.model.LL_PlayCycle(0, next.id, FALSE, 0.f, 0.f, 1.f, FALSE, nullptr, nullptr);
    }, &next);
    CHECK(once && !next.calls);
    model.LL_AdvanceTracks(once->timeTotal);
    CHECK(next.calls == 1 && !once && next.plays && next.plays->timeCurrent == 0.f && told.gone.back() == once);
    model.LL_AdvanceTracks(0.1f);
    CHECK(next.calls == 1 && next.plays && next.plays->timeCurrent > 0.f);

    // There is no number of motions a skeleton stops at.
    std::vector<BlendRef> many;
    for (int i = 0; i < 300; ++i)
        many.push_back(model.LL_PlayCycle(0, cycles[4].second, TRUE, nullptr, nullptr, 1));
    CHECK(std::ranges::all_of(many, [](const BlendRef& motion) { return bool(motion); }));
    model.LL_CloseCycle(0, 1 << 1);
    CHECK(std::ranges::none_of(many, [](const BlendRef& motion) { return bool(motion); }) && next.plays);
    model.SetBlendDestroyCallback(nullptr);

    model.Depart();
    CHECK(!next.plays && !model.LL_PartBlendsCount(0));
    model.Spawn();
}

// A skeleton in which nothing moves is not posed again as time goes by, and whatever is changed in it is seen at once.
TEST(animation, a_pose_nothing_changed_in_stands)
{
    if (!mount())
        return;
    Model weapon("dynamics\\weapons\\wpn_ak74\\wpn_ak74_hud");
    CHECK(weapon);
    if (!weapon)
        return;
    Skeleton& model = *weapon.instance;
    const u16 root = model.LL_GetBoneRoot(), last = u16(model.LL_BoneCount() - 1);
    const auto cycles = weapon.motions(false);
    const auto still = std::ranges::find_if(cycles, [&](const auto& cycle) { return model.LL_MotionFrames(cycle.second) == 1; });
    const auto moving = std::ranges::find_if(cycles, [&](const auto& cycle) { return model.LL_MotionFrames(cycle.second) > 20; });
    CHECK(moving != cycles.end() && last != root);
    if (moving == cycles.end() || last == root)
        return;

    // Whether the pose of the next frame is made anew: a mark on a bone does not outlive that.
    const auto made = [&](const auto& change) {
        model.CalculateBones(TRUE);
        const Fmatrix place = model.LL_GetTransform(last);
        model.LL_GetTransform(last).c.x += 100.f;
        step_frame();
        change();
        model.CalculateBones(TRUE);
        const bool marked = model.LL_GetTransform(last).c.x > place.c.x + 50.f;
        if (marked)
            model.LL_GetTransform(last) = place;
        return !marked;
    };
    const auto nothing = [] {};

    model.CalculateBones(TRUE);
    CHECK(!made(nothing), "a model without a motion");
    poses::LayerId layer{};
    CHECK(made([&] { layer = model.AddLayer({.bone = root, .kind = poses::LayerKind::ModelTurn, .value = Fmatrix().rotateY(0.3f)}); }));
    CHECK(!made(nothing), "a layer that stays as it is");
    CHECK(!made([&] { model.SetLayer(layer, Fmatrix().rotateY(0.3f)); }), "a layer given the value it has");
    CHECK(made([&] { model.SetLayer(layer, Fmatrix().rotateY(0.4f)); }));
    CHECK(made([&] { model.RemoveLayer(layer); }));
    CHECK(made([&] { model.LL_SetBoneVisible(root, TRUE, FALSE); }));
    CHECK(!made(nothing));
    CHECK(made([&] { model.CalculateBones_Invalidate(); }), "what the skeleton is asked to make again");
    CHECK(made([&] {
        model.PlaceBones();
        model.LL_GetTransform(last).c.x += 100.f;
    }), "bones that were put past the pose");
    CHECK(!made(nothing));

    model.PlayCycle(moving->second, FALSE);
    CHECK(made(nothing) && made(nothing), "a motion that goes on");
    for (u16 part = 0; part < MAX_PARTS; ++part)
    {
        if (const BlendRef motion = model.LL_PartBlend(part, 0))
            motion->playing = false;
    }
    CHECK(!made(nothing), "a motion that waits");
    if (still != cycles.end())
    {
        model.PlayCycle(still->second, FALSE);
        CHECK(made(nothing) && !made(nothing), "%s has one frame", still->first.c_str());
    }

    // With a callback, or after a skeleton it follows, nobody can tell.
    static int calls;
    calls = 0;
    model.Callback([](IKinematics*) { ++calls; }, nullptr);
    CHECK(made(nothing) && made(nothing) && calls > 1);
    model.Callback(nullptr, nullptr);
}

// The first moment of a motion nothing hides is in the pose of the frame it began in, though that was made already.
TEST(animation, a_cut_is_seen_at_once)
{
    if (!mount())
        return;
    Posed posed;
    CHECK(posed);
    if (!posed)
        return;
    Skeleton& model = *posed.model.instance;
    const auto shown = [&] {
        model.CalculateBones(TRUE);
        std::vector<Fmatrix> all;
        for (u16 bone = 0; bone < model.LL_BoneCount(); ++bone)
            all.push_back(model.LL_GetTransform(bone));
        return all;
    };
    const std::vector<Fmatrix> before = shown();
    model.PlayCycle(pick(posed.model.motions(false), 5)[4].second, TRUE);
    check_places(shown(), before, "a motion that comes in over another one");
    model.PlayCycle(pick(posed.model.motions(false), 5)[0].second, FALSE);
    const std::vector<Fmatrix> after = shown();
    check_places(after, places(model), "a cut");
    float moved = 0.f;
    for (size_t bone = 0; bone < after.size(); ++bone)
        moved = std::max(moved, apart(after[bone], before[bone]));
    CHECK(moved > 1e-3f);
}

// A cycle takes a person over from what is shown, whatever that is, and the pose does not jump. Once it is in, it alone is
// seen.
TEST(animation, a_cycle_comes_in_over_what_is_shown)
{
    if (!mount())
        return;
    Posed posed;
    CHECK(posed);
    if (!posed)
        return;
    Skeleton& model = *posed.model.instance;
    const auto cycles = pick(posed.model.motions(false), 12);
    const auto play = [&](const size_t which, const BOOL mix) {
        model.LL_PlayCycle(BI_NONE, cycles[which % cycles.size()].second, mix, 4.f, 4.f, 1.f, FALSE, nullptr, nullptr);
    };
    const auto step = [&](const int frames) {
        for (int frame = 0; frame < frames; ++frame)
        {
            step_frame();
            model.UpdateTracks();
        }
    };
    const auto fastest = [](const std::vector<Fmatrix>& from, const std::vector<Fmatrix>& to) {
        float most = 0.f;
        for (size_t bone = 0; bone < from.size(); ++bone)
            most = std::max(most, apart(from[bone], to[bone]));
        return most;
    };
    for (size_t i = 0; i < cycles.size(); ++i)
    {
        play(i, FALSE);
        step(30);
        const std::vector<Fmatrix> before = places(model);
        step(1);
        const std::vector<Fmatrix> shown = places(model);
        play(i + 1, TRUE);
        check_places(places(model), shown, "the moment another cycle begins");
        step(1);
        const float goes = fastest(shown, places(model)), went = fastest(before, shown);
        CHECK(goes < 2.f * went + 0.08f, "%s: a joint goes %g in a frame after %g", cycles[i].first.c_str(), goes, went);

        // Again and again before any of them is in.
        for (size_t next = 0; next < 20; ++next)
        {
            step(1 + int(next % 5));
            const std::vector<Fmatrix> then = places(model);
            play(i + 2 + next, TRUE);
            check_places(places(model), then, "the moment a cycle is interrupted");
        }
        play(i + 1, TRUE);
        step(40);
        CHECK(model.LL_PartBlendsCount(0) == 1);
        const std::vector<Fmatrix> after = places(model);
        const float at = model.LL_PartBlend(0, 0)->timeCurrent;
        play(i + 1, FALSE);
        for (u16 part = 0; part < MAX_PARTS; ++part)
        {
            if (const BlendRef motion = model.LL_PartBlend(part, 0))
                motion->timeCurrent = at;
        }
        check_places(after, places(model), "a cycle that is in");
    }
}

// What a motion is at a moment of its own time is asked of the motion, and whatever plays stays as it is.
TEST(animation, a_motion_is_read_at_any_time)
{
    if (!mount())
        return;
    Posed posed;
    CHECK(posed);
    if (!posed)
        return;
    Skeleton& model = *posed.model.instance;
    const u16 root = model.LL_GetBoneRoot();
    for (const auto& [name, id] : pick(posed.model.motions(false), 6))
    {
        const float length = float(model.LL_MotionFrames(id)) * SAMPLE_SPF;
        for (const float at : {0.f, 0.4f, 0.97f})
        {
            Fmatrix place;
            xr_vector<Fmatrix> pose(model.LL_BoneCount()), part(model.LL_BoneCount());
            model.LL_MotionPlace(id, length * at, root, place);
            model.LL_MotionPose(id, length * at, pose);
            CHECK(apart(place, pose[root]) < 1e-5f, "%s at %g", name.c_str(), at);
            // The parts it does not play on stand as the model is bound, each about its parent.
            model.LL_MotionPose(id, length * at, part, 0);
            const auto& moved = model.partitions().part(0).bones;
            for (u16 bone = 0; bone < model.LL_BoneCount(); ++bone)
            {
                const u16 parent = model.GetBoneData(bone).GetParentID();
                const auto about_parent = [&](const xr_vector<Fmatrix>& all) {
                    return parent == BI_NONE ? all[bone] : Fmatrix().mul_43(Fmatrix().invert(all[parent]), all[bone]);
                };
                const bool plays = std::ranges::find(moved, u32(bone)) != moved.end();
                const Fmatrix must = plays ? about_parent(pose) : model.LL_GetData(bone).bind_transform;
                CHECK(apart(about_parent(part), must) < 1e-3f, "%s joint %u", name.c_str(), bone);
            }
        }
    }
    check_places(places(model), posed.bare, "questions");
}

// Who holds the motions of a skeleton is their clock: it sees where they bring the body before they go there.
TEST(animation, held_motions_go_as_they_are_told)
{
    if (!mount())
        return;
    Posed posed;
    CHECK(posed);
    if (!posed)
        return;
    Skeleton& model = *posed.model.instance;
    model.PlayCycle(pick(posed.model.motions(false), 5)[3].second, TRUE);
    model.LL_HoldTracks(true);
    const std::vector<Fmatrix> now = places(model);
    for (int frame = 0; frame < 4; ++frame)
        step_frame();
    check_places(places(model), now, "held motions");

    constexpr float seconds = 0.21f;
    model.PlaceBones(seconds);
    std::vector<Fmatrix> ahead;
    for (u16 bone = 0; bone < model.LL_BoneCount(); ++bone)
        ahead.push_back(model.LL_GetTransform(bone));
    check_places(places(model), now, "a look ahead");
    model.LL_AdvanceTracks(seconds);
    const std::vector<Fmatrix> then = places(model);
    check_places(then, ahead, "the way that was looked at");

    // Let go, they come to the moment of the frame from where they were brought.
    model.LL_HoldTracks(false);
    check_places(places(model), then, "the same moment");
    step_frame();
    float moved = 0.f;
    const std::vector<Fmatrix> next = places(model);
    for (size_t bone = 0; bone < next.size(); ++bone)
        moved = _max(moved, apart(next[bone], then[bone]));
    CHECK(moved > 1e-5f);
}

// A skeleton stands as another one does wherever a bone of theirs has the same name.
TEST(animation, a_skeleton_follows_another_by_names)
{
    if (!mount())
        return;
    Posed posed;
    Model shadow("actors\\stalker_neutral\\stalker_neutral_1");
    CHECK(posed && shadow);
    if (!posed || !shadow)
        return;
    shadow->FollowPose(posed.model.instance.get());
    check_places(places(*shadow.instance), posed.bare, "the source's pose");
    shadow->FollowPose(nullptr);
}

namespace
{
constexpr const char* player_hands = "dynamics\\weapons\\wpn_hand\\wpn_hand_loner_novice";

// The hands of the first-person view and, for each of the two, a model that plays its motions whole.
struct BothHands
{
    Model model, left_motions, whole[2];
    hud_hands hands;

    explicit BothHands(const char* named)
        : model(player_hands, named), left_motions(player_hands, named),
          whole{{player_hands, named}, {player_hands, named}}
    {
        if (!*this)
            return;
        hands.take(player_hands, model.instance.get(), left_motions.instance.get());
        for (Model& one : whole)
            one->LL_KeepAuthoredBlends();
    }
    explicit operator bool() const { return model && left_motions && whole[0] && whole[1]; }

    std::vector<std::pair<std::string, MotionID>> cycles(size_t count) const
    {
        auto all = model.motions(false);
        std::erase_if(all, [&](const auto& cycle) {
            return model->LL_MotionFrames(cycle.second) < 20 || model->LL_GetMotionDef(cycle.second)->StopAtEnd();
        });
        return pick(all, count);
    }
    void play(u8 hand, const MotionID& motion, bool mix)
    {
        hands.play(hand, motion, mix, 1.f, 0.f);
        for (const u8 one : {hud_hands::right, hud_hands::left})
        {
            for (u16 part = 0; (hand == one || hand == hud_hands::both) && part < whole[one]->partitions().count(); ++part)
                play_hud_cycle("whole", *whole[one].instance, part, motion, mix, 1.f);
        }
    }
    void go(int frames)
    {
        for (int frame = 0; frame < frames; ++frame)
        {
            step_frame();
            hands.advance();
            for (Model& one : whole)
                one->UpdateTracks();
        }
    }
    bool of_left_arm(u16 bone) const
    {
        const u16 shoulder = model->LL_BoneID("l_clavicle");
        while (bone != BI_NONE && bone != shoulder)
            bone = model->GetBoneData(bone).GetParentID();
        return bone == shoulder;
    }
    // Every bone stands where the model that plays its hand's motions has it, in the space of that hand.
    void check(const Fmatrix& right, const Fmatrix& left, const char* what)
    {
        hands.stand(right, left);
        hands.pose();
        const std::vector<Fmatrix> must[2]{places(*whole[0].instance), places(*whole[1].instance)};
        for (u16 bone = 0; bone < model->LL_BoneCount(); ++bone)
        {
            const u8 hand = of_left_arm(bone) ? hud_hands::left : hud_hands::right;
            const Fmatrix is = Fmatrix().mul_43(right, model->LL_GetTransform(bone));
            const float off = apart(is, Fmatrix().mul_43(hands.place(hand), must[hand][bone]));
            CHECK(off < 3e-4f, "%s: joint %u is %g away", what, u32(bone), off);
        }
        const u16 grip = model->LL_BoneID("lead_gun");
        for (const u8 hand : {hud_hands::right, hud_hands::left})
        {
            const Fmatrix place = Fmatrix().mul_43(hands.place(hand), must[hand][grip]);
            CHECK(apart(hands.bone_place(hand, grip), place) < 3e-4f, "%s: the grip of hand %u", what, u32(hand));
        }
    }
};

Fmatrix stands(float heading, float pitch, const Fvector& at, bool mirrored = false)
{
    Fmatrix place;
    place.setHPB(heading, pitch, 0.1f);
    if (mirrored)
        place.i.invert();
    place.translate_over(at);
    return place;
}
} // namespace

// Which files of motions the game adds to a model of hands: those for all or, in their place, those for its rig, and then
// those for the model itself.
TEST(animation, the_game_adds_motions_to_its_hands)
{
    const auto read = [](std::string text) {
        IReader reader(text.data(), text.size());
        return std::make_unique<CInifile>(&reader, "");
    };
    const auto pda = read("[player_hud_extra_omf]\r\npda = hands\\pda.omf\r\n"
                          "[player_hud_extra_omf_variants]\r\nhand_exo = hands\\pda_exo.omf\r\n");
    const auto settings = read("[da_hud_animations]\r\nhand_novice = hands\\scenes.omf\r\n"
                               "hand_exo_light = hands\\scenes_exo.omf\r\n");
    const hands_motion_files files(*settings, pda.get());
    const auto are = [](const xr_vector<shared_str>& is, std::initializer_list<const char*> must) {
        return std::ranges::equal(is, must, [](const shared_str& a, const char* b) { return !xr_strcmp(a.c_str(), b); });
    };
    CHECK(are(files.of("weapons\\hand_novice"), {"hands\\pda.omf", "hands\\scenes.omf"}));
    CHECK(are(files.of("Weapons\\Hand_Novice.ogf"), {"hands\\pda.omf", "hands\\scenes.omf"}));
    CHECK(are(files.of("weapons\\hand_novice_2"), {"hands\\pda.omf"}));
    CHECK(are(files.of("hand_exo_light"), {"hands\\pda_exo.omf", "hands\\scenes_exo.omf"}));
    CHECK(are(files.of("weapons\\hand_exo"), {"hands\\pda_exo.omf"}));
    CHECK(are(hands_motion_files(*settings, nullptr).of("weapons\\hand_novice"), {"hands\\scenes.omf"}));
    CHECK(hands_motion_files(*settings, nullptr).of("weapons\\hand_exo").empty());
}

// The motions given with a request for a model come after its own and are found before them. One without its file is left
// out.
TEST(animation, added_motions_come_after_the_models_own)
{
    if (!mount())
        return;
    Model hands(player_hands);
    CHECK(hands);
    if (!hands)
        return;
    const u16 own = hands->LL_MotionsSlotCount();
    const shared_str again = hands->LL_MotionsSlot(0).id();
    const shared_str added[] = {again, "no\\such\\motions.omf"};
    const Model with(player_hands, player_hands, added);
    CHECK(with && with->LL_MotionsSlotCount() == own + 1);
    if (!with)
        return;
    CHECK(with->LL_MotionsSlot(own).id() == again);
    for (const auto& [name, index] : *hands->LL_MotionsSlot(0).cycle())
        CHECK(with->ID_Cycle_Safe(name).slot == own, "%s", name.c_str());
}

// Motions of another skeleton leave bones where they are bound. The hands keep the motion they have instead.
TEST(animation, the_hands_do_without_a_motion_that_leaves_bones_out)
{
    if (!mount())
        return;
    const Model person("actors\\stalker_neutral\\stalker_neutral_1");
    CHECK(person);
    if (!person)
        return;
    const shared_str added[] = {person->LL_MotionsSlot(0).id()};
    const Model hands(player_hands, player_hands, added);
    CHECK(hands && hands->LL_MotionsSlotCount() > 1);
    if (!hands || hands->LL_MotionsSlotCount() < 2)
        return;
    const u16 arm = hands->LL_BoneID("l_upperarm"); // a bone people have under another name
    u16 part = 0;
    while (part < hands->partitions().count() && !std::ranges::contains(hands->partitions().part(part).bones, u32(arm)))
        ++part;
    CHECK(arm != BI_NONE && part < hands->partitions().count());
    if (part >= hands->partitions().count())
        return;
    const u16 last = hands->LL_MotionsSlotCount() - 1;
    MotionID own, foreign;
    own.set(0, hands->LL_MotionsSlot(0).cycle()->begin()->second);
    foreign.set(last, hands->LL_MotionsSlot(last).cycle()->begin()->second);
    const auto plays = [&](const MotionID& motion) {
        return hands->LL_PartBlendsCount(part) == 1 && hands->LL_PartBlend(part, 0)->motionID == motion;
    };

    CHECK(hands->PlayCycle(part, foreign, FALSE) && plays(foreign), "a model of the world");
    hands->LL_KeepAuthoredBlends();
    CHECK(hands->PlayCycle(part, own, FALSE) && plays(own));
    CHECK(!hands->PlayCycle(part, foreign, FALSE) && plays(own), "they keep what they have");
}

// Two hands of one model play motions of their own in spaces of their own, whether or not the motions have a part for each.
TEST(animation, each_arm_follows_its_own_hand)
{
    if (!mount())
        return;
    for (const char* named : {player_hands, "hands\\without\\settings"})
    {
        BothHands test(named);
        CHECK(test);
        if (!test)
            return;
        CHECK((test.model->partitions().count() == 1) == (named != player_hands));
        const auto cycles = test.cycles(3);
        CHECK(cycles.size() == 3);
        if (cycles.size() < 3)
            return;
        const auto check = [&](const char* what) {
            for (const bool mirrored : {false, true})
            {
                const Fmatrix right = stands(0.7f, -0.2f, {112.f, 3.f, -87.f}, mirrored);
                test.check(right, stands(0.75f, -0.1f, {112.1f, 2.95f, -86.9f}, mirrored), what);
                test.check(right, right, what);
            }
        };
        test.play(hud_hands::right, cycles[0].second, false);
        test.play(hud_hands::left, cycles[1].second, false);
        check("the first moment");
        test.go(12);
        check("on the way");
        test.play(hud_hands::left, cycles[2].second, true);
        test.go(4);
        check("one cycle after another on the left");
        test.play(hud_hands::right, cycles[1].second, true);
        test.go(4);
        check("one cycle after another on the right");
        test.play(hud_hands::both, cycles[0].second, true);
        test.go(4);
        check("one cycle on both hands after theirs");
        test.play(hud_hands::both, cycles[2].second, false);
        check("one cycle on both hands");
        test.go(12);
        check("one cycle on both hands, on the way");
    }
}

// Where a cycle is to start is told by the hand it is for, not by what the other one does or where it stands.
TEST(animation, a_hand_begins_a_cycle_where_it_is)
{
    if (!mount())
        return;
    BothHands split(player_hands), right(player_hands), left(player_hands);
    CHECK(split && right && left);
    if (!split || !right || !left)
        return;
    const auto cycles = split.cycles(8);
    CHECK(cycles.size() == 8);
    if (cycles.size() < 8)
        return;
    for (const u8 hand : {hud_hands::right, hud_hands::left})
    {
        split.play(hand, cycles[hand].second, false);
        right.play(hand, cycles[0].second, false);
        left.play(hand, cycles[1].second, false);
    }
    const Fmatrix here = stands(0.7f, -0.2f, {12.f, 3.f, -8.f}), there = stands(0.6f, -0.1f, {12.1f, 3.f, -8.f});
    for (int frame = 0; frame < 25; ++frame)
    {
        step_frame();
        split.hands.stand(here, there);
        right.hands.stand(here, here);
        left.hands.stand(there, there);
        for (BothHands* test : {&split, &right, &left})
            test->hands.pose();
    }
    float latest = 0.f;
    size_t elsewhere = 0;
    for (size_t next = 2; next < cycles.size(); ++next)
    {
        const MotionID motion = cycles[next].second;
        const float as_right = right.hands.cycle_start(hud_hands::right, motion);
        const float as_left = left.hands.cycle_start(hud_hands::left, motion);
        CHECK_NEAR(split.hands.cycle_start(hud_hands::right, motion), as_right, 1e-6f);
        elsewhere += std::fabs(split.hands.cycle_start(hud_hands::left, motion) - as_left) > 0.034f;
        latest = std::max({latest, as_right, as_left});
    }
    CHECK(latest > 0.f, "every cycle began at its first frame");
    // A clip that comes round twice within itself is met at either time.
    CHECK(elsewhere <= 1, "%zu cycles began elsewhere on the left hand", elsewhere);

    // The item of the left hand is put away: the hand joins the right one at the moment of its motion.
    split.hands.follow_right();
    for (int frame = 0; frame < 250; ++frame)
    {
        step_frame();
        split.hands.advance();
        right.hands.advance();
    }
    split.hands.stand(here, here);
    split.hands.pose();
    right.hands.pose();
    for (u16 bone = 0; bone < split.model->LL_BoneCount(); ++bone)
    {
        const float off = apart(split.model->LL_GetTransform(bone), right.model->LL_GetTransform(bone));
        CHECK(off < 1e-4f, "joint %u is %g away", u32(bone), off);
    }
}
