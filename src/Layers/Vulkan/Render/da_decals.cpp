// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#pragma hdrstop

#include "da_decals.h"
#include "da_decal_marks.h"
#include "da_temporal.h"
#include "Layers/Vulkan/Backend/BufferUtils.h"
#include "SkeletonCustom.h"
#include "blenders/uber_deffer.h"
#include "xrEngine/IGame_Level.h"

#include <numeric>

namespace xray::render
{
extern float r_ssaDISCARD;

namespace
{
// The records of the instances (r3\da_decal.vs).
constexpr u32 kSlot = 16;

// r3\da_decal.h, v2p_decal: view space.
struct DecalInstance
{
    Fvector4 c, x, y, z;
    Fvector4 part{0.f, 0.f, 1.f, 1.f}; // of the picture: its corner and its size
    Fvector4 tint{1.f, 1.f, 1.f, 0.f};
};
static_assert(sizeof(DecalInstance) == 96, "r3\\da_decal.vs: DA_DECAL_STRIDE");

// Element = pass * 2 + side. A box the eye sees from outside draws its front faces against the scene's depth; one the
// near plane may cut draws its back faces with the test inverted (da_light_volumes.cpp).
constexpr u32 kAlbedo = 0, kSurface = 1, kDecalPasses = 2;
constexpr u32 kFromInside = 0, kFromOutside = 1, kSides = 2;
// The element after them is a mark's on a pane: the box's middle plane, seen from the side the mark was made on.
constexpr u32 kPaneElement = kDecalPasses * kSides, kElements = kPaneElement + 1;

class CBlender_da_decal final : public IBlender
{
public:
    gvk::LegacyBlend source, destination;
    bool blood; // multiplied into the surface, but never down to black: da_decal.h, da_decal_out

    CBlender_da_decal(gvk::LegacyBlend src, gvk::LegacyBlend dst, bool of_blood) : source(src), destination(dst), blood(of_blood) {}
    LPCSTR getComment() override { return "INTERNAL: marks"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement >= int(kElements))
            return;
        const bool pane = C.iElement == int(kPaneElement);
        const bool inside = !pane && C.iElement % kSides == kFromInside;
        const bool albedo = pane || C.iElement / kSides == kAlbedo;
        if (albedo && blood)
            C.r_Pass("da_decal", pane ? "da_decal_pane_blood" : "da_decal_blood", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_ONE,
                gvk::LEGACY_BLEND_SRCCOLOR2);
        else if (albedo)
            C.r_Pass("da_decal", pane ? "da_decal_pane" : "da_decal", FALSE, TRUE, FALSE, TRUE, source, destination);
        else
            C.r_Pass("da_decal", "da_decal_surface", FALSE, TRUE, FALSE);
        C.PassSET_ZB(TRUE, FALSE, inside);
        C.r_CullMode(inside ? gvk::LEGACY_CULL_CW : gvk::LEGACY_CULL_CCW);
        if (albedo)
            C.r_ColorWriteEnable(true, true, true, false);
        C.r_Texture("s_base", C.L_textures[0]);
        const u32 sampler = C.r_SamplerState("smp_da_decal");
        C.i_Address(sampler, gvk::TADDRESS_CLAMP);
        C.i_FilterAnizo(sampler, TRUE);
        C.r_End();
    }
};

// How the marks made with one shader are drawn.
struct DecalLook
{
    ref_shader mark;
    ref_shader shader;
    R_constant* first[kElements]{}; // da_decal_first of each element
    DecalBlend blend{};
    bool blood = false; // the grass over it takes it too
};

struct DecalState
{
    Lock lock; // the marks and the shaders they were made with
    DecalMarks marks;
    xr_vector<ref_shader> shaders; // DecalMark::look

    // The render thread's.
    xr_vector<DecalLook> looks;
    xr_vector<std::pair<u32, DecalInstance>> seen; // the group of each instance
    xr_vector<DecalInstance> instances;
    xr_vector<u32> ends; // of each group in the instances
    VertexStagingBuffer vb;
    IndexStagingBuffer ib;
    ref_geom cube;
    gvk::Buffer* buf{};
    gvk::ShaderResourceView* srv{};
    u32 room{}; // the instances the buffer holds
    bool failed = false;
} decals;

// A group is a draw: the look, the surface it lies on, the side of the near plane; the last one of a look, its marks on
// panes.
constexpr u32 kPaneGroup = 2 * kSides, kGroups = kPaneGroup + 1;
// The indices of the box, and of its face toward whoever looks at the surface.
constexpr u32 kBoxFaces = 12, kPaneFaces = 2, kPaneIndex = 24;

u16 look_of(const ref_shader& shader)
{
    const auto found = std::find(decals.shaders.begin(), decals.shaders.end(), shader);
    if (found == decals.shaders.end())
    {
        decals.shaders.push_back(shader);
        return u16(decals.shaders.size() - 1);
    }
    return u16(found - decals.shaders.begin());
}

float random_turn()
{
    const float turn = g_mark_rules->turn;
    return ::Random.randF(deg2rad(-turn), deg2rad(turn));
}

// What a unit cube becomes.
float volume(const Fmatrix& m)
{
    Fvector side;
    return side.crossproduct(m.i, m.j).dotproduct(m.k);
}

bool ensure_decal_resources()
{
    // A mark on a pane is drawn both ways: a box for what the G-buffer holds in it, a plane for the rest. (The table may be
    // read again while marks of a larger budget are there.)
    const u32 room = std::max(g_mark_rules->budget * 2 + g_mark_rules->of_effects, u32(decals.seen.size()));
    if (decals.failed || (decals.srv && decals.room >= room))
        return !decals.failed;
    if (!decals.cube)
    {
        // Corner i stands at (bit 0, bit 1, bit 2) of i, the faces wound as the stock volumes' (du_sphere).
        Fvector corners[8];
        for (u32 i = 0; i < 8; ++i)
            corners[i].set(i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f, i & 4 ? 1.f : -1.f);
        constexpr u16 faces[] = { 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6 };
        decals.vb.CreateInPool(RImplementation.ModelGeometry, corners, u32(std::size(corners)), sizeof(corners[0]));
        decals.ib.CreateInPool(RImplementation.ModelGeometry, faces, u32(std::size(faces)));
        decals.cube.create(gvk::FVF_XYZ, decals.vb, decals.ib);
    }

    _RELEASE(decals.srv);
    _RELEASE(decals.buf);
    decals.room = room;
    gvk::BufferDesc desc{};
    desc.ByteWidth = u32(room * sizeof(DecalInstance));
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
    desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    gvk::ShaderResourceViewDesc view{};
    view.Format = gvk::FORMAT_R32_TYPELESS;
    view.ViewDimension = gvk::SRV_DIMENSION_BUFFEREX;
    view.BufferEx.Flags = gvk::BUFFEREX_SRV_FLAG_RAW;
    view.BufferEx.NumElements = desc.ByteWidth / 4;
    if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, nullptr, &decals.buf)) ||
        gvk::Failed(HW.pDevice->CreateShaderResourceView(decals.buf, &view, &decals.srv)))
    {
        Msg("! [marks] the buffer of the marks could not be made: none is drawn");
        decals.failed = true;
    }
    return !decals.failed;
}

DecalLook make_look(const ref_shader& mark)
{
    DecalLook look;
    look.mark = mark;
    if (!mark || !mark->E[0] || mark->E[0]->passes.empty())
        return look;
    const SPass& pass = *mark->E[0]->passes[0];
    shared_str picture;
    if (pass.T)
    {
        for (const auto& [stage, texture] : *pass.T)
        {
            if (texture)
            {
                picture = texture->cName;
                break;
            }
        }
    }
    if (!picture.size() || !pass.state)
        return look;

    gvk::BlendDesc desc{};
    pass.state->state_code.UpdateDesc(desc);
    const auto& target = desc.RenderTarget[0];
    // A shader without a blend covers the surface by its alpha.
    static_assert(int(gvk::BLEND_DEST_COLOR) == int(gvk::LEGACY_BLEND_DESTCOLOR) && int(gvk::BLEND_SRC_COLOR) == int(gvk::LEGACY_BLEND_SRCCOLOR));
    const auto source = target.BlendEnable ? gvk::LegacyBlend(target.SrcBlend) : gvk::LEGACY_BLEND_SRCALPHA;
    const auto destination = target.BlendEnable ? gvk::LegacyBlend(target.DestBlend) : gvk::LEGACY_BLEND_INVSRCALPHA;
    look.blend = decal_blend(source, destination);
    look.blood = strstr(picture.c_str(), g_mark_rules->blood_name.c_str());
    const bool multiplied = source == gvk::LEGACY_BLEND_DESTCOLOR && destination == gvk::LEGACY_BLEND_SRCCOLOR;
    CBlender_da_decal blender(source, destination, look.blood && multiplied);
    look.shader.create(&blender, "da_decal", picture.c_str());
    for (u32 e = 0; look.shader && e < kElements; ++e)
    {
        if (!look.shader->E[e] || look.shader->E[e]->passes.empty())
        {
            look.shader.destroy();
            break;
        }
        look.first[e] = look.shader->E[e]->passes[0]->constants->find("da_decal_first");
    }
    return look;
}

// Drawn in the forward pass, over the lit scene.
bool drawn_forward(const CRenderVisual& visual)
{
    const ShaderElement* element = visual.shader ? visual.shader->E[SE_R2_NORMAL_HQ]._get() : nullptr;
    return element && element->flags.iPriority / 2 != 0 && !element->flags.bWmark;
}

// Whether a surface of the forward pass may hold the point: by the bounds of its visual, no geometry of the level is kept.
bool pane_at(const CRenderVisual& visual, const Fvector& point)
{
    if (visual.Type == MT_HIERRARHY)
    {
        const auto& children = static_cast<const FHierrarhyVisual&>(visual).children;
        return std::any_of(children.begin(), children.end(), [&](const CRenderVisual* child) {
            Fbox box = child->vis.box;
            return box.grow(.02f).contains(point) && pane_at(*child, point);
        });
    }
    return (visual.Type == MT_NORMAL || visual.Type == MT_PROGRESSIVE) && drawn_forward(visual);
}

// A mark of the level. The bounds may hold more than the pane; where the G-buffer holds the surface after all, the plane
// draws nothing (da_decal_pane.ps). A picture that would hang over an open edge is not drawn on it.
DecalPane pane_of(const DecalBox& box)
{
    const auto& sectors = RImplementation.get_imm_context().Sectors;
    const bool near_one = std::any_of(sectors.begin(), sectors.end(), [&](CSector* sector) {
        const CRenderVisual* root = sector->root();
        return root && pane_at(*root, box.c);
    });
    const bool rests = near_one && decal_rests(box, [](const Fvector& from, const Fvector& direction, float range) {
        return g_pWorld->ObjectSpace.RayTest(from, direction, range, collide::rqtStatic, nullptr, nullptr);
    });
    return rests ? DecalPane::yes : DecalPane::no;
}

// The marks this frame shows, grouped, and all of them a frame older.
void collect_decals()
{
    auto& stats = RImplementation.BasicStats;
    const float step = Device.fTimeDelta;
    const Fvector& eye = Device.vCameraPosition;
    const float smallest = r_ssaDISCARD / g_mark_rules->smallest;
    decals.seen.clear();
    static xr_vector<u32> looks_of_effects;
    looks_of_effects.clear();
    {
        ScopeLock guard(&decals.lock);
        for (const EffectDecal& decal : RImplementation.Effects.Decals())
            looks_of_effects.push_back(look_of(*decal.look));
    }
    for (;;)
    {
        ref_shader mark;
        {
            ScopeLock guard(&decals.lock);
            if (decals.looks.size() == decals.shaders.size())
                break;
            mark = decals.shaders[decals.looks.size()];
        }
        // Outside the lock: it loads the picture and compiles.
        decals.looks.push_back(make_look(mark));
    }

    const auto axis = [](const Fvector& world, float w) {
        Fvector v;
        Device.mView.transform_dir(v, world);
        v.div(world.square_magnitude());
        Fvector4 packed;
        packed.set(v.x, v.y, v.z, w);
        return packed;
    };
    const auto show = [&](const DecalBox& box, const float radius, const float strength, const DecalBlend& blend, DecalInstance& out) {
        Fvector centre;
        Device.mView.transform_tiny(centre, box.c);
        out.c.set(centre.x, centre.y, centre.z, strength);
        out.x = axis(box.x, blend.neutral);
        out.y = axis(box.y, blend.colour);
        out.z = axis(box.z, blend.alpha);
        return centre.z - radius <= VIEWPORT_NEAR * 4.f ? kFromInside : kFromOutside;
    };

    const std::span<const EffectDecal> of_effects = RImplementation.Effects.Decals();
    for (u32 i = 0; i < of_effects.size() && decals.seen.size() < g_mark_rules->of_effects; ++i)
    {
        const EffectDecal& decal = of_effects[i];
        const float face = decal.box.x.square_magnitude() + decal.box.y.square_magnitude();
        const float radius = _sqrt(face + decal.box.z.square_magnitude());
        Fvector centre = decal.box.c;
        const DecalLook& look = decals.looks[looks_of_effects[i]];
        if (!look.shader || face < smallest * eye.distance_to_sqr(decal.box.c) || !RImplementation.ViewBase.testSphere_dirty(centre, radius))
            continue;
        DecalInstance out;
        const u32 side = show(decal.box, radius, decal.strength, look.blend, out);
        out.part = decal.part;
        out.tint = decal.tint;
        decals.seen.emplace_back(looks_of_effects[i] * kGroups + side, out);
        ++stats.StaticWMCount;
    }

    ScopeLock guard(&decals.lock);
    decals.marks.remove_if([&](DecalMark& mark, const Fvector&) {
        DecalBox box = mark.box;
        bool shown = true;
        if (mark.body)
        {
            auto& body = *static_cast<CKinematics*>(const_cast<void*>(mark.body));
            shown = body.shown_frame == Device.dwFrame;
            if (shown)
            {
                Fmatrix skin;
                skin.mul_43(*mark.transform, mark.hold.pose([&](u16 bone) -> const Fmatrix& { return body.LL_GetTransform_R(bone); }));
                box = decal_carry(skin, box);
            }
        }
        const float face = box.x.square_magnitude() + box.y.square_magnitude();
        const float radius = _sqrt(face + box.z.square_magnitude());
        Fvector centre = box.c;
        shown = shown && RImplementation.ViewBase.testSphere_dirty(centre, radius);
        // The level's marks in the view hold longer.
        mark.life -= shown && !mark.body ? step * g_mark_rules->ageing_in_view : step;
        if (mark.life <= EPS)
            return true;
        if (!shown || mark.look >= decals.looks.size() || !decals.looks[mark.look].shader || face < smallest * eye.distance_to_sqr(box.c))
            return false;

        if (mark.pane == DecalPane::unknown)
            mark.pane = pane_of(mark.box);
        ++(mark.body ? stats.DynamicWMCount : stats.StaticWMCount);
        DecalInstance out;
        const u32 side = show(box, radius, std::min(mark.life / ps_r__WallmarkTTL, 1.f), decals.looks[mark.look].blend, out);
        decals.seen.emplace_back(mark.look * kGroups + (mark.body ? kSides : 0) + side, out);
        if (mark.pane == DecalPane::yes)
            decals.seen.emplace_back(mark.look * kGroups + kPaneGroup, out);
        return false;
    });
}
} // namespace

void da_decals_add(const ref_shader& look, const CDB::TRI& face, const Fvector* vertices, const Fvector& point, float size)
{
    if (point.distance_to_sqr(Device.vCameraPosition) > _sqr(g_mark_rules->level_reach))
        return;
    Fvector normal;
    normal.mknormal(vertices[face.verts[0]], vertices[face.verts[1]], vertices[face.verts[2]]);
    ScopeLock guard(&decals.lock);
    DecalMark mark;
    mark.box = decal_box(point, normal, size, random_turn());
    mark.life = ps_r__WallmarkTTL;
    mark.look = look_of(look);
    decals.marks.add(mark, point);
}

void da_decals_add(const ref_shader& look, CKinematics& body, const Fmatrix& transform, const Fvector& from,
    const Fvector& direction, float size)
{
    if (transform.c.distance_to_sqr(Device.vCameraPosition) > _sqr(g_mark_rules->body_reach))
        return;
    CKinematics::SkinHit hit;
    if (!body.PickSkin(transform, from, direction, hit))
        return;
    const auto matrix = [&](u16 bone) -> const Fmatrix& { return body.LL_GetTransform_R(bone); };
    DecalHold hold = hit.hold;
    Fmatrix pose = hold.pose(matrix);
    // Bones that stand against each other blend into a matrix that flattens the skin: the strongest holds alone.
    if (volume(pose) < g_mark_rules->flattened * volume(matrix(hold.bone[0])))
    {
        hold = {};
        hold.bone[0] = hit.hold.bone[0];
        hold.share[0] = 1.f;
        pose = matrix(hold.bone[0]);
    }
    Fmatrix to_skin;
    to_skin.invert(pose);

    // Between the face and the way the shot came, as the picture of a grazing one lies; flat on a pane.
    const bool pane = drawn_forward(*body.children[hit.child]);
    Fvector normal = hit.normal;
    if (!pane)
        normal.sub(hit.direction).normalize();
    const DecalBox box = decal_box(hit.point, normal, size * g_mark_rules->body_size, random_turn());
    const bool rests = pane && decal_rests(box, [&](const Fvector& start, const Fvector& way, float range) {
        Fvector at, along;
        transform.transform_tiny(at, start);
        transform.transform_dir(along, way);
        CKinematics::SkinHit under;
        return body.PickSkin(transform, at, along, under) && under.range <= range;
    });
    ScopeLock guard(&decals.lock);
    DecalMark mark;
    mark.box = decal_carry(to_skin, box);
    mark.pane = rests ? DecalPane::yes : DecalPane::no;
    mark.life = ps_r__WallmarkTTL;
    mark.look = look_of(look);
    mark.body = &body;
    mark.transform = &transform;
    mark.hold = hold;
    decals.marks.add(mark, mark.box.c);
    body.marked = true;
}

void da_decals_remove(CKinematics& body)
{
    if (!body.marked)
        return;
    body.marked = false;
    ScopeLock guard(&decals.lock);
    decals.marks.remove(&body);
}

void da_decals_remove(CKinematics& body, const BoneSet& gone)
{
    if (!body.marked)
        return;
    ScopeLock guard(&decals.lock);
    decals.marks.remove_if([&](const DecalMark& mark, const Fvector&) {
        const auto& share = mark.hold.share;
        return mark.body == &body &&
            gone.test(mark.hold.bone[std::max_element(std::begin(share), std::end(share)) - std::begin(share)]);
    });
}

void da_decals_remove(const Fbox& changed)
{
    ScopeLock guard(&decals.lock);
    decals.marks.remove_if([&](const DecalMark& mark, const Fvector& at) {
        if (mark.body || !changed.contains(at))
            return false;
        // From one end of the box to the other.
        const float depth = mark.box.z.magnitude();
        Fvector from, into;
        from.sub(mark.box.c, mark.box.z);
        into.div(mark.box.z, depth);
        return !g_pWorld->ObjectSpace.RayTest(from, into, depth * 2.f, collide::rqtStatic, nullptr, nullptr);
    });
}

void da_decals_clear()
{
    ScopeLock guard(&decals.lock);
    decals.marks.clear();
}

void da_decals_reset()
{
    ScopeLock guard(&decals.lock);
    decals.marks.clear();
    decals.shaders.clear();
    decals.looks.clear();
    if (decals.cube)
    {
        decals.cube.destroy();
        decals.vb.Release();
        decals.ib.Release();
    }
    _RELEASE(decals.srv);
    _RELEASE(decals.buf);
    decals.failed = false;
}

void da_decals_draw(CBackend& cmd_list)
{
    auto& stats = RImplementation.BasicStats;
    stats.StaticWMCount = 0;
    stats.DynamicWMCount = 0;
    stats.WMTriCount = 0;
    collect_decals();
    if (decals.seen.empty() || !ensure_decal_resources())
        return;

    // The instances of a group side by side.
    decals.ends.assign(decals.looks.size() * kGroups, 0);
    for (const auto& [group, instance] : decals.seen)
        ++decals.ends[group];
    std::partial_sum(decals.ends.begin(), decals.ends.end(), decals.ends.begin());
    decals.instances.resize(decals.seen.size());
    for (auto it = decals.seen.rbegin(); it != decals.seen.rend(); ++it)
        decals.instances[--decals.ends[it->first]] = it->second;
    const auto first = [&](u32 group) { return decals.ends[group]; };
    const auto last = [&](u32 group) { return group + 1 < decals.ends.size() ? decals.ends[group + 1] : u32(decals.instances.size()); };

    gvk::Context* ctx = HW.get_context(cmd_list.context_id);
    const gvk::Box box{ 0, 0, 0, u32(decals.instances.size() * sizeof(DecalInstance)), 1, 1 };
    ctx->UpdateSubresource(decals.buf, 0, &box, decals.instances.data(), 0, 0);
    cmd_list.set_Resource(gvk::Stage::VS, kSlot, decals.srv);
    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_xform_view(Device.mView);
    cmd_list.set_xform_project(da_jitter_project(Device.mProject));

    SceneTargets& target = *RImplementation.Target;
    for (u32 pass = 0; pass < (ps_r__wmark_gbuf ? kDecalPasses : 1); ++pass)
    {
        target.phase_decals(cmd_list, pass == kSurface);
        for (u32 group = 0; group < u32(decals.ends.size()); ++group)
        {
            const u32 count = last(group) - first(group);
            const u32 part = group % kGroups;
            const bool pane = part == kPaneGroup;
            // A pane's mark changes the albedo alone: the normal and the gloss there are those of what lies behind it.
            if (!count || (pane && pass != kAlbedo))
                continue;
            const DecalLook& look = decals.looks[group / kGroups];
            const u32 element = pane ? kPaneElement : pass * kSides + part % kSides;
            const u32 faces = pane ? kPaneFaces : kBoxFaces;
            if (pass == kAlbedo)
                stats.WMTriCount += count * faces;
            cmd_list.set_Element(look.shader->E[element]);
            if (pass == kSurface)
                target.phase_decals_masks(cmd_list);
            // The level's marks on the level, a body's on models alone; grass takes blood. Through a pane anything is seen
            // but the sky, whose albedo nothing reads.
            const u32 surface = part >= kSides && !pane ? k_stencil_model : k_stencil_level;
            cmd_list.set_Stencil(TRUE, pane ? gvk::CMP_LESSEQUAL : gvk::CMP_EQUAL, surface, k_stencil_surface, 0x00);
            cmd_list.set_Geometry(decals.cube);
            cmd_list.set_c(look.first[element], float(first(group)), pane ? 0.f : 1.f, 0.f, 0.f);
            cmd_list.RenderInstanced(
                gvk::PT_TRIANGLELIST, decals.vb.First(), 0, 8, decals.ib.First() + (pane ? kPaneIndex : 0), faces, count);

            if (!look.blood || pass != kAlbedo || part >= kSides)
                continue;
            // The box that grows over the grass may hold the eye whatever the box of the mark does.
            constexpr u32 over = kAlbedo * kSides + kFromInside;
            cmd_list.set_Element(look.shader->E[over]);
            cmd_list.set_Stencil(TRUE, gvk::CMP_EQUAL, k_stencil_grass, k_stencil_surface, 0x00);
            cmd_list.set_Geometry(decals.cube);
            cmd_list.set_c(look.first[over], float(first(group)), 1.f, g_mark_rules->blood_on_grass, 0.f);
            cmd_list.RenderInstanced(gvk::PT_TRIANGLELIST, decals.vb.First(), 0, 8, decals.ib.First(), kBoxFaces, count);
        }
    }
}
} // namespace xray::render
