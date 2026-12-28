// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "ui_stream.h"

namespace xray::render
{
namespace
{
bool same(const Irect& a, const Irect& b)
{
    return a.lt.x == b.lt.x && a.lt.y == b.lt.y && a.rb.x == b.rb.x && a.rb.y == b.rb.y;
}
bool same(const Fvector4& a, const Fvector4& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; }

UIDrawList::Bounds moved(const UIDrawList::Bounds& b, const UIMotion& by)
{
    // The edges of a shape of another size go to whole pixels.
    const float s = by.scale, grow = s == 1.f ? 0.f : 1.f;
    return {b.x1 * s + by.offset.x - grow, b.y1 * s + by.offset.y - grow, b.x2 * s + by.offset.x + grow, b.y2 * s + by.offset.y + grow};
}

Irect moved(const Irect& r, const UIMotion& by)
{
    const auto at = [&](const Ivector2& p) {
        return Ivector2{int(std::lround(float(p.x) * by.scale + by.offset.x)), int(std::lround(float(p.y) * by.scale + by.offset.y))};
    };
    return {at(r.lt), at(r.rb)};
}
} // namespace

bool UICommand::operator==(const UICommand& o) const
{
    return shader == o.shader && kind == o.kind && clipped == o.clipped && world == o.world && picture == o.picture &&
        first == o.first && count == o.count && motion == o.motion && cut_motion == o.cut_motion &&
        (!clipped || same(scissor, o.scissor)) && (!windowed || (same(rect, o.rect) && same(uv, o.uv)));
}

void UIStream::Append(const UIStream& other, const UIMark& from, const UIMark& to)
{
    const u32 corner = u32(corners.size()) - from.corner, shape = u32(shapes.size()) - from.shape;
    const size_t first = commands.size();
    commands.insert(commands.end(), other.commands.begin() + from.command, other.commands.begin() + to.command);
    corners.insert(corners.end(), other.corners.begin() + from.corner, other.corners.begin() + to.corner);
    shapes.insert(shapes.end(), other.shapes.begin() + from.shape, other.shapes.begin() + to.shape);
    // Unsigned: a part that moved to the front wraps round and comes out right.
    for (size_t c = first; c < commands.size(); ++c)
        commands[c].first += commands[c].kind == UIDrawList::Kind::Shapes ? shape : corner;
}

u32 UIStream::Differs(const UIStream& other) const
{
    const u32 both = u32(std::min(commands.size(), other.commands.size()));
    for (u32 c = 0; c < both; ++c)
    {
        const UICommand& mine = commands[c];
        if (!(mine == other.commands[c]))
            return c;
        const bool alike = mine.kind == UIDrawList::Kind::Shapes ?
            !memcmp(&shapes[mine.first], &other.shapes[mine.first], mine.count * sizeof(UIShapeQuad)) :
            !memcmp(&corners[mine.first], &other.corners[mine.first], mine.count * sizeof(UIVertex));
        if (!alike)
            return c;
    }
    return both == commands.size() && both == other.commands.size() ? u32(commands.size()) : both;
}

u32 UIMotions::Make()
{
    u32 row = 1;
    while (row < m_rows.size() && m_rows[row].taken)
        ++row;
    if (row == m_rows.size())
        m_rows.emplace_back();
    m_rows[row] = {.changed = ++m_changes, .taken = true};
    return row;
}

void UIMotions::Drop(u32 row)
{
    if (row)
        m_rows[row] = {.changed = ++m_changes};
}

void UIMotions::Set(u32 row, const UIMotion& motion)
{
    Row& r = m_rows[row];
    if (r.own == motion)
        return;
    r.own = motion;
    r.changed = ++m_changes;
}

UIMotion UIMotions::Whole(u32 row) const
{
    UIMotion whole;
    for (; row; row = m_rows[row].around)
    {
        const UIMotion& own = m_rows[row].own;
        whole.offset.mul(own.scale).add(own.offset);
        whole.scale *= own.scale;
        whole.tint = ui_tinted(whole.tint, own.tint);
    }
    whole.offset = {std::round(whole.offset.x), std::round(whole.offset.y)};
    return whole;
}

u32 UIMotions::ChangedAt(u32 row) const
{
    u32 at = 0;
    for (; row; row = m_rows[row].around)
        at = std::max(at, m_rows[row].changed);
    return at;
}

void UIOrder::Clear()
{
    m_calls.clear();
    m_pieces.clear();
    m_corners = m_shapes = 0;
}

void UIOrder::Make(const UIStream& stream, u32 from, u32 to, const UIMotions& motions)
{
    // What joins is worked out for one stream at a time and is of no use after it.
    static UIDrawList list;
    static xr_vector<Piece> given;
    Clear();
    list.Clear();
    given.clear();

    u32 row = 0, cut_row = 0;
    UIMotion motion, cut_motion;
    for (u32 c = from; c < to; ++c)
    {
        const UICommand& command = stream.commands[c];
        if (command.motion != row)
            motion = motions.Whole(row = command.motion);
        if (command.cut_motion != cut_row)
            cut_motion = motions.Whole(cut_row = command.cut_motion);
        if (!(motion.tint >> 24))
            continue;

        UIDrawList::Key key{.shader = command.shader, .world = command.world, .alone = command.windowed, .kind = command.kind};
        const auto add = [&](const UIDrawList::Bounds& bounds, u32 first, u32 count)
        {
            key.clipped = false;
            if (command.clipped)
            {
                key.scissor = moved(command.scissor, cut_motion);
                const UIDrawList::Cut cut = UIDrawList::Clip(bounds, key.scissor);
                if (cut == UIDrawList::Cut::Nothing)
                    return;
                key.clipped = cut == UIDrawList::Cut::Part;
            }
            list.Add(key, bounds, u32(given.size()), count);
            given.push_back({c, first, count});
        };

        if (command.kind != UIDrawList::Kind::Shapes)
        {
            add(command.in_place ? moved(command.bounds, motion) : UIDrawList::Bounds::all(), command.first, command.count);
            continue;
        }
        // Each on its own: a list of them may lie half inside the scissor.
        for (u32 i = command.first; i < command.first + command.count; ++i)
        {
            const UIShapeQuad& s = stream.shapes[i];
            const float x = s.half_x + s.margin, y = s.half_y + s.margin;
            add(moved(UIDrawList::Bounds{s.x - x, s.y - y, s.x + x, s.y + y}, motion), i, 1);
        }
    }

    for (const UIDrawList::Run& run : list.Runs())
    {
        u32& total = run.key.kind == UIDrawList::Kind::Shapes ? m_shapes : m_corners;
        Call& call = m_calls.emplace_back();
        call = {.command = given[list.At(run.first).first].command, .kind = run.key.kind, .clipped = run.key.clipped,
            .scissor = run.key.scissor, .piece = u32(m_pieces.size()), .first = total, .count = run.count};
        for (u32 p = run.first; p != UIDrawList::End; p = list.At(p).next)
        {
            const Piece& piece = given[list.At(p).first];
            // What follows its neighbour in the stream is copied with it.
            if (m_pieces.size() > call.piece && m_pieces.back().command == piece.command &&
                m_pieces.back().first + m_pieces.back().count == piece.first)
                m_pieces.back().count += piece.count;
            else
                m_pieces.push_back(piece);
        }
        call.pieces = u32(m_pieces.size()) - call.piece;
        total += run.count;
    }
}
} // namespace xray::render
