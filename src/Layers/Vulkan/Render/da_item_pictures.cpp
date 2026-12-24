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
#include "dxUIShader.h"

#include "FHierrarhyVisual.h"
#include "FSkinned.h"
#include "SkeletonCustom.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/UIModelPicture.h"
#include "xrCommon/xr_unordered_map.h"
#include "xrEngine/EnnumerateVertices.h"

namespace xray::render
{
namespace
{
// Samples along a side of a pixel (da_item_picture.h names the same); pictures begun and finished a frame.
constexpr u32 kSamples = 3, kBegun = 3, kFinished = 3;
// The textures of all pictures; how long one nobody draws stays, and the G-buffer after the last picture.
constexpr u64 kBudget = 48u << 20;
constexpr u32 kIdleMs = 600'000, kScratchIdleMs = 10'000;
// The share of the picture's side left free round the model.
constexpr float kMargin = 0.035f;
// The camera looks along z at a model of radius one: far enough for the shaders' view vectors to run near parallel.
constexpr float kMiddle = 3.f, kNear = 1.95f, kFar = 4.05f;

constexpr pcstr kPosition = "$user$item_position", kNormal = "$user$item_normal", kColour = "$user$item_colour",
                kDepth = "$user$item_depth";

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
    dxRender_Visual* model{};
    u32 slot{kNoSlot};
    bool queued{};
    u32 frame{}, ms{}; // when the interface last asked for it
};

using Pictures = xr_unordered_map<Key, Picture, KeyHash>;

// A texture's name and the interface's shader over it, used again by later pictures.
struct Slot
{
    ref_rt target;
    dxUIShader shader;
    bool taken{};
};

struct Module
{
    Pictures pictures;
    xr_vector<Pictures::value_type*> queue; // wanted and loading, in the order they were asked for
    xr_vector<Slot> slots;
    u64 bytes{};

    ref_rt position, normal, colour, depth;
    u32 width{}, height{}; // the G-buffer's
    u32 drawn_ms{};
    ref_shader resolve;
    ref_geom quad;
    ref_texture_list no_textures;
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
        C.r_dx11Texture("s_item_position", kPosition);
        C.r_dx11Texture("s_item_normal", kNormal);
        C.r_dx11Texture("s_item_colour", kColour);
        C.r_dx11Texture("s_item_depth", kDepth);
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
    slot.taken = false;
    p.slot = kNoSlot;
}

void release_scratch()
{
    g.position.destroy();
    g.normal.destroy();
    g.colour.destroy();
    g.depth.destroy();
    g.width = g.height = 0;
}

ShaderElement* element_of(const dxRender_Visual* part)
{
    return part->shader ? part->shader->E[SE_R2_NORMAL_HQ]._get() : nullptr;
}

// The leaves of a visual. False when one is drawn outside the G-buffer (glass, a distortion, a glow): a picture without
// it would show another thing.
bool collect_parts(dxRender_Visual* visual, xr_vector<dxRender_Visual*>& out)
{
    switch (visual->Type)
    {
    case MT_HIERRARHY:
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
        for (dxRender_Visual* child : static_cast<FHierrarhyVisual*>(visual)->children)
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
void for_each_texture(const xr_vector<dxRender_Visual*>& parts, Visit&& visit)
{
    for (const dxRender_Visual* part : parts)
        for (const ref_pass& pass : element_of(part)->passes)
            if (const STextureList* list = pass->T._get())
                for (const auto& [stage, texture] : *list)
                    if (texture)
                        visit(*texture);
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
    p.model = static_cast<dxRender_Visual*>(RImplementation.model_Create(key.visual.c_str()));
    if (IKinematicsAnimated* animated = p.model->dcast_PKinematicsAnimated())
    {
        // Without a motion the bones of an animated skeleton all lie at its root.
        const MotionID idle = animated->ID_Cycle_Safe("idle");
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
    xr_vector<dxRender_Visual*> parts;
    return collect_parts(p.model, parts) && !parts.empty();
}

// Every vertex shown, in the model's space.
void collect_points(dxRender_Visual* model, xr_vector<Fvector>& out)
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
    if (gun && size.x < size.y)
        return {6.f, 8.f, 0.f};
    const bool wide = size.x >= size.z;
    const float base = wide ? 270.f : 180.f;
    const float longer = std::max(size.x, size.z), shorter = std::min(size.x, size.z);
    if (longer > 2.5f * shorter && longer > 1.8f * size.y)
        return {base - 12.f, 18.f, aspect < 1.5f ? -38.f : 0.f};
    if (size.y < 0.45f * shorter)
        return {base - 25.f, 55.f, 0.f};
    if (size.y > 1.5f * longer)
        return {base - 30.f, 12.f, 0.f};
    return {base - 30.f, 24.f, 0.f};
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
        (1.f - 2.f * kMargin) * key.pose[3];

    Camera c;
    Fmatrix& W = c.world;
    W.identity();
    W._11 = x.x * unit, W._21 = x.y * unit, W._31 = x.z * unit, W._41 = -middle.x * unit;
    W._12 = y.x * unit, W._22 = y.y * unit, W._32 = y.z * unit, W._42 = -middle.y * unit;
    W._13 = look.x * unit, W._23 = look.y * unit, W._33 = look.z * unit, W._43 = kMiddle - middle.z * unit;

    Fmatrix& P = c.project;
    P.identity();
    P._11 = 2.f * pixels / (float(key.width) * unit);
    P._22 = 2.f * pixels / (float(key.height) * unit);
    P._33 = 1.f / (kFar - kNear);
    P._41 = 2.f * key.pose[4];
    P._42 = -2.f * key.pose[5];
    P._43 = -kNear / (kFar - kNear);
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
        if (!RImplementation.o.gbuffer_opt)
            g.normal.create(kNormal, w, h, gvk::FMT_A16B16G16R16F, 1);
        g.colour.create(kColour, w, h, gvk::FMT_A8R8G8B8, 1);
        g.depth.create(kDepth, w, h, gvk::FMT_D24S8, 1);
        g.width = w;
        g.height = h;
    }
    if (!g.resolve)
    {
        STextureList none;
        g.no_textures = ref_texture_list(RImplementation.Resources->_CreateTextureList(none));
        CBlender_da_item_picture blender;
        g.resolve.create(&blender, "da_item_picture");
        g.quad.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    }
    return g.position->pRT && g.colour->pRT && g.depth->pZRT[CHW::IMM_CTX_ID];
}

bool take_slot(const Key& key, Picture& p)
{
    p.slot = 0;
    while (p.slot < g.slots.size() && g.slots[p.slot].taken)
        ++p.slot;
    if (p.slot == g.slots.size())
        g.slots.emplace_back();
    Slot& slot = g.slots[p.slot];
    string64 name;
    xr_sprintf(name, "$user$item_picture_%u", p.slot);
    slot.target.create(name, key.width, key.height, gvk::FMT_A8R8G8B8, 1);
    if (!slot.shader.inited())
        slot.shader.create("hud" DELIMITER "default", name);
    slot.taken = true;
    g.bytes += u64(key.width) * key.height * 4;
    if (slot.target->pRT)
        return true;
    release_slot(p);
    return false;
}

// A dry thing in even light, whatever object the backend drew before it.
void set_material(CBackend& cmd)
{
    float material = 0.f;
    if (const R_constant* base = cmd.get_ctable()->get_base_constant())
        if (const CTexture* texture = cmd.get_ActiveTexture(u32(base->samp.index)))
            material = texture->m_material;
    cmd.hemi.set_material(1.f, 1.f, 0.f, (material + 0.5f) / 4.f);
    cmd.hemi.set_pos_faces(1.f, 1.f, 1.f);
    cmd.hemi.set_neg_faces(1.f, 1.f, 1.f);
}

// The G-buffer out of the resource slots: the next picture binds it as targets, and the device then drops the views
// without the state cache knowing.
void unbind(CBackend& cmd)
{
    cmd.set_Textures(g.no_textures);
    for (u32 slot = 0; slot < 4; ++slot)
    {
        cmd.SRVSManager.SetPSResource(slot, nullptr);
        cmd.SRVSManager.SetVSResource(slot, nullptr);
    }
    cmd.SRVSManager.Apply(cmd.context_id);
}

bool draw(const Key& key, Picture& p, const xr_vector<dxRender_Visual*>& parts)
{
    PIX_EVENT(da_item_picture);
    const u32 w = key.width * kSamples, h = key.height * kSamples;
    if (!make_scratch(w, h) || !take_slot(key, p))
        return false;

    xr_vector<Fvector> points;
    collect_points(p.model, points);
    const Camera camera = fit(key, points);

    CBackend& cmd = RCache;
    CRenderTarget& target = *RImplementation.Target;
    gvk::RenderTargetView* normal = g.normal ? g.normal->pRT : nullptr;
    gvk::DepthStencilView* depth = g.depth->pZRT[cmd.context_id];
    if (normal)
        target.u_setrt(cmd, g.width, g.height, g.position->pRT, normal, g.colour->pRT, depth);
    else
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
    for (dxRender_Visual* part : parts)
    {
        if (CSkeletonX* skeleton = skeleton_part(part))
            skeleton->listed();
    }
    for (dxRender_Visual* part : parts)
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
    unbind(cmd);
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
        CRenderTarget& target = *RImplementation.Target;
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
        if (Device.dwFrame > p.frame + 30)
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
            if (begun == kBegun || Assets::lane().pending(p.coming))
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
        if (finished == kFinished)
            return false;
        xr_vector<dxRender_Visual*> parts;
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
        if (!p.queued && now - p.ms > kIdleMs)
        {
            release_slot(p);
            it = g.pictures.erase(it);
            continue;
        }
        if (p.slot != kNoSlot && Device.dwFrame > p.frame + 2 && (oldest == g.pictures.end() || p.ms < oldest->second.ms))
            oldest = it;
        ++it;
    }
    if (g.bytes > kBudget && oldest != g.pictures.end())
    {
        release_slot(oldest->second);
        g.pictures.erase(oldest);
    }
    if (g.width && now - g.drawn_ms > kScratchIdleMs)
        release_scratch();
}
} // namespace

const dxUIShader* da_item_picture(const UIModelPicture& model, u32 w, u32 h)
{
    if (!w || !h || !model.visual)
        return nullptr;
    const Key key{model.visual, model.bones, w, h, model.gun, model.turned,
        {model.rotation.x, model.rotation.y, model.rotation.z, model.scale, model.offset.x, model.offset.y}};
    const auto it = g.pictures.try_emplace(key).first;
    Picture& p = it->second;
    if (p.state == Picture::State::Wanted && !std::exchange(p.queued, true))
        g.queue.push_back(&*it);
    p.frame = Device.dwFrame;
    p.ms = Device.dwTimeContinual;
    return p.state == Picture::State::Ready ? &g.slots[p.slot].shader : nullptr;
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
    g.no_textures = {};
}
} // namespace xray::render
