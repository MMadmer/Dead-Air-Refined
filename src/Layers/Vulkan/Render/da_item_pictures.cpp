// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A picture is made between frames, a few a frame: the model with the bones its look shows goes through its own deferred
// shaders into a small G-buffer, three by three samples a pixel, seen by an orthographic camera fitted to its vertices;
// da_item_picture.ps lights and resolves it into the picture's own texture. A texture of its own size for each picture
// rather than a page of an atlas: the sizes are whatever the screen gives, and the interface draws every static on its
// own anyway. Nothing of the level takes part, so the pictures are the same in the main menu.

#include "stdafx.h"
#include "da_item_pictures.h"
#include "UIShader.h"

#include "FHierrarhyVisual.h"
#include "FSkinned.h"
#include "SkeletonCustom.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/UIModelPicture.h"
#include "xrCommon/xr_unordered_map.h"
#include "xrCore/Tuning.h"
#include "xrEngine/EnnumerateVertices.h"

namespace xray::render
{
namespace
{
// Samples along a side of a pixel (da_item_picture.h names the same).
constexpr u32 kSamples = 3;
// The camera looks along z at a model of radius one: far enough for the shaders' view vectors to run near parallel.
constexpr float kMiddle = 3.f, kNear = 1.95f, kFar = 4.05f;

constexpr pcstr kPosition = "$user$item_position", kColour = "$user$item_colour",
                kDepth = "$user$item_depth";

// configs\engine\item_pictures.ltx
struct Rules
{
    float margin;
    shared_str motion;
    u32 begun_a_frame, finished_a_frame, unwanted_frames;
    u32 memory, kept, workplace_kept;

    void Read(const Tuning::Section& in)
    {
        in(margin, "margin", 0.f, 0.49f);
        in(motion, "motion");
        in(begun_a_frame, "begun_a_frame", 1);
        in(finished_a_frame, "finished_a_frame", 1);
        in(unwanted_frames, "unwanted_frames", 1, 100000);
        in(memory, "memory");
        in(kept, "kept");
        in(workplace_kept, "workplace_kept");
    }
};
const Tuning::Table<Rules> g_rules{"engine_item_pictures"};

struct Turns
{
    Fvector3 gun, long_one, flat, tall, other; // heading, pitch, bank
    float long_by_width, long_by_height, square_to, flat_by_width, tall_by_length;

    void Read(const Tuning::Section& in)
    {
        in(gun, "gun");
        in(long_one, "long");
        in(flat, "flat");
        in(tall, "tall");
        in(other, "other");
        in(long_by_width, "long_by_width");
        in(long_by_height, "long_by_height");
        in(square_to, "square_to");
        in(flat_by_width, "flat_by_width");
        in(tall_by_length, "tall_by_length");
    }
};
const Tuning::Table<Turns> g_turns{"engine_item_pictures_turn"};

struct Key
{
    shared_str visual;
    BoneSet bones;
    u32 width{}, height{};
    bool gun{}, turned{};
    std::array<float, 6> pose{}; // the rotation, the scale, the offset

    bool operator==(const Key& o) const
    {
        return visual == o.visual && bones == o.bones && width == o.width && height == o.height && gun == o.gun &&
            turned == o.turned && pose == o.pose;
    }
};

struct KeyHash
{
    size_t operator()(const Key& k) const
    {
        u64 h = u64(uintptr_t(k.visual._get())) ^ (u64(k.width) << 48 | u64(k.height) << 32);
        h = (h ^ (h >> 29)) * 0x9E3779B97F4A7C15ull;
        for (u32 i = 0; i < BoneSet::capacity / 64; ++i)
            h = (h ^ (h >> 31) ^ k.bones.word(i)) * 0xC2B2AE3D27D4EB4Full;
        return size_t(h ^ (h >> 32));
    }
};

constexpr u32 kNoSlot = u32(-1);

struct Picture
{
    enum class State : u8
    {
        Wanted, // asked for
        Coming, // the model is being read
        Loading, // the model stands, its textures are on their way
        Ready,
        Refused, // the model has a surface these passes cannot draw, or no pose of its own
    };
    State state{State::Wanted};
    Assets::Ticket coming;
    CRenderVisual* model{};
    u32 slot{kNoSlot};
    bool queued{};
    u32 frame{}, ms{}; // when the interface last asked for it
};

using Pictures = xr_unordered_map<Key, Picture, KeyHash>;

// A texture's name and the interface's shader over it, used again by later pictures.
struct Slot
{
    ref_rt target;
    CUIShader shader;
    Picture* picture{}; // that lies in it
    u32 holders{};      // surfaces of the interface
};

struct Module
{
    Pictures pictures;
    xr_vector<Pictures::value_type*> queue; // wanted and loading, in the order they were asked for
    xr_vector<Slot> slots;
    u64 bytes{};

    ref_rt position, colour, depth;
    u32 width{}, height{}; // the G-buffer's
    u32 drawn_ms{};
    ref_shader resolve;
    ref_geom quad;
};
Module g;

class CBlender_da_item_picture final : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: Dead Air item pictures"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement)
            return;
        C.r_Pass("da_item_picture", "da_item_picture", FALSE, FALSE, FALSE);
        C.r_Texture("s_item_position", kPosition);
        C.r_Texture("s_item_colour", kColour);
        C.r_Texture("s_item_depth", kDepth);
        C.r_End();
    }
};

void release_model(Picture& p)
{
    if (!p.model)
        return;
    IRenderVisual* visual = p.model;
    RImplementation.model_Delete(visual, FALSE);
    p.model = nullptr;
}

void release_slot(Picture& p)
{
    if (p.slot == kNoSlot)
        return;
    Slot& slot = g.slots[p.slot];
    g.bytes -= u64(slot.target->dwWidth) * slot.target->dwHeight * 4;
    slot.target.destroy();
    slot.picture = nullptr;
    slot.holders = 0;
    p.slot = kNoSlot;
}

void release_scratch()
{
    g.position.destroy();
    g.colour.destroy();
    g.depth.destroy();
    g.width = g.height = 0;
}

ShaderElement* element_of(const CRenderVisual* part)
{
    return part->shader ? part->shader->E[SE_R2_NORMAL_HQ]._get() : nullptr;
}

// The leaves of a visual. False when one is drawn outside the G-buffer (glass, a distortion, a glow): a picture without
// it would show another thing.
bool collect_parts(CRenderVisual* visual, xr_vector<CRenderVisual*>& out)
{
    switch (visual->Type)
    {
    case MT_HIERRARHY:
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
        for (CRenderVisual* child : static_cast<FHierrarhyVisual*>(visual)->children)
            if (!collect_parts(child, out))
                return false;
        return true;
    case MT_NORMAL:
    case MT_PROGRESSIVE:
    case MT_SKELETON_GEOMDEF_PM:
    case MT_SKELETON_GEOMDEF_ST:
    {
        const ShaderElement* element = element_of(visual);
        if (!element || element->passes.empty() || element->flags.bStrictB2F || element->flags.bDistort)
            return false;
        out.push_back(visual);
        return true;
    }
    default: return false;
    }
}

template <typename Visit>
void for_each_texture(const xr_vector<CRenderVisual*>& parts, Visit&& visit)
{
    for (const CRenderVisual* part : parts)
        each_texture(*element_of(part), visit);
}

// A texel to a sample at the largest a texture can lie on the picture.
u32 texture_top(const Key& key) { return std::bit_ceil(std::max(key.width, key.height) * 2); }

bool has_model(const Key& key)
{
    string_path name, file;
    xr_strcpy(name, key.visual.c_str());
    if (!strext(name))
        xr_strcat(name, ".ogf");
    if (FS.exist(file, "$game_meshes$", name))
        return true;
    Msg("! [item pictures] no model '%s'", name);
    return false;
}

bool begin(const Key& key, Picture& p)
{
    p.model = static_cast<CRenderVisual*>(RImplementation.model_Create(key.visual.c_str()));
    if (IKinematicsAnimated* animated = p.model->dcast_PKinematicsAnimated())
    {
        // Without a motion the bones of an animated skeleton all lie at its root.
        const MotionID idle = animated->ID_Cycle_Safe(g_rules->motion.c_str());
        if (!idle.valid())
            return false;
        animated->PlayCycle(idle, FALSE);
        animated->UpdateTracks();
    }
    if (IKinematics* skeleton = p.model->dcast_PKinematics())
    {
        skeleton->LL_SetBonesVisible(key.bones);
        skeleton->CalculateBones();
    }
    xr_vector<CRenderVisual*> parts;
    return collect_parts(p.model, parts) && !parts.empty();
}

// Every vertex shown, in the model's space.
void collect_points(CRenderVisual* model, xr_vector<Fvector>& out)
{
    struct Collector final : SEnumVerticesCallback
    {
        xr_vector<Fvector>& points;
        const Fmatrix* bone{};
        explicit Collector(xr_vector<Fvector>& to) : points(to) {}
        void operator()(const Fvector& p) override { bone->transform_tiny(points.emplace_back(), p); }
    };

    if (auto* skeleton = model->dcast_PKinematics() ? static_cast<CKinematics*>(model) : nullptr)
    {
        Collector collector(out);
        for (u16 bone = 0; bone < skeleton->LL_BoneCount(); ++bone)
        {
            if (!skeleton->LL_GetBoneVisible(bone))
                continue;
            collector.bone = &skeleton->LL_GetTransform_R(bone);
            skeleton->EnumBoneVertices(collector, bone);
        }
    }
    if (out.empty())
        for (int corner = 0; corner < 8; ++corner)
            model->vis.box.getpoint(corner, out.emplace_back());
}

struct Turn
{
    float heading, pitch, bank;
};

// The way an icon shows a thing: a gun from its side, a flat thing from above, a long one along the picture (across the
// corners of a square one), the rest three quarters from in front with their wide side to the viewer.
Turn turn_of(const Fvector& size, bool gun, float aspect)
{
    const Turns& turns = *g_turns;
    if (gun && size.x < size.y)
        return {turns.gun.x, turns.gun.y, turns.gun.z};
    const bool wide = size.x >= size.z;
    const float base = wide ? 270.f : 180.f;
    const float longer = std::max(size.x, size.z), shorter = std::min(size.x, size.z);
    const auto away = [base](const Fvector3& turn) { return Turn{base - turn.x, turn.y, turn.z}; };
    if (longer > turns.long_by_width * shorter && longer > turns.long_by_height * size.y)
    {
        Turn turn = away(turns.long_one);
        if (!(aspect < turns.square_to))
            turn.bank = 0.f;
        return turn;
    }
    if (size.y < turns.flat_by_width * shorter)
        return away(turns.flat);
    if (size.y > turns.tall_by_length * longer)
        return away(turns.tall);
    return away(turns.other);
}

struct Camera
{
    Fmatrix world, project;
    float texel; // a sample's side in the view's units
};

Camera fit(const Key& key, const xr_vector<Fvector>& points)
{
    Fbox box;
    box.invalidate();
    for (const Fvector& p : points)
        box.modify(p);
    Fvector size;
    box.getsize(size);
    const Turn turn = key.turned ? Turn{key.pose[0], key.pose[1], key.pose[2]} :
                                   turn_of(size, key.gun, float(key.width) / float(key.height));

    // The camera's axes in the model's space. Heading zero looks along -x: the model's z runs to the right, its y up.
    const float sh = _sin(deg2rad(270.f - turn.heading)), ch = _cos(deg2rad(270.f - turn.heading));
    const float sp = _sin(deg2rad(turn.pitch)), cp = _cos(deg2rad(turn.pitch));
    const float sb = _sin(deg2rad(turn.bank)), cb = _cos(deg2rad(turn.bank));
    const Fvector right{ch, 0.f, -sh}, up{sp * sh, cp, sp * ch}, look{sh * cp, -sp, ch * cp};
    Fvector x, y;
    x.mul(right, cb).mad(up, sb);
    y.mul(up, cb).mad(right, -sb);

    Fbox seen;
    seen.invalidate();
    for (const Fvector& p : points)
        seen.modify(Fvector{p.dotproduct(x), p.dotproduct(y), p.dotproduct(look)});
    Fvector middle, extent;
    seen.getcenter(middle);
    seen.getsize(extent);
    const float unit = 2.f / std::max({extent.x, extent.y, extent.z, 1e-4f});
    const float pixels = std::min(float(key.width) / std::max(extent.x, 1e-4f), float(key.height) / std::max(extent.y, 1e-4f)) *
        (1.f - 2.f * g_rules->margin) * key.pose[3];

    Camera c;
    Fmatrix& W = c.world;
    W.identity();
    W.i.x = x.x * unit, W.j.x = x.y * unit, W.k.x = x.z * unit, W.c.x = -middle.x * unit;
    W.i.y = y.x * unit, W.j.y = y.y * unit, W.k.y = y.z * unit, W.c.y = -middle.y * unit;
    W.i.z = look.x * unit, W.j.z = look.y * unit, W.k.z = look.z * unit, W.c.z = kMiddle - middle.z * unit;

    Fmatrix& P = c.project;
    P.identity();
    P.i.x = 2.f * pixels / (float(key.width) * unit);
    P.j.y = 2.f * pixels / (float(key.height) * unit);
    P.k.z = 1.f / (kFar - kNear);
    P.c.x = 2.f * key.pose[4];
    P.c.y = -2.f * key.pose[5];
    P.c.z = -kNear / (kFar - kNear);
    c.texel = unit / (pixels * kSamples);
    return c;
}

bool make_scratch(u32 w, u32 h)
{
    if (g.width < w || g.height < h)
    {
        w = std::max(w, g.width);
        h = std::max(h, g.height);
        release_scratch();
        g.position.create(kPosition, w, h, gvk::FMT_A16B16G16R16F, 1);
        g.colour.create(kColour, w, h, gvk::FMT_A8R8G8B8, 1);
        g.depth.create(kDepth, w, h, gvk::FMT_D24S8, 1);
        g.width = w;
        g.height = h;
    }
    if (!g.resolve)
    {
        CBlender_da_item_picture blender;
        g.resolve.create(&blender, "da_item_picture");
        g.quad.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    }
    return g.position->pRT && g.colour->pRT && g.depth->pZRT[CHW::IMM_CTX_ID];
}

bool take_slot(const Key& key, Picture& p)
{
    p.slot = 0;
    while (p.slot < g.slots.size() && g.slots[p.slot].picture)
        ++p.slot;
    if (p.slot == g.slots.size())
        g.slots.emplace_back();
    Slot& slot = g.slots[p.slot];
    string64 name;
    xr_sprintf(name, "$user$item_picture_%u", p.slot);
    slot.target.create(name, key.width, key.height, gvk::FMT_A8R8G8B8, 1);
    if (!slot.shader.inited())
        slot.shader.create("hud" DELIMITER "default", name);
    slot.picture = &p;
    g.bytes += u64(key.width) * key.height * 4;
    if (slot.target->pRT)
        return true;
    release_slot(p);
    return false;
}

// A dry thing in even light, whatever object the backend drew before it.
void set_material(CBackend& cmd)
{
    cmd.o_hemi = cmd.o_sun = 1.f;
    cmd.o_wet = 0.f;
    std::fill(std::begin(cmd.o_hemi_cube), std::end(cmd.o_hemi_cube), 1.f);
    cmd.apply_lmaterial();
}

bool draw(const Key& key, Picture& p, const xr_vector<CRenderVisual*>& parts)
{
    GPU_MARK(da_item_picture);
    const u32 w = key.width * kSamples, h = key.height * kSamples;
    if (!make_scratch(w, h) || !take_slot(key, p))
        return false;

    xr_vector<Fvector> points;
    collect_points(p.model, points);
    const Camera camera = fit(key, points);

    CBackend& cmd = RCache;
    SceneTargets& target = *RImplementation.Target;
    gvk::DepthStencilView* depth = g.depth->pZRT[cmd.context_id];
    target.u_setrt(cmd, g.width, g.height, g.position->pRT, g.colour->pRT, nullptr, depth);
    cmd.ClearRT(g.position, {});
    cmd.ClearRT(g.colour, {});
    cmd.ClearZB(depth, 1.f, 0);
    cmd.SetViewport({0.f, 0.f, float(w), float(h), 0.f, 1.f});
    cmd.set_CullMode(CULL_CCW);
    cmd.set_xform_view(Fidentity);
    cmd.set_xform_project(camera.project);
    const u32 top = texture_top(key);
    for_each_texture(parts, [top](const CTexture& texture) { texture.stream_want(top); });
    // All of them are skinned together before the first draw.
    for (CRenderVisual* part : parts)
    {
        if (CSkeletonX* skeleton = skeleton_part(part))
            skeleton->listed();
    }
    for (CRenderVisual* part : parts)
    {
        cmd.set_Element(element_of(part));
        cmd.set_xform_world(camera.world);
        set_material(cmd);
        cmd.LOD.set_LOD(1.f);
        part->Render(cmd, 1.f, false);
    }

    target.u_setrt(cmd, key.width, key.height, g.slots[p.slot].target->pRT, nullptr, nullptr, nullptr);
    cmd.SetViewport({0.f, 0.f, float(key.width), float(key.height), 0.f, 1.f});
    cmd.set_CullMode(CULL_NONE);
    cmd.set_Stencil(FALSE);
    cmd.set_Element(g.resolve->E[0]);
    cmd.set_c("da_item_view", float(key.width), float(key.height), camera.texel, kFar - kNear);
    u32 offset = 0;
    auto* v = static_cast<FVF::TL*>(RImplementation.Vertex.Lock(4, g.quad->vb_stride, offset));
    v++->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f);
    v++->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f);
    v++->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f);
    v++->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f);
    RImplementation.Vertex.Unlock(4, g.quad->vb_stride);
    cmd.set_Geometry(g.quad);
    cmd.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
    g.drawn_ms = Device.dwTimeContinual;
    return true;
}

// The frame's targets and transforms as CBackend::OnFrameBegin left them.
struct Restore
{
    CBackend& cmd = RCache;
    Fmatrix world = cmd.get_xform_world(), view = cmd.get_xform_view(), project = cmd.get_xform_project();
    bool used{};
    ~Restore()
    {
        if (!used)
            return;
        SceneTargets& target = *RImplementation.Target;
        target.u_setrt(cmd, Device.dwWidth, Device.dwHeight, target.get_base_rt(), nullptr, nullptr, target.get_base_zb());
        RImplementation.rmNormal(cmd);
        cmd.set_Stencil(FALSE);
        cmd.set_CullMode(CULL_CCW);
        cmd.set_xform_world(world);
        cmd.set_xform_view(view);
        cmd.set_xform_project(project);
    }
};

void work_queue()
{
    Restore restore;
    u32 begun = 0, finished = 0;
    const auto leaves = [&](const Key& key, Picture& p) {
        // The window closed, or shows it at another size by now.
        if (Device.dwFrame > p.frame + g_rules->unwanted_frames)
        {
            release_model(p);
            p.state = Picture::State::Wanted;
            return true;
        }
        if (p.state == Picture::State::Wanted)
        {
            if (!has_model(key))
            {
                p.state = Picture::State::Refused;
                return true;
            }
            p.coming = RImplementation.model_Announce(key.visual.c_str(), {Assets::Priority::Visible});
            p.state = Picture::State::Coming;
        }
        if (p.state == Picture::State::Coming)
        {
            if (begun == g_rules->begun_a_frame || Assets::lane().pending(p.coming))
                return false;
            ++begun;
            if (!begin(key, p))
            {
                release_model(p);
                p.state = Picture::State::Refused;
                return true;
            }
            p.state = Picture::State::Loading;
        }
        if (finished == g_rules->finished_a_frame)
            return false;
        xr_vector<CRenderVisual*> parts;
        collect_parts(p.model, parts);
        bool ready = true;
        for_each_texture(parts, [&, top = texture_top(key)](CTexture& texture) { ready &= texture.Prepare(top); });
        if (!ready)
            return false;
        ++finished;
        restore.used = true;
        p.state = draw(key, p, parts) ? Picture::State::Ready : Picture::State::Refused;
        release_model(p);
        return true;
    };
    std::erase_if(g.queue, [&](Pictures::value_type* entry) {
        entry->second.queued = !leaves(entry->first, entry->second);
        return !entry->second.queued;
    });
}

// The pictures nobody asked for lately; past the budget the one unused longest, but never one of the last frame's.
void forget()
{
    const u32 now = Device.dwTimeContinual;
    Pictures::iterator oldest = g.pictures.end();
    for (auto it = g.pictures.begin(); it != g.pictures.end();)
    {
        Picture& p = it->second;
        if (p.slot != kNoSlot && g.slots[p.slot].holders)
        {
            ++it;
            continue;
        }
        if (!p.queued && now - p.ms > g_rules->kept)
        {
            release_slot(p);
            it = g.pictures.erase(it);
            continue;
        }
        if (p.slot != kNoSlot && Device.dwFrame > p.frame + 2 && (oldest == g.pictures.end() || p.ms < oldest->second.ms))
            oldest = it;
        ++it;
    }
    if (g.bytes > u64(g_rules->memory) << 20 && oldest != g.pictures.end())
    {
        release_slot(oldest->second);
        g.pictures.erase(oldest);
    }
    if (g.width && now - g.drawn_ms > g_rules->workplace_kept)
        release_scratch();
}
} // namespace

ItemPictureAnswer da_item_picture(const UIModelPicture& model, u32 w, u32 h)
{
    if (!w || !h || !model.visual)
        return {};
    const Key key{model.visual, model.bones, w, h, model.gun, model.turned,
        {model.rotation.x, model.rotation.y, model.rotation.z, model.scale, model.offset.x, model.offset.y}};
    const auto it = g.pictures.try_emplace(key).first;
    Picture& p = it->second;
    if (p.state == Picture::State::Wanted && !std::exchange(p.queued, true))
        g.queue.push_back(&*it);
    p.frame = Device.dwFrame;
    p.ms = Device.dwTimeContinual;
    if (p.state == Picture::State::Ready)
        return {.shader = &g.slots[p.slot].shader, .number = p.slot + 1};
    return {.coming = p.state != Picture::State::Refused};
}

void da_item_picture_hold(u32 number, bool hold)
{
    if (number > g.slots.size() || !g.slots[number - 1].picture)
        return;
    Slot& slot = g.slots[number - 1];
    if (hold)
        ++slot.holders;
    else if (slot.holders && !--slot.holders)
    {
        slot.picture->frame = Device.dwFrame;
        slot.picture->ms = Device.dwTimeContinual;
    }
}

void da_item_pictures_frame()
{
    if (g.pictures.empty() && !g.width)
        return;
    if (!g.queue.empty())
        work_queue();
    forget();
}

void da_item_pictures_destroy()
{
    g.queue.clear();
    for (auto& [key, picture] : g.pictures)
    {
        release_model(picture);
        release_slot(picture);
    }
    g.pictures.clear();
    g.slots.clear();
    release_scratch();
    g.resolve.destroy();
    g.quad.destroy();
}
} // namespace xray::render
