// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Skeletons under test: the game's own models without their meshes, posed by their own motions.
#include "Layers/Vulkan/Module/stdafx.h"

#include "Layers/Vulkan/Render/SkeletonAnimated.h"
#include "xrCore/Animation/PosePhase.h"
#include "xrCore/Animation/SkeletonMotions.hpp"
#include "xrCore/FMesh.hpp"
#include "xrCore/Threading/TaskManager.hpp"

#include "check.h"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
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

// The model's file without what needs a device: the meshes, the texture, the level of detail.
std::unique_ptr<Skeleton> load_original(const char* name)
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
    model->Load(name, &reader, 0);
    return model;
}

struct Model
{
    std::unique_ptr<Skeleton> original, instance;

    explicit Model(const char* name) : original(load_original(name))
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
// a motion with an effect over it.
namespace
{
// A file of motions: a cycle of so many frames over a part of these bones. `tracks`: how many of them the file has.
std::unique_ptr<motions_value> read_cycle(const std::vector<const char*>& named, size_t tracks, const vecBones& skeleton)
{
    constexpr u32 frames = 7;
    CMemoryWriter file;
    file.open_chunk(OGF_S_SMPARAMS);
    file.w_u16(xrOGF_SMParamsVersion);
    file.w_u16(1);
    file.w_stringZ("Torso");
    file.w_u16(u16(named.size()));
    for (size_t i = 0; i < named.size(); ++i)
    {
        file.w_stringZ(named[i]);
        file.w_u32(u32(i));
    }
    file.w_u16(1);
    file.w_stringZ("Stand");
    file.w_u32(0);
    file.w_u16(0);
    file.w_u16(0);
    for (const float value : {1.f, 1.f, 2.f, 2.f})
        file.w_float(value);
    file.w_u32(0);
    file.close_chunk();
    file.open_chunk(OGF_S_MOTIONS);
    file.open_chunk(0);
    file.w_u32(1);
    file.close_chunk();
    file.open_chunk(1);
    file.w_stringZ("Stand");
    file.w_u32(frames);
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
        CHECK(set->m_frames.size() == 1 && set->m_frames[0] == 7);
        CHECK(set->m_parts.size() == 1 && set->m_parts[0].name == "torso" && set->m_parts[0].bones.size() == 2);
        const MotionVec* const known = set->bone_motions("tail");
        CHECK(known && known->size() == 1);
        if (known)
            CHECK(known->front().get_count() == 7 && known->front()._initT.x == 1.f);
        CHECK(!set->bone_motions("head"));
        CHECK(set->m_bytes > sizeof(motions_value));
    }

    // The file ends before the last track: the bone stands in its bind pose.
    const auto cut = read_cycle({"root", "tail"}, 1, {&root, &tail});
    const MotionVec* const stands = cut ? cut->bone_motions("tail") : nullptr;
    CHECK(stands && stands->front().get_count() == 7);
    if (stands)
        CHECK_NEAR(stands->front()._initT.y, 5.f, 1e-6f);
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

TEST(animation, every_bone_has_a_track_of_every_motion)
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
                for (u16 bone = 0; bone < model->LL_BoneCount(); ++bone)
                    CHECK(model->LL_GetMotion(id, bone)->get_count(), "%s: %s", name, motion.c_str());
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
            model->PlayCycle(cycles[i].second, FALSE);
            for (u32 frame = 1; frame <= 60; ++frame)
            {
                step_frame();
                if (frame == 30)
                    model->PlayCycle(cycles[(i + 1) % cycles.size()].second, TRUE);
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
            const CBlend* blend = nullptr;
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
        int advanced{}, made{}, settled{};

        explicit Counted(poses::Phase& owner) : phase(owner) {}
        void pose_advance() override
        {
            ++advanced;
            if (takes_away)
                phase.forget(*takes_away);
        }
        void pose_make() override { ++made; }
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
    CHECK(drawn.advanced == 1 && drawn.made == 1);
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
    TaskScheduler->ForEachIndex(64, [&](size_t) { model->CalculateBones(TRUE); });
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
