// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The impostors (da_impostors.h).
#include "stdafx.h"
#include "da_impostors.h"

#include "FSkinned.h"
#include "ModelPool.h"
#include "R_Backend_draws.h"
#include "da_texture_stream.h"
#include "xrRender_console.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"

namespace xray::render
{
namespace
{
// configs\engine\impostors.ltx
struct ImpostorRules
{
    u32 fewest_triangles;
    float asked_at, stands_to;
    u32 other_view_frames, given_away_frames, closed_frames;

    void Read(const Tuning::Section& in)
    {
        in(fewest_triangles, "fewest_triangles");
        in(asked_at, "asked_at", 1.f);
        in(stands_to, "stands_to", 1.f);
        in(other_view_frames, "other_view_frames");
        in(given_away_frames, "given_away_frames", 1);
        in(closed_frames, "closed_frames");
    }
};
const Tuning::Table<ImpostorRules> g_rules{"engine_impostors"};

// The sheet's texels along one of the atlas's; the sheet's side.
constexpr u32 kSheetFiner = 2, kSheetSide = DA_IMPOSTOR_GRID * DA_IMPOSTOR_VIEW * kSheetFiner;
// How far before the eye the model stands on the sheet, in halves of a picture: the reliefs of its materials lie flat.
constexpr float kSheetAway = 500.f;

struct ImpostorCorner
{
    Fvector4 middle; // w the radius
    Fvector4 reach; // half the box; w the place, a shell's DA_IMPOSTOR_PLACES more
};

struct ImpostorAtlas
{
    ref_rt base, form, word;
    gvk::RenderTargetView* levels[3][DA_IMPOSTOR_LEVELS]{};
    ref_rt sheet_position, sheet_colour, sheet_depth;
    ref_shader card, bake;
    gvk::Buffer* corners{};
    gvk::Buffer* indices{};
    ref_geom geometry;

    ImpostorPlaces places;
    xr_vector<ModelBase*> asked;
    xr_vector<Impostor*> ready;
    u32 taken{}, gone{};
};
ImpostorAtlas g_impostors;

void impostors_close()
{
    ImpostorAtlas& g = g_impostors;
    for (Impostor* of : g.ready)
        of->state.store(Impostor::Known, std::memory_order_release);
    g.ready.clear();
    g.places = {};
    for (auto& of : g.levels)
        for (gvk::RenderTargetView*& level : of)
            _RELEASE(level);
    g.base.destroy();
    g.form.destroy();
    g.word.destroy();
    g.sheet_position.destroy();
    g.sheet_colour.destroy();
    g.sheet_depth.destroy();
}

void impostors_open()
{
    ImpostorAtlas& g = g_impostors;
    if (g.base)
        return;

    Flags32 chain;
    chain.assign(CRT::CreateMips | (DA_IMPOSTOR_LEVELS << CRT::MipsShift));
    g.base.create("$user$da_impostor_base", DA_IMPOSTOR_SIDE, DA_IMPOSTOR_SIDE, gvk::FMT_A8R8G8B8, 1, chain);
    g.form.create("$user$da_impostor_form", DA_IMPOSTOR_SIDE, DA_IMPOSTOR_SIDE, gvk::FMT_A8R8G8B8, 1, chain);
    g.word.create("$user$da_impostor_word", DA_IMPOSTOR_SIDE, DA_IMPOSTOR_SIDE, gvk::FMT_L8, 1, chain);
    g.sheet_position.create("$user$da_impostor_position", kSheetSide, kSheetSide, gvk::FMT_A16B16G16R16F);
    g.sheet_colour.create("$user$da_impostor_colour", kSheetSide, kSheetSide, gvk::FMT_A8R8G8B8);
    g.sheet_depth.create("$user$da_impostor_depth", kSheetSide, kSheetSide, gvk::FMT_D24S8);
    const ref_rt* const atlas[]{&g.base, &g.form, &g.word};
    for (u32 of = 0; of < 3; ++of)
    {
        gvk::Texture2D* const surface = (*atlas[of])->pSurface;
        gvk::Texture2DDesc desc{};
        surface->GetDesc(&desc);
        for (u32 level = 0; level < DA_IMPOSTOR_LEVELS; ++level)
        {
            gvk::RenderTargetViewDesc view{};
            view.Format = desc.Format;
            view.ViewDimension = gvk::RTV_DIMENSION_TEXTURE2D;
            view.Texture2D.MipSlice = level;
            R_CHK(HW.pDevice->CreateRenderTargetView(surface, &view, &g.levels[of][level]));
        }
    }
    if (g.geometry)
        return;

    // A card is four vertices of its place, all the same: the shader tells the corners by their numbers.
    gvk::BufferDesc desc{};
    desc.ByteWidth = u32(DA_IMPOSTOR_PLACES * 4 * sizeof(ImpostorCorner));
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_VERTEX_BUFFER;
    R_CHK(HW.pDevice->CreateBuffer(&desc, nullptr, &g.corners));
    constexpr u16 order[]{0, 1, 2, 2, 1, 3};
    desc.ByteWidth = u32(sizeof(order));
    desc.Usage = gvk::USAGE_IMMUTABLE;
    desc.BindFlags = gvk::BIND_INDEX_BUFFER;
    const gvk::SubresourceData data{order, 0, 0};
    R_CHK(HW.pDevice->CreateBuffer(&desc, &data, &g.indices));
    const VertexElement elements[]{
        {0, 0, gvk::DECLTYPE_FLOAT4, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0},
        {0, 16, gvk::DECLTYPE_FLOAT4, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_TEXCOORD, 0},
        gvk::DECL_END()};
    g.geometry.create(elements, g.corners, g.indices);
    g.card.create("da_impostor");
    g.bake.create("da_impostor_bake");
}

// Whether the pictures would show all of a surface: it is drawn in one pass into the G-buffer and into the shadow maps.
bool impostor_shows(const ref_shader& shader)
{
    if (!shader)
        return false;
    const ShaderElement* const seen = shader->E[SE_R2_NORMAL_LQ]._get();
    const ShaderElement* const casts = shader->E[SE_R2_SHADOW]._get();
    const ShaderElement* const special = shader->E[4]._get();
    return seen && casts && seen->passes.size() == 1 && seen->flags.iPriority / 2 == 0 && !seen->flags.bStrictB2F &&
        !seen->flags.bEmissive && !seen->flags.bWmark && !(special && special->flags.bDistort);
}

// What the model is from afar, told once by its coarsest levels.
Impostor::State impostor_weigh(const CKinematics& model, Impostor& of)
{
    u32 triangles = 0;
    bool settled = true;
    for (const CRenderVisual* child : model.children)
    {
        if (!impostor_shows(child->shader))
            return Impostor::Refused;
        VisualDraw far_away;
        settled &= static_cast<const CSkeletonX_ST*>(child)->coarsest(far_away);
        triangles += far_away.primitive_count;
    }
    if (triangles < g_rules->fewest_triangles)
        return Impostor::Refused;
    if (!settled)
        return Impostor::Unknown;

    xr_vector<ImpostorHull> hulls;
    for (const CRenderVisual* child : model.children)
        hulls.push_back(static_cast<const CSkeletonX_ST*>(child)->hull());
    of.shape = impostor_shape(impostor_join(hulls));
    of.parts = u32(model.children.size());
    return Impostor::Known;
}

// The size of a picture of the model on the screen in shares of the picture's own: at one its texels are the screen's.
float impostor_size(const ImpostorShape& shape, const Fmatrix& place, const Fvector& centre)
{
    const float scale = _sqrt(std::max({place.i.square_magnitude(), place.j.square_magnitude(), place.k.square_magnitude()}));
    return da_screen_pixels(shape.extent() * scale, Device.vCameraPosition.distance_to_sqr(centre)) /
        float(impostor_sheet(shape.shell).side);
}

// Whether every surface of the model is what it will be: a picture lasts.
bool impostor_textures_there(const CKinematics& model, const Fvector& centre)
{
    const float distance_sq = Device.vCameraPosition.distance_to_sqr(centre);
    return std::all_of(model.children.begin(), model.children.end(), [&](const CRenderVisual* part) {
        return da_texture_stream_there(*part->shader, part->vis.sphere.R, centre, distance_sq, true) &&
            !da_texture_stream_comes(*part->shader);
    });
}

// The frame's targets and transforms as the scene has them, when the pictures are taken.
class ImpostorSitting
{
    CBackend& m_cmd;
    Fmatrix m_world, m_view, m_project;

public:
    explicit ImpostorSitting(CBackend& cmd)
        : m_cmd(cmd), m_world(cmd.get_xform_world()), m_view(cmd.get_xform_view()), m_project(cmd.get_xform_project())
    {
    }
    ~ImpostorSitting()
    {
        m_cmd.set_xform_world(m_world);
        m_cmd.set_xform_view(m_view);
        m_cmd.set_xform_project(m_project);
        m_cmd.set_CullMode(CULL_CCW);
        RImplementation.Target->u_setrt_scene_base(m_cmd);
        RImplementation.rmNormal(m_cmd);
    }
    ImpostorSitting(const ImpostorSitting&) = delete;
    ImpostorSitting& operator=(const ImpostorSitting&) = delete;
};

// The model turned to face a picture's eye and moved to the picture's place on the sheet: a picture is two units wide.
Fmatrix impostor_pose(const ImpostorShape& shape, const ImpostorSheet& sheet, int picture)
{
    const int column = picture % sheet.columns, row = picture / sheet.columns;
    Fvector way, right;
    if (shape.shell)
        da_impostor_wall(picture, way.x, way.y, way.z);
    else
        da_impostor_way(column, row, way.x, way.y, way.z);
    da_impostor_right(way.x, way.y, way.z, right.x, right.y, right.z);
    Fvector top;
    top.crossproduct(right, way);

    const float unit = 1.f / shape.extent();
    const Fvector middle{shape.middle[0], shape.middle[1], shape.middle[2]};
    Fmatrix pose;
    pose.identity();
    pose.i.set(right.x * unit, top.x * unit, -way.x * unit);
    pose.j.set(right.y * unit, top.y * unit, -way.y * unit);
    pose.k.set(right.z * unit, top.z * unit, -way.z * unit);
    pose.c.set(2.f * float(column) - middle.dotproduct(right) * unit, -2.f * float(row) - middle.dotproduct(top) * unit,
        kSheetAway + middle.dotproduct(way) * unit);
    return pose;
}

// The model by its own shaders on the sheet, a dry thing: its light is the card's to give.
void impostor_draw_sheet(CBackend& cmd, const CKinematics& model, const ImpostorShape& shape, const ImpostorSheet& sheet)
{
    ImpostorAtlas& g = g_impostors;
    gvk::DepthStencilView* const depth = g.sheet_depth->pZRT[cmd.context_id];
    RImplementation.Target->u_setrt(
        cmd, kSheetSide, kSheetSide, g.sheet_position->pRT, g.sheet_colour->pRT, nullptr, depth);
    cmd.ClearZB(depth, 1.f, 0);
    const float picture = float(sheet.side * kSheetFiner);
    cmd.SetViewport({0.f, 0.f, float(sheet.columns) * picture, float(sheet.rows) * picture, 0.f, 1.f});
    cmd.set_CullMode(CULL_CCW);

    const float across = 1.f / float(sheet.columns), down = 1.f / float(sheet.rows);
    Fmatrix project;
    project.identity();
    project.i.x = across;
    project.j.y = down;
    project.k.z = 0.5f;
    project.c.set(across - 1.f, 1.f - down, 0.5f - 0.5f * kSheetAway);
    cmd.set_xform_view(Fidentity);
    cmd.set_xform_project(project);
    cmd.o_hemi = cmd.o_sun = 1.f;
    cmd.o_wet = 0.f;
    std::fill(std::begin(cmd.o_hemi_cube), std::end(cmd.o_hemi_cube), 1.f);

    xr_vector<Fmatrix> poses;
    const int pictures = shape.shell ? DA_IMPOSTOR_WALLS : DA_IMPOSTOR_GRID * DA_IMPOSTOR_GRID;
    for (int picture_no = 0; picture_no < pictures; ++picture_no)
        poses.push_back(impostor_pose(shape, sheet, picture_no));
    for (CRenderVisual* child : model.children)
    {
        VisualDraw draw;
        static_cast<const CSkeletonX_ST*>(child)->coarsest(draw);
        cmd.set_Element(child->shader->E[SE_R2_NORMAL_LQ]);
        cmd.apply_lmaterial();
        cmd.LOD.set_LOD(0.f);
        cmd.set_Geometry(draw.geometry);
        const HeldDraws held(cmd.draws);
        for (const Fmatrix& pose : poses)
        {
            cmd.set_xform_world(pose);
            cmd.Render(
                gvk::PT_TRIANGLELIST, draw.base_vertex, 0, draw.vertex_count, draw.start_index, draw.primitive_count);
        }
    }
}

// The levels of its place in the atlas, each from the sheet.
void impostor_fill_place(CBackend& cmd, const ImpostorSheet& sheet, int place)
{
    ImpostorAtlas& g = g_impostors;
    cmd.set_CullMode(CULL_NONE);
    for (u32 level = 0; level < DA_IMPOSTOR_LEVELS; ++level)
    {
        const u32 side = DA_IMPOSTOR_SIDE >> level;
        const float x = float(u32(da_impostor_column(place) * DA_IMPOSTOR_PLACE_W) >> level);
        const float y = float(u32(da_impostor_row(place) * DA_IMPOSTOR_PLACE_H) >> level);
        RImplementation.Target->u_setrt(
            cmd, side, side, g.levels[0][level], g.levels[1][level], g.levels[2][level], nullptr);
        cmd.SetViewport({x, y, float(u32(sheet.columns * sheet.side) >> level), float(u32(sheet.rows * sheet.side) >> level),
            0.f, 1.f});
        cmd.set_Element(g.bake->E[0]);
        cmd.set_c("da_impostor_sheet", x, y, float(kSheetFiner << level), float(sheet.side * kSheetFiner));
        cmd.set_Geometry(g.geometry);
        cmd.Render(gvk::PT_TRIANGLELIST, 0, 0, 4, 0, 2);
    }
}

// A place for the pictures, for which the longest unused ones go.
int impostor_find_place(bool shell)
{
    ImpostorAtlas& g = g_impostors;
    for (;;)
    {
        const int place = g.places.take(!shell);
        if (place >= 0)
            return place;
        const auto oldest = std::min_element(g.ready.begin(), g.ready.end(),
            [](const Impostor* a, const Impostor* b) { return a->used.load() < b->used.load(); });
        if (oldest == g.ready.end() || Device.dwFrame - (*oldest)->used.load() < g_rules->given_away_frames)
            return -1;
        da_impostors_forget(**oldest);
        ++g.gone;
    }
}

void impostor_take_pictures(CBackend& cmd, const CKinematics& model, Impostor& of)
{
    GPU_MARK(da_impostor);
    const ImpostorShape& shape = of.shape;
    const ImpostorSheet sheet = impostor_sheet(shape.shell);
    {
        const ImpostorSitting sitting(cmd);
        impostor_draw_sheet(cmd, model, shape, sheet);
        impostor_fill_place(cmd, sheet, of.place);
    }
    ImpostorCorner corner;
    corner.middle.set(shape.middle[0], shape.middle[1], shape.middle[2], shape.radius);
    corner.reach.set(shape.half[0], shape.half[1], shape.half[2],
        float(of.place + (shape.shell ? DA_IMPOSTOR_PLACES : 0)));
    const ImpostorCorner corners[]{corner, corner, corner, corner};
    constexpr u32 size = u32(sizeof(corners));
    const u32 at = u32(of.place) * size;
    const gvk::Box box{at, 0, 0, at + size, 1, 1};
    HW.get_context(cmd.context_id)->UpdateSubresource(g_impostors.corners, 0, &box, corners, 0, 0);
}
} // namespace

std::unique_ptr<Impostor> da_impostor_begin(CRenderVisual* visual)
{
    CKinematics* const model = PCKinematics(visual);
    if (!model || model->m_lod || model->children.empty())
        return nullptr;
    if (const CInifile* told = model->LL_UserData();
        told && told->line_exist("lod", "impostor") && !told->r_bool("lod", "impostor"))
        return nullptr;
    const CSkeletonX* first = nullptr;
    for (CRenderVisual* child : model->children)
    {
        const CSkeletonX* const part = child->Type == MT_SKELETON_GEOMDEF_ST ? skeleton_part(child) : nullptr;
        if (!part || !part->rigid() || (first && first->rigid_bone() != part->rigid_bone()))
            return nullptr;
        first = part;
    }
    return std::make_unique<Impostor>();
}

ImpostorCard::ImpostorCard(const CRenderVisual& model, CSkeletonX& part, const Impostor& of) : m_part(part), m_of(of)
{
    Type = MT_NORMAL;
    vis.box = model.vis.box;
    vis.sphere = model.vis.sphere;
    vis.rest = true; // the mesh keeps the other pixels while the two cross over
    shader = g_impostors.card;
}

void ImpostorCard::Render(CBackend& cmd, float, bool)
{
    m_part.set_rigid_world(cmd);
    cmd.set_Geometry(g_impostors.geometry);
    cmd.Render(gvk::PT_TRIANGLELIST, u32(m_of.place) * 4, 0, 4, 0, 2);
}

ImpostorCard* da_impostor_card(CKinematics& model, const Fmatrix& place, const Fvector& centre, bool main_view)
{
    if (!model.base || !model.base->impostor || model.torn())
        return nullptr;
    Impostor& of = *model.base->impostor;
    Impostor::State state = of.state.load(std::memory_order_acquire);
    if (state == Impostor::Unknown && main_view)
    {
        state = impostor_weigh(static_cast<const CKinematics&>(*model.base->visual), of);
        of.state.store(state, std::memory_order_release);
    }
    // One with a hidden bone, or one that fades away, is its mesh.
    if (state == Impostor::Unknown || state == Impostor::Refused || model.children.size() != of.parts || model.vis.share < 1.f)
        return nullptr;
    ImpostorCard* card = model.impostor_card.load(std::memory_order_acquire);
    const u32 frame = Device.dwFrame;

    if (!main_view)
    {
        if (state != Impostor::Ready || !card || frame - of.used.load() > g_rules->other_view_frames)
            return nullptr;
        if (frame - card->judged.load() <= 2 ? !card->stands.load() : impostor_size(of.shape, place, centre) > 1.f)
            return nullptr;
        of.used = frame;
        return card;
    }

    // The pictures are asked for before the card takes over.
    const float size = impostor_size(of.shape, place, centre);
    if (size > g_rules->asked_at)
        return nullptr;
    if ((state == Impostor::Known || (state == Impostor::Ready && of.stale)) && impostor_textures_there(model, centre))
    {
        g_impostors.asked.push_back(model.base);
        of.stale = false;
        if (state == Impostor::Known)
            of.state.store(Impostor::Asked, std::memory_order_release);
    }
    // (The first pictures of all make the cards' shader.)
    if (!g_impostors.card)
        return nullptr;
    if (!card)
    {
        card = xr_new<ImpostorCard>(model, *skeleton_part(model.children.front()), of);
        model.impostor_card.store(card, std::memory_order_release);
    }
    // (One that stands is let grow a little.)
    card->stands = state == Impostor::Ready && size <= (card->stands.load() ? g_rules->stands_to : 1.f);
    card->judged = frame;
    of.used = frame;
    return card;
}

void da_impostors_frame(CBackend& cmd)
{
    ImpostorAtlas& g = g_impostors;
    if (g.asked.empty())
    {
        // Nobody has been far enough away from anything for a while: its memory is worth more.
        if (g.base && !(Device.dwFrame % 256) &&
            std::all_of(g.ready.begin(), g.ready.end(),
                [](const Impostor* of) { return Device.dwFrame - of->used.load() > g_rules->closed_frames; }))
            impostors_close();
        return;
    }
    ModelBase& base = *g.asked.front();
    Impostor& of = *base.impostor;
    g.asked.erase(g.asked.begin());
    impostors_open();
    const bool again = of.state.load() == Impostor::Ready;
    if (!again)
        of.place = impostor_find_place(of.shape.shell);
    if (of.place < 0)
    {
        // (Whoever still needs it asks again.)
        of.state.store(Impostor::Known, std::memory_order_release);
        return;
    }
    const CGpuTimerScope gpu_prep(CGpuTimers::Prep);
    impostor_take_pictures(cmd, static_cast<const CKinematics&>(*base.visual), of);
    if (!again)
        g.ready.push_back(&of);
    ++g.taken;
    of.used = Device.dwFrame;
    of.state.store(Impostor::Ready, std::memory_order_release);
}

void da_impostors_forget(Impostor& of)
{
    ImpostorAtlas& g = g_impostors;
    switch (of.state.load())
    {
    case Impostor::Asked: break;
    case Impostor::Ready:
        std::erase(g.ready, &of);
        g.places.give(of.place, !of.shape.shell);
        break;
    default: return;
    }
    std::erase_if(g.asked, [&of](const ModelBase* base) { return base->impostor.get() == &of; });
    of.place = -1;
    of.state.store(Impostor::Known, std::memory_order_release);
}

void da_impostors_season()
{
    ImpostorAtlas& g = g_impostors;
    for (const ModelBase* const base : std::exchange(g.asked, {}))
        if (Impostor& of = *base->impostor; of.state.load() == Impostor::Asked)
            of.state.store(Impostor::Known, std::memory_order_release);
    for (Impostor* const of : g.ready)
        of->stale = true;
}

void da_impostors_destroy()
{
    impostors_close();
    ImpostorAtlas& g = g_impostors;
    g.asked.clear();
    g.card.destroy();
    g.bake.destroy();
    g.geometry.destroy();
    _RELEASE(g.corners);
    _RELEASE(g.indices);
}

void da_impostors_stats()
{
    const ImpostorAtlas& g = g_impostors;
    const auto shells = std::count_if(g.ready.begin(), g.ready.end(), [](const Impostor* of) { return of->shape.shell; });
    const auto drawn = std::count_if(
        g.ready.begin(), g.ready.end(), [](const Impostor* of) { return Device.dwFrame - of->used.load() <= 2; });
    Msg("* [impostors] the atlas %s: %d of %d places, %zu models (%zu shells), %zu of them near or drawn; %zu wait; %u taken, "
        "%u gave their place away",
        g.base ? "open" : "closed", g.places.taken(), DA_IMPOSTOR_PLACES, g.ready.size(), size_t(shells), size_t(drawn),
        g.asked.size(), g.taken, g.gone);
    for (const Impostor* of : g.ready)
    {
        const ImpostorShape& s = of->shape;
        Msg("* [impostors]   place %d: %s, %.2f x %.2f x %.2f m, last used %u frames ago", of->place,
            s.shell ? "a shell" : "views", 2.f * s.half[0], 2.f * s.half[1], 2.f * s.half[2], Device.dwFrame - of->used.load());
    }
}
} // namespace xray::render
