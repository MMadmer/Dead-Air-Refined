// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Skeletons under test: the game's own models without their meshes, posed by their own motions.
#include "Layers/Vulkan/Module/stdafx.h"

#include "Layers/Vulkan/Render/SkeletonAnimated.h"
#include "xrCore/Animation/SkeletonMotions.hpp"
#include "xrCore/FMesh.hpp"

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
    static const bool mounted = [] {
        if (!tests::mount_game())
            return false;
        if (!g_pMotionsContainer)
            g_pMotionsContainer = xr_new<motions_container>();
        return true;
    }();
    return mounted;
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
TEST(animation, poses_of_the_game)
{
    if (!mount())
        return tests::skip("needs --game");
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
        return tests::skip("needs --game");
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
