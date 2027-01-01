#include "stdafx.h"
#include "UIRender.h"

#include "UIShader.h"
#include "da_item_pictures.h"
#include "xrEngine/da_media.h"

namespace xray::render
{
CUIRender UIRenderImpl;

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

// configs\engine\kept_memory.ltx.
struct KeptWindows
{
    u32 after; // milliseconds a surface is not shown before it gives its memory back

    void Read(const Tuning::Section& in) { in(after, "after"); }
};
const Tuning::Table<KeptWindows> g_kept_windows{"engine_kept_memory_windows"};

// The elements of a stream as vertices, moved and tinted as their command is.
FVF::TL* write(FVF::TL* to, const UIVertex* from, u32 count, const UIMotion& by)
{
    for (const UIVertex* end = from + count; from != end; ++from, ++to)
        to->set(from->x * by.scale + by.offset.x, from->y * by.scale + by.offset.y, ui_tinted(from->color, by.tint), from->u, from->v);
    return to;
}

FVF::LIT* write(FVF::LIT* to, const UIVertex* from, u32 count, const UIMotion&)
{
    static_assert(sizeof(FVF::LIT) == sizeof(UIVertex) && offsetof(FVF::LIT, color) == offsetof(UIVertex, color) &&
        offsetof(FVF::LIT, t) == offsetof(UIVertex, u));
    memcpy(to, from, sizeof(UIVertex) * count);
    return to + count;
}

// The shape where its motion puts it. One of another size is drawn as if it was given so: its edges stand on whole pixels
// and its lines are never thinner than one.
UIShapeQuad moved(UIShapeQuad s, const UIMotion& by)
{
    if (by.scale == 1.f)
    {
        s.x += by.offset.x;
        s.y += by.offset.y;
        return s;
    }
    const auto line = [&](float width) { return width > 0.f ? std::max(width * by.scale, std::min(width, 1.f)) : width; };
    const auto edge = [&](float at, float offset) { return std::round(at * by.scale + offset); };
    const float left = edge(s.x - s.half_x, by.offset.x), right = std::max(edge(s.x + s.half_x, by.offset.x), left + 1.f);
    const float top = edge(s.y - s.half_y, by.offset.y), bottom = std::max(edge(s.y + s.half_y, by.offset.y), top + 1.f);
    // A box of segments counts them in pixels: there are as many as there were.
    if (s.mode[0] == 0.f && s.mode[1] > 0.5f)
    {
        s.mode[1] *= (right - left) / (s.half_x * 2.f);
        s.mode[3] = line(s.mode[3]);
    }
    s.x = (left + right) * 0.5f;
    s.y = (top + bottom) * 0.5f;
    s.half_x = (right - left) * 0.5f;
    s.half_y = (bottom - top) * 0.5f;
    s.margin = line(s.margin);
    if (s.growth == UIShapeQuad::Growth::Ticks)
    {
        s.radius = std::max(1.f, std::round(s.radius * by.scale));
        s.border = std::max(1.f, std::round(s.border * by.scale));
        return s;
    }
    s.radius *= by.scale;
    s.border = line(s.border);
    if (s.growth == UIShapeQuad::Growth::Length && s.mode[2] > 1.f)
        s.mode[2] = line(s.mode[2]);
    return s;
}

ShapeVertex* write(ShapeVertex* to, const UIShapeQuad* from, u32 count, const UIMotion& by)
{
    for (const UIShapeQuad* end = from + count; from != end; ++from)
    {
        const UIShapeQuad s = moved(*from, by);
        const float x = s.half_x + s.margin, y = s.half_y + s.margin;
        const u32 fill = ui_tinted(s.fill, by.tint), line = ui_tinted(s.line, by.tint);
        for (const auto& [side, level] : {std::pair{-x, y}, std::pair{-x, -y}, std::pair{x, y}, std::pair{x, -y}})
        {
            // Half a pixel back, which the vertex shader adds again: a pixel's middle reads x + 0.5 of `at`.
            to->p.set(s.x + side - 0.5f, s.y + level - 0.5f, .0001f, .9999f);
            to->fill = fill;
            to->line = line;
            to->at.set(side, level, s.half_x, s.half_y);
            to->corner.set(s.radius, s.border);
            to->mode.set(s.mode[0], s.mode[1], s.mode[2], s.mode[3]);
            ++to;
        }
    }
    return to;
}

// Walks the elements of a call, as many at a time as there is room for.
class Pieces
{
    const UIStream& m_stream;
    const UIMotions& m_motions;
    const UIOrder::Piece* m_piece;
    u32 m_taken{};
    u32 m_row{};
    UIMotion m_motion;

public:
    Pieces(const UIStream& stream, const UIMotions& motions, const UIOrder::Piece* first)
        : m_stream(stream), m_motions(motions), m_piece(first)
    {
    }

    template <class Vertex>
    Vertex* Write(Vertex* to, u32 count)
    {
        while (count)
        {
            if (m_taken == m_piece->count)
            {
                ++m_piece;
                m_taken = 0;
            }
            if (const u32 row = m_stream.commands[m_piece->command].motion; row != m_row)
                m_motion = m_motions.Whole(m_row = row);
            const u32 part = std::min(count, m_piece->count - m_taken), first = m_piece->first + m_taken;
            if constexpr (std::is_same_v<Vertex, ShapeVertex>)
                to = write(to, m_stream.shapes.data() + first, part, m_motion);
            else
                to = write(to, m_stream.corners.data() + first, part, m_motion);
            m_taken += part;
            count -= part;
        }
        return to;
    }
};

// Vertices that lie in the bound buffer from `base` on, as many calls as they need.
void call_card(UIDrawList::Kind kind, u32 base, u32 count, u32& calls)
{
    const u32 vertices = kind == UIDrawList::Kind::Shapes ? count * 4 : count;
    for (u32 done = 0; done < vertices; done += kQuadsACall * 4, ++calls)
    {
        const u32 part = std::min(vertices - done, kQuadsACall * 4);
        if (kind == UIDrawList::Kind::Lines)
            RCache.Render(gvk::PT_LINELIST, base + done, part / 2);
        else
            RCache.Render(gvk::PT_TRIANGLELIST, base + done, 0, part, 0, part / 2);
    }
}
} // namespace

void CUIRender::CreateUIGeom()
{
    hGeom_TL.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    hGeom_LIT.create(FVF::F_LIT, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    hGeom_Shape.create(kShapeFormat, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    VERIFY(hGeom_Shape.stride() == sizeof(ShapeVertex));
}

void CUIRender::DestroyUIGeom()
{
    VERIFY(!m_open);
    for (const auto& surface : m_surfaces)
        Empty(*surface);
    m_loose.Clear();
    m_loose_order.Clear();
    m_loose_shaders.Clear();
    m_layers.clear();
    m_loose_given = 0;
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

void CUIRender::SetScissor(const Irect* rect)
{
    m_clipped = rect != nullptr;
    if (rect)
        m_scissor = *rect;
    m_cut_motion = m_motion;
}

void CUIRender::SetWorld(const Fmatrix& M)
{
    m_planes.push_back({M, RCache.get_xform_view(), RCache.get_xform_project()});
}

LPCSTR CUIRender::UpdateShaderName(LPCSTR tex_name, LPCSTR sh_name)
{
    // A Theora frame arrives as YUV and the movie shader turns it to colour; a GIF or another video a
    // mod put in its place under the same name arrives as colour already.
    string_path buff;
    if (da_media_resolve(tex_name, buff) == DaMediaKind::Theora)
        return "hud" DELIMITER "movie";
    else
        return sh_name;
}

const void* CUIRender::Shaders::Hold(const ref_shader& shader)
{
    const void* const key = shader._get();
    if (key != m_last)
    {
        m_held.try_emplace(key, shader);
        m_last = key;
    }
    return key;
}

void CUIRender::Shaders::Thin(const UIStream& stream)
{
    if (m_held.size() <= m_limit)
        return;
    xr_unordered_map<const void*, ref_shader> named;
    for (const UICommand& command : stream.commands)
        if (const auto it = m_held.find(command.shader); it != m_held.end())
            named.try_emplace(command.shader, it->second);
    m_held = std::move(named);
    m_last = nullptr;
    m_limit = std::max<size_t>(64, m_held.size() * 2);
}

void CUIRender::Shaders::Clear()
{
    m_held.clear();
    m_last = nullptr;
}

UICommand CUIRender::Command(const CUIShader& shader, UIDrawList::Kind kind)
{
    Shaders& shaders = m_open ? m_surfaces[m_open - 1]->shaders : m_loose_shaders;
    UICommand command{.shader = shaders.Hold(shader.Get()), .kind = kind, .in_place = shader.InPlace(),
        .windowed = shader.Windowed(), .motion = m_motion};
    if (command.windowed)
    {
        command.rect = g_da_ui_shader.rect;
        command.uv = g_da_ui_shader.uv;
    }
    return command;
}

bool CUIRender::Cut(UICommand& command, const UIDrawList::Bounds& bounds) const
{
    command.clipped = m_clipped;
    if (!m_clipped)
        return true;
    command.scissor = m_scissor;
    command.cut_motion = m_cut_motion;
    // What moves with its scissor is cut once for good.
    if (m_cut_motion != m_motion)
        return true;
    const UIDrawList::Cut cut = UIDrawList::Clip(bounds, m_scissor);
    command.clipped = cut == UIDrawList::Cut::Part;
    return cut != UIDrawList::Cut::Nothing;
}

void CUIRender::DrawVertices(
    const CUIShader& shader, std::span<const UIVertex> vertices, UIDrawList::Kind kind, ePointType type, u32 picture)
{
    VERIFY(shader.Get());
    if (vertices.empty())
        return;

    UICommand command = Command(shader, kind);
    command.picture = picture;
    command.bounds = UIDrawList::Bounds::all();
    if (type == pttLIT)
    {
        VERIFY(!m_planes.empty() && !m_open);
        command.world = u32(m_planes.size());
        command.in_place = false;
    }
    else if (command.in_place)
    {
        // The vertex shader adds half a pixel; a line covers the pixels beside it.
        const float grow = kind == UIDrawList::Kind::Lines ? 1.f : 0.f;
        command.bounds = UIDrawList::Bounds::none();
        for (const UIVertex& v : vertices)
            command.bounds.add(v.x + 0.5f - grow, v.y + 0.5f - grow, v.x + 0.5f + grow, v.y + 0.5f + grow);
    }
    if (!Cut(command, command.bounds))
        return;

    UIStream& stream = Stream();
    command.first = u32(stream.corners.size());
    command.count = u32(vertices.size());
    stream.corners.insert(stream.corners.end(), vertices.begin(), vertices.end());
    stream.commands.push_back(command);
    ++m_stats.commands;
}

void CUIRender::DrawQuads(IUIShader& shader, std::span<const UIVertex> corners, ePointType type)
{
    VERIFY(corners.size() % 4 == 0);
    DrawVertices(static_cast<CUIShader&>(shader), corners, UIDrawList::Kind::Quads, type);
}

void CUIRender::DrawLines(IUIShader& shader, std::span<const UIVertex> ends, ePointType type)
{
    VERIFY(ends.size() % 2 == 0);
    DrawVertices(static_cast<CUIShader&>(shader), ends, UIDrawList::Kind::Lines, type);
}

void CUIRender::DrawShapes(IUIShader& shader, std::span<const UIShapeQuad> shapes)
{
    const CUIShader& own = static_cast<CUIShader&>(shader);
    VERIFY(own.Get());
    if (shapes.empty())
        return;

    UIDrawList::Bounds bounds = UIDrawList::Bounds::none();
    for (const UIShapeQuad& s : shapes)
    {
        const float x = s.half_x + s.margin, y = s.half_y + s.margin;
        bounds.add(s.x - x, s.y - y, s.x + x, s.y + y);
    }
    UICommand command = Command(own, UIDrawList::Kind::Shapes);
    if (!Cut(command, bounds))
        return;

    UIStream& stream = Stream();
    command.first = u32(stream.shapes.size());
    command.count = u32(shapes.size());
    stream.shapes.insert(stream.shapes.end(), shapes.begin(), shapes.end());
    stream.commands.push_back(command);
    ++m_stats.commands;
}

IUIRender::Picture CUIRender::DrawModelPicture(const UIModelPicture& model, const Irect& rect, bool upright, u32 color)
{
    const u32 w = u32(std::max(rect.width(), 0)), h = u32(std::max(rect.height(), 0));
    const ItemPictureAnswer picture = upright ? da_item_picture(model, h, w) : da_item_picture(model, w, h);
    if (!picture.shader)
        return picture.coming ? Picture::Coming : Picture::None;

    const float x1 = float(rect.lt.x) - 0.5f, y1 = float(rect.lt.y) - 0.5f;
    const float x2 = float(rect.rb.x) - 0.5f, y2 = float(rect.rb.y) - 0.5f;
    const UIVertex across[4] = {{x1, y2, 0.f, color, 0.f, 1.f}, {x1, y1, 0.f, color, 0.f, 0.f},
        {x2, y2, 0.f, color, 1.f, 1.f}, {x2, y1, 0.f, color, 1.f, 0.f}};
    // The picture's left top lies at the rectangle's left bottom.
    const UIVertex turned[4] = {{x1, y2, 0.f, color, 0.f, 0.f}, {x1, y1, 0.f, color, 1.f, 0.f},
        {x2, y2, 0.f, color, 0.f, 1.f}, {x2, y1, 0.f, color, 1.f, 1.f}};
    DrawVertices(*picture.shader, upright ? turned : across, UIDrawList::Kind::Quads, pttTL, picture.number);
    return Picture::Drawn;
}

u32 CUIRender::MakeSurface()
{
    u32 at = 0;
    while (at < m_surfaces.size() && m_surfaces[at]->taken)
        ++at;
    if (at == m_surfaces.size())
        m_surfaces.push_back(std::make_unique<Surface>());
    m_surfaces[at]->taken = true;
    return at + 1;
}

void CUIRender::DropSurface(u32 surface)
{
    if (!surface)
        return;
    VERIFY(surface != m_open);
    std::erase_if(m_layers, [surface](const Layer& layer) { return layer.surface == surface; });
    Empty(*m_surfaces[surface - 1]);
    m_surfaces[surface - 1]->taken = false;
}

void CUIRender::Empty(Surface& surface)
{
    surface.drawn = {};
    surface.held = {};
    surface.order.Clear();
    surface.shaders.Clear();
    surface.corners.Release();
    surface.shapes.Release();
    for (const u32 picture : surface.pictures)
        da_item_picture_hold(picture, false);
    surface.pictures.clear();
    surface.motions.clear();
    surface.whole = surface.changed = false;
}

bool CUIRender::OpenSurface(u32 surface)
{
    VERIFY(!m_open);
    m_open = surface;
    Surface& own = *m_surfaces[surface - 1];
    std::swap(own.drawn, own.held);
    own.drawn.Clear();
    ++m_stats.opened;
    return own.whole;
}

void CUIRender::CloseSurface()
{
    VERIFY(m_open && m_around.empty());
    Surface& own = *m_surfaces[m_open - 1];
    own.shaders.Thin(own.drawn);
    own.whole = own.changed = true;
    m_open = 0;
}

UIMark CUIRender::Mark() const { return m_open ? m_surfaces[m_open - 1]->drawn.End() : m_loose.End(); }

void CUIRender::Take(const UIMark& from, const UIMark& to)
{
    VERIFY(m_open);
    Surface& own = *m_surfaces[m_open - 1];
    own.drawn.Append(own.held, from, to);
    m_stats.taken += to.command - from.command;
}

void CUIRender::EndLoose()
{
    if (const u32 end = u32(m_loose.commands.size()); end != m_loose_given)
        m_layers.push_back({0, std::exchange(m_loose_given, end), end});
}

bool CUIRender::ShowSurface(u32 surface)
{
    VERIFY(!m_open);
    Surface& own = *m_surfaces[surface - 1];
    if (!own.whole)
        return false;
    EndLoose();
    m_layers.push_back({surface, 0, 0});
    own.shown_ms = Device.dwTimeContinual;
    return true;
}

u32 CUIRender::SurfaceDiffers(u32 surface) const
{
    const Surface& own = *m_surfaces[surface - 1];
    const u32 at = own.drawn.Differs(own.held);
    return at == own.drawn.commands.size() && at == own.held.commands.size() ? u32(-1) : at;
}

void CUIRender::ForgetSurfaces()
{
    for (const auto& surface : m_surfaces)
        if (surface->whole && Device.dwTimeContinual - surface->shown_ms > g_kept_windows->after)
            Empty(*surface);
}

void CUIRender::BeginMotion(u32 motion)
{
    m_motions.Put(motion, m_motion);
    m_around.push_back(std::exchange(m_motion, motion));
}

void CUIRender::EndMotion()
{
    m_motion = m_around.back();
    m_around.pop_back();
}

bool CUIRender::MakePages(pcstr name, u32 side, u32 count)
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
    if (gvk::Failed(HW.pDevice->CreateTexture2D(&desc, nullptr, &surface)))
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

void CUIRender::UpdatePage(pcstr name, u32 page, const Irect& rect, std::span<const u32> texels)
{
    VERIFY(texels.size() == size_t(rect.width()) * rect.height());
    const auto it = std::find_if(m_pages.begin(), m_pages.end(), [name](const Pages& pages) { return pages.name == name; });
    if (it == m_pages.end() || page >= it->count)
        return;
    const gvk::Box box{u32(rect.lt.x), u32(rect.lt.y), 0, u32(rect.rb.x), u32(rect.rb.y), 1};
    HW.get_context(CHW::IMM_CTX_ID)->UpdateSubresource(it->surface, page, &box, texels.data(), rect.width() * sizeof(u32), 0);
}

template <class Vertex>
Vertex* CUIRender::Vertices::Write(u32 count, u32 format)
{
    const u32 bytes = count * sizeof(Vertex);
    if (room < bytes)
    {
        Release();
        room = std::max(bytes + bytes / 2, 4096u);
        gvk::BufferDesc desc{};
        desc.ByteWidth = room;
        desc.Usage = gvk::USAGE_DYNAMIC;
        desc.BindFlags = gvk::BIND_VERTEX_BUFFER;
        desc.CPUAccessFlags = gvk::CPU_ACCESS_WRITE;
        if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, nullptr, &buffer)))
        {
            Msg("! [ui] no memory for the vertices of a surface: %u KB", room >> 10);
            room = 0;
            return nullptr;
        }
        geometry.create(format, buffer, RImplementation.QuadIB);
    }
    gvk::MappedSubresource mapped{};
    if (gvk::Failed(HW.get_context(CHW::IMM_CTX_ID)->Map(buffer, 0, gvk::MAP_WRITE_DISCARD, 0, &mapped)))
        return nullptr;
    return static_cast<Vertex*>(mapped.pData);
}

void CUIRender::Vertices::Done() { HW.get_context(CHW::IMM_CTX_ID)->Unmap(buffer, 0); }

void CUIRender::Vertices::Release()
{
    geometry = nullptr;
    _RELEASE(buffer);
    room = 0;
}

void CUIRender::Join(Surface& surface)
{
    if (!surface.changed)
    {
        if (surface.joined == m_motions.Changes() || std::ranges::none_of(surface.motions, [&](u32 row) {
                return m_motions.ChangedAt(row) > surface.joined;
            }))
            return;
    }
    else
    {
        // What the commands name, once a change of theirs.
        surface.motions.clear();
        xr_vector<u32> pictures;
        for (const UICommand& command : surface.drawn.commands)
        {
            for (const u32 row : {command.motion, command.cut_motion})
                if (row && std::ranges::find(surface.motions, row) == surface.motions.end())
                    surface.motions.push_back(row);
            if (command.picture)
                pictures.push_back(command.picture);
        }
        for (const u32 picture : pictures)
            da_item_picture_hold(picture, true);
        for (const u32 picture : surface.pictures)
            da_item_picture_hold(picture, false);
        surface.pictures = std::move(pictures);
    }
    surface.changed = false;
    surface.joined = m_motions.Changes();

    UIOrder& order = surface.order;
    order.Make(surface.drawn, 0, u32(surface.drawn.commands.size()), m_motions);
    ++m_stats.joined;

    const auto fill = [&]<class Vertex>(Vertices& vertices, u32 count, u32 format, bool shapes)
    {
        if (!count)
            return true;
        Vertex* to = vertices.Write<Vertex>(count, format);
        if (!to)
            return false;
        for (const UIOrder::Call& call : order.Calls())
            if ((call.kind == UIDrawList::Kind::Shapes) == shapes)
                to = Pieces(surface.drawn, m_motions, order.Pieces().data() + call.piece).Write(to, call.count);
        vertices.Done();
        m_stats.bytes += u64(count) * sizeof(Vertex);
        return true;
    };
    if (!fill.operator()<FVF::TL>(surface.corners, order.Corners(), FVF::F_TL, false) ||
        !fill.operator()<ShapeVertex>(surface.shapes, order.Shapes() * 4, kShapeFormat, true))
    {
        order.Clear();
        surface.changed = true;
    }
}

struct CUIRender::State
{
    Fmatrix view, project;
    bool clipped{};
    u32 world{};
};

void CUIRender::Prepare(State& state, const UIStream& stream, const UIOrder::Call& call)
{
    const UICommand& command = stream.commands[call.command];
    if (call.clipped || state.clipped)
    {
        state.clipped = call.clipped;
        RCache.set_Scissor(call.clipped ? &call.scissor : nullptr);
        RCache.StateManager.OverrideScissoring(call.clipped, TRUE);
    }
    if (command.world && command.world != state.world)
    {
        state.world = command.world;
        const Plane& plane = m_planes[command.world - 1];
        RCache.set_xform_world(plane.world);
        RCache.set_xform_view(plane.view);
        RCache.set_xform_project(plane.project);
    }
    RCache.set_Shader(const_cast<Shader*>(static_cast<const Shader*>(command.shader)));
    if (command.windowed)
    {
        const UIMotion by = m_motions.Whole(command.motion);
        const Fvector4& r = command.rect;
        RCache.set_c(kUiRect, Fvector4{r.x * by.scale + by.offset.x, r.y * by.scale + by.offset.y, r.z * by.scale + by.offset.x,
            r.w * by.scale + by.offset.y});
        RCache.set_c(kUiUv, command.uv);
    }
}

void CUIRender::DrawSurface(State& state, Surface& surface)
{
    for (const UIOrder::Call& call : surface.order.Calls())
    {
        Prepare(state, surface.drawn, call);
        const bool shapes = call.kind == UIDrawList::Kind::Shapes;
        RCache.set_Geometry((shapes ? surface.shapes : surface.corners).geometry);
        call_card(call.kind, shapes ? call.first * 4 : call.first, call.count, m_stats.calls);
    }
}

void CUIRender::DrawLoose(State& state, u32 from, u32 to)
{
    m_loose_order.Make(m_loose, from, to, m_motions);
    const auto draw = [&]<class Vertex>(const UIOrder::Call& call, ref_geom& geometry, u32 vertices_an_element)
    {
        RCache.set_Geometry(geometry);
        Pieces pieces(m_loose, m_motions, m_loose_order.Pieces().data() + call.piece);
        for (u32 left = call.count; left;)
        {
            const u32 count = std::min(left, kQuadsACall * 4 / vertices_an_element), vertices = count * vertices_an_element;
            u32 offset;
            pieces.Write(static_cast<Vertex*>(RImplementation.Vertex.Lock(vertices, sizeof(Vertex), offset)), count);
            RImplementation.Vertex.Unlock(vertices, sizeof(Vertex));
            m_stats.bytes += u64(vertices) * sizeof(Vertex);
            call_card(call.kind, offset, count, m_stats.calls);
            left -= count;
        }
    };
    for (const UIOrder::Call& call : m_loose_order.Calls())
    {
        Prepare(state, m_loose, call);
        if (call.kind == UIDrawList::Kind::Shapes)
            draw.operator()<ShapeVertex>(call, hGeom_Shape, 4);
        else if (m_loose.commands[call.command].world)
            draw.operator()<FVF::LIT>(call, hGeom_LIT, 1);
        else
            draw.operator()<FVF::TL>(call, hGeom_TL, 1);
    }
}

void CUIRender::Flush()
{
    VERIFY(!m_open);
    EndLoose();
    if (!m_layers.empty())
    {
        GPU_MARK(ui_draw_list);
        State state{.view = RCache.get_xform_view(), .project = RCache.get_xform_project()};
        RCache.StateManager.OverrideCoverage(m_coverage && RCache.get_RT() == RImplementation.Target->get_base_rt());
        for (const Layer& layer : m_layers)
        {
            if (!layer.surface)
            {
                DrawLoose(state, layer.from, layer.to);
                continue;
            }
            Surface& surface = *m_surfaces[layer.surface - 1];
            Join(surface);
            DrawSurface(state, surface);
        }
        RCache.StateManager.OverrideCoverage(false);
        if (state.clipped)
        {
            RCache.set_Scissor(nullptr);
            RCache.StateManager.OverrideScissoring(false, TRUE);
        }
        if (state.world)
        {
            RCache.set_xform_view(state.view);
            RCache.set_xform_project(state.project);
        }
        m_layers.clear();
        m_loose.Clear();
        m_loose_order.Clear();
        m_loose_shaders.Clear();
        m_loose_given = 0;
    }
    // The last plane stays for what is drawn on it after this.
    if (m_planes.size() > 1)
        m_planes.erase(m_planes.begin(), m_planes.end() - 1);
}
} // namespace xray::render
