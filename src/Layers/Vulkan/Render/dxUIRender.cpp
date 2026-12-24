#include "stdafx.h"
#include "dxUIRender.h"

#include "dxUIShader.h"
#include "da_item_pictures.h"
#include "xrEngine/da_media.h"

namespace xray::render
{
dxUIRender UIRenderImpl;

namespace
{
// xms_ui_shape.vs: the position, the fill, the border's colour, then what the shader computes the shape from.
struct ShapeVertex
{
    Fvector4 p;
    u32 fill, line;
    Fvector4 at;     // from the centre, half the size
    Fvector2 corner; // the radius, the border
    Fvector4 mode;
};
constexpr u32 kShapeFormat = gvk::FVF_XYZRHW | gvk::FVF_DIFFUSE | gvk::FVF_SPECULAR | gvk::FVF_TEX3 |
    gvk::FVF_TEXCOORDSIZE4(0) | gvk::FVF_TEXCOORDSIZE2(1) | gvk::FVF_TEXCOORDSIZE4(2);

// The quads one call of the shared index buffer reaches (CRenderBase::CreateQuadIB).
constexpr u32 kQuadsACall = 4 * 1024;

// The vertex shaders of the interface that put a corner where it is given and nowhere else.
bool keeps_corners(const SPass& pass)
{
    if ((pass.gs && pass.gs->sh) || (pass.hs && pass.hs->sh) || (pass.ds && pass.ds->sh) || !pass.vs || !pass.vs->source)
        return false;
    for (const pcstr name : {"stub_notransform_t", "stub_notransform_t_m2", "stub_notransform_t_m4", "hud_crosshair",
             "xms_ui_shape"})
        if (!xr_strcmp(pass.vs->source, name))
            return true;
    return false;
}

const shared_str& rect_name()
{
    static const shared_str name("xms_ui_rect");
    return name;
}

const shared_str& uv_name()
{
    static const shared_str name("xms_ui_uv");
    return name;
}

FVF::TL* write(FVF::TL* to, const UIVertex* from, u32 count)
{
    for (const UIVertex* end = from + count; from != end; ++from, ++to)
        to->set(from->x, from->y, from->color, from->u, from->v);
    return to;
}

FVF::LIT* write(FVF::LIT* to, const UIVertex* from, u32 count)
{
    static_assert(sizeof(FVF::LIT) == sizeof(UIVertex) && offsetof(FVF::LIT, color) == offsetof(UIVertex, color) &&
        offsetof(FVF::LIT, t) == offsetof(UIVertex, u));
    CopyMemory(to, from, sizeof(UIVertex) * count);
    return to + count;
}

ShapeVertex* write(ShapeVertex* to, const UIShapeQuad* from, u32 count)
{
    for (const UIShapeQuad* end = from + count; from != end; ++from)
    {
        const UIShapeQuad& s = *from;
        const float x = s.half_x + s.margin, y = s.half_y + s.margin;
        for (const auto& [side, level] : {std::pair{-x, y}, std::pair{-x, -y}, std::pair{x, y}, std::pair{x, -y}})
        {
            // Half a pixel back, which the vertex shader adds again: a pixel's middle reads x + 0.5 of `at`.
            to->p.set(s.x + side - 0.5f, s.y + level - 0.5f, .0001f, .9999f);
            to->fill = s.fill;
            to->line = s.line;
            to->at.set(side, level, s.half_x, s.half_y);
            to->corner.set(s.radius, s.border);
            to->mode.set(s.mode[0], s.mode[1], s.mode[2], s.mode[3]);
            ++to;
        }
    }
    return to;
}
} // namespace

void dxUIRender::CreateUIGeom()
{
    hGeom_TL.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    hGeom_LIT.create(FVF::F_LIT, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    hGeom_Shape.create(kShapeFormat, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    VERIFY(hGeom_Shape.stride() == sizeof(ShapeVertex));
}

void dxUIRender::DestroyUIGeom()
{
    m_list.Clear();
    m_states.clear();
    m_studied = nullptr;
    for (Pages& pages : m_pages)
    {
        pages.texture = nullptr;
        _RELEASE(pages.surface);
    }
    m_pages.clear();
    hGeom_TL = nullptr;
    hGeom_LIT = nullptr;
    hGeom_Shape = nullptr;
}

void dxUIRender::SetScissor(const Irect* rect)
{
    m_clipped = rect != nullptr;
    if (rect)
        m_scissor = *rect;
}

void dxUIRender::SetWorld(const Fmatrix& M)
{
    m_planes.push_back({M, RCache.get_xform_view(), RCache.get_xform_project()});
}

LPCSTR dxUIRender::UpdateShaderName(LPCSTR tex_name, LPCSTR sh_name)
{
    // A Theora frame arrives as YUV and the movie shader turns it to colour; a GIF or another video a
    // mod put in its place under the same name arrives as colour already.
    string_path buff;
    if (da_media_resolve(tex_name, buff) == DaMediaKind::Theora)
        return "hud" DELIMITER "movie";
    else
        return sh_name;
}

void dxUIRender::Study(const ref_shader& shader)
{
    if (m_studied == shader)
        return;
    m_studied = shader;
    const SPass& pass = *shader->E[0]->passes[0];
    m_in_place = keeps_corners(pass);
    m_windowed = pass.constants && (pass.constants->get(rect_name()) || pass.constants->get(uv_name()));
}

void dxUIRender::Record(
    const ref_shader& shader, UIDrawList::Key key, const UIDrawList::Bounds& bounds, u32 first, u32 count)
{
    key.shader = shader._get();
    key.alone = m_windowed;
    const u32 run = m_list.Add(key, bounds, first, count);
    if (run == m_states.size())
        m_states.push_back({shader, g_da_ui_shader.rect, g_da_ui_shader.uv});
}

void dxUIRender::DrawVertices(
    const ref_shader& shader, std::span<const UIVertex> vertices, UIDrawList::Kind kind, ePointType type)
{
    VERIFY(shader);
    if (vertices.empty())
        return;
    Study(shader);

    UIDrawList::Key key;
    key.kind = kind;
    UIDrawList::Bounds bounds = UIDrawList::Bounds::all();
    if (type == pttLIT)
    {
        VERIFY(!m_planes.empty());
        key.world = u32(m_planes.size());
    }
    else if (m_in_place)
    {
        // The vertex shader adds half a pixel; a line covers the pixels beside it.
        const float grow = kind == UIDrawList::Kind::Lines ? 1.f : 0.f;
        bounds = UIDrawList::Bounds::none();
        for (const UIVertex& v : vertices)
            bounds.add(v.x + 0.5f - grow, v.y + 0.5f - grow, v.x + 0.5f + grow, v.y + 0.5f + grow);
    }
    if (m_clipped)
    {
        const UIDrawList::Cut cut = UIDrawList::Clip(bounds, m_scissor);
        if (cut == UIDrawList::Cut::Nothing)
            return;
        if (cut == UIDrawList::Cut::Part)
        {
            key.clipped = true;
            key.scissor = m_scissor;
        }
    }

    const u32 first = u32(m_vertices.size());
    m_vertices.insert(m_vertices.end(), vertices.begin(), vertices.end());
    Record(shader, key, bounds, first, u32(vertices.size()));
}

void dxUIRender::DrawQuads(IUIShader& shader, std::span<const UIVertex> corners, ePointType type)
{
    VERIFY(corners.size() % 4 == 0);
    DrawVertices(static_cast<dxUIShader&>(shader).hShader, corners, UIDrawList::Kind::Quads, type);
}

void dxUIRender::DrawLines(IUIShader& shader, std::span<const UIVertex> ends, ePointType type)
{
    VERIFY(ends.size() % 2 == 0);
    DrawVertices(static_cast<dxUIShader&>(shader).hShader, ends, UIDrawList::Kind::Lines, type);
}

void dxUIRender::DrawShapes(IUIShader& shader, std::span<const UIShapeQuad> shapes)
{
    const ref_shader& own = static_cast<dxUIShader&>(shader).hShader;
    VERIFY(own);
    Study(own);

    // Each on its own: a list of them may lie half inside the scissor.
    for (const UIShapeQuad& s : shapes)
    {
        const float x = s.half_x + s.margin, y = s.half_y + s.margin;
        const UIDrawList::Bounds bounds{s.x - x, s.y - y, s.x + x, s.y + y};
        UIDrawList::Key key;
        key.kind = UIDrawList::Kind::Shapes;
        if (m_clipped)
        {
            const UIDrawList::Cut cut = UIDrawList::Clip(bounds, m_scissor);
            if (cut == UIDrawList::Cut::Nothing)
                continue;
            if (cut == UIDrawList::Cut::Part)
            {
                key.clipped = true;
                key.scissor = m_scissor;
            }
        }
        m_shapes.push_back(s);
        Record(own, key, bounds, u32(m_shapes.size() - 1), 1);
    }
}

bool dxUIRender::DrawModelPicture(const UIModelPicture& model, const Irect& rect, bool upright, u32 color)
{
    const u32 w = u32(std::max(rect.width(), 0)), h = u32(std::max(rect.height(), 0));
    const ref_shader* shader = upright ? da_item_picture(model, h, w) : da_item_picture(model, w, h);
    if (!shader)
        return false;

    const float x1 = float(rect.x1) - 0.5f, y1 = float(rect.y1) - 0.5f;
    const float x2 = float(rect.x2) - 0.5f, y2 = float(rect.y2) - 0.5f;
    const UIVertex across[4] = {{x1, y2, 0.f, color, 0.f, 1.f}, {x1, y1, 0.f, color, 0.f, 0.f},
        {x2, y2, 0.f, color, 1.f, 1.f}, {x2, y1, 0.f, color, 1.f, 0.f}};
    // The picture's left top lies at the rectangle's left bottom.
    const UIVertex turned[4] = {{x1, y2, 0.f, color, 0.f, 0.f}, {x1, y1, 0.f, color, 1.f, 0.f},
        {x2, y2, 0.f, color, 0.f, 1.f}, {x2, y1, 0.f, color, 1.f, 1.f}};
    DrawVertices(*shader, upright ? turned : across, UIDrawList::Kind::Quads, pttTL);
    return true;
}

bool dxUIRender::MakePages(pcstr name, u32 side, u32 count)
{
    VERIFY(count > 1);
    auto it = std::find_if(m_pages.begin(), m_pages.end(), [name](const Pages& pages) { return pages.name == name; });
    if (it == m_pages.end())
    {
        it = m_pages.emplace(m_pages.end());
        it->name = name;
        it->texture.create(name);
    }

    gvk::Texture2DDesc desc{};
    desc.Width = desc.Height = side;
    desc.MipLevels = 1;
    desc.ArraySize = count;
    desc.Format = gvk::FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
    gvk::Texture2D* surface{};
    if (FAILED(HW.pDevice->CreateTexture2D(&desc, nullptr, &surface)))
    {
        Msg("! [ui] no memory for %u pages of [%s]", count, name);
        return false;
    }
    for (u32 page = 0; page < std::min(it->count, count); ++page)
        HW.get_context(CHW::IMM_CTX_ID)->CopySubresourceRegion(surface, page, 0, 0, 0, it->surface, page, nullptr);
    _RELEASE(it->surface);
    it->surface = surface;
    it->count = count;
    it->texture->surface_set(surface);
    return true;
}

void dxUIRender::UpdatePage(pcstr name, u32 page, const Irect& rect, std::span<const u32> texels)
{
    VERIFY(texels.size() == size_t(rect.width()) * rect.height());
    const auto it = std::find_if(m_pages.begin(), m_pages.end(), [name](const Pages& pages) { return pages.name == name; });
    if (it == m_pages.end() || page >= it->count)
        return;
    const gvk::Box box{u32(rect.x1), u32(rect.y1), 0, u32(rect.x2), u32(rect.y2), 1};
    HW.get_context(CHW::IMM_CTX_ID)->UpdateSubresource(it->surface, page, &box, texels.data(), rect.width() * sizeof(u32), 0);
}

void dxUIRender::DrawRun(const UIDrawList::Run& run)
{
    // Copies the run's elements into the stream, as many a call as one call draws.
    const auto draw = [&run, this]<class Vertex, class Element>(
                          ref_geom& geom, const Element* elements, u32 vertices_an_element, u32 elements_a_call, auto&& call)
    {
        RCache.set_Geometry(geom);
        const UIDrawList::Primitive* primitive = &m_list.At(run.first);
        u32 taken = 0;
        for (u32 left = run.count; left;)
        {
            const u32 count = std::min(left, elements_a_call);
            u32 offset;
            auto* to = static_cast<Vertex*>(
                RImplementation.Vertex.Lock(count * vertices_an_element, sizeof(Vertex), offset));
            for (u32 room = count; room;)
            {
                if (taken == primitive->count)
                {
                    primitive = &m_list.At(primitive->next);
                    taken = 0;
                }
                const u32 part = std::min(room, primitive->count - taken);
                to = write(to, elements + primitive->first + taken, part);
                taken += part;
                room -= part;
            }
            RImplementation.Vertex.Unlock(count * vertices_an_element, sizeof(Vertex));
            call(offset, count);
            left -= count;
        }
    };
    const auto quads = [](u32 offset, u32 count)
    { RCache.Render(gvk::PT_TRIANGLELIST, offset, 0, count, 0, count / 2); };

    switch (run.key.kind)
    {
    case UIDrawList::Kind::Quads:
        if (run.key.world)
            draw.operator()<FVF::LIT>(hGeom_LIT, m_vertices.data(), 1, kQuadsACall * 4, quads);
        else
            draw.operator()<FVF::TL>(hGeom_TL, m_vertices.data(), 1, kQuadsACall * 4, quads);
        break;
    case UIDrawList::Kind::Lines:
    {
        const auto lines = [](u32 offset, u32 count) { RCache.Render(gvk::PT_LINELIST, offset, count / 2); };
        if (run.key.world)
            draw.operator()<FVF::LIT>(hGeom_LIT, m_vertices.data(), 1, kQuadsACall * 4, lines);
        else
            draw.operator()<FVF::TL>(hGeom_TL, m_vertices.data(), 1, kQuadsACall * 4, lines);
        break;
    }
    case UIDrawList::Kind::Shapes:
        draw.operator()<ShapeVertex>(
            hGeom_Shape, m_shapes.data(), 4, kQuadsACall, [&quads](u32 offset, u32 count) { quads(offset, count * 4); });
        break;
    }
}

void dxUIRender::Flush()
{
    // The last plane stays for what is drawn on it after this.
    const auto forget = [this]
    {
        if (m_planes.size() > 1)
            m_planes.erase(m_planes.begin(), m_planes.end() - 1);
        m_studied = nullptr;
    };
    if (m_list.Empty())
    {
        forget();
        return;
    }

    PIX_EVENT(ui_draw_list);
    const Fmatrix view = RCache.get_xform_view(), project = RCache.get_xform_project();
    bool clipped = false;
    u32 world = 0;
    const auto& runs = m_list.Runs();
    for (u32 r = 0; r < runs.size(); ++r)
    {
        const UIDrawList::Run& run = runs[r];
        const RunState& state = m_states[r];

        if (run.key.clipped || clipped)
        {
            clipped = run.key.clipped;
            RCache.set_Scissor(clipped ? &run.key.scissor : nullptr);
            RCache.StateManager.OverrideScissoring(clipped, TRUE);
        }
        if (run.key.world && run.key.world != world)
        {
            world = run.key.world;
            const Plane& plane = m_planes[world - 1];
            RCache.set_xform_world(plane.world);
            RCache.set_xform_view(plane.view);
            RCache.set_xform_project(plane.project);
        }
        RCache.set_Shader(state.shader._get());
        if (run.key.alone)
        {
            RCache.set_c(rect_name(), state.rect);
            RCache.set_c(uv_name(), state.uv);
        }
        DrawRun(run);
    }
    if (clipped)
    {
        RCache.set_Scissor(nullptr);
        RCache.StateManager.OverrideScissoring(false, TRUE);
    }
    if (world)
    {
        RCache.set_xform_view(view);
        RCache.set_xform_project(project);
    }

    m_list.Clear();
    m_states.clear();
    m_vertices.clear();
    m_shapes.clear();
    forget();
}
} // namespace xray::render
