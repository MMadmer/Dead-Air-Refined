// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a layer of the interface drew, kept until it changes (docs/dead-air/INTERFACE.md). A stream is the commands in the
// order they were given with the corners and shapes they draw; a part of it is copied into the next stream as it is, for
// nothing in it points outside. An order is the stream joined into calls. Neither knows the device: a shader is a pointer
// its owner keeps alive (dxUIRender).
#pragma once

#include "Include/xrRender/UIRender.h"
#include "ui_draw_list.h"
#include "xrCore/_vector4.h"

#include <utility>

namespace xray::render
{
struct UICommand
{
    const void* shader{};
    UIDrawList::Kind kind{};
    bool in_place{}; // the shader draws nowhere but between the corners
    bool windowed{}; // the shader asks for the rectangle of its window
    bool clipped{};
    u32 world{};   // the plane pttLIT lies in, counted from one; 0: the screen
    u32 picture{}; // the picture of an item it shows, counted from one
    u32 first{}, count{}; // corners or shapes of the stream
    u32 motion{}, cut_motion{}; // what moves it and what moves its scissor; 0: nothing
    Irect scissor{};
    UIDrawList::Bounds bounds{}; // of the corners; a shape knows its own
    Fvector4 rect{}, uv{};       // of the window, for a windowed shader

    bool operator==(const UICommand& o) const;
};

struct UIStream
{
    xr_vector<UICommand> commands;
    xr_vector<UIVertex> corners;
    xr_vector<UIShapeQuad> shapes;

    UIMark End() const { return {u32(commands.size()), u32(corners.size()), u32(shapes.size())}; }
    bool Empty() const { return commands.empty(); }
    void Clear()
    {
        commands.clear();
        corners.clear();
        shapes.clear();
    }
    void Append(const UIStream& other, const UIMark& from, const UIMark& to);
    // The first command the streams differ in; the end of both when they are the same.
    u32 Differs(const UIStream& other) const;
};

// The motions windows are under: rows by number, each inside another or in none.
class UIMotions
{
public:
    static constexpr u32 None = 0;

    u32 Make();
    void Drop(u32 row);
    void Set(u32 row, const UIMotion& motion);
    void Put(u32 row, u32 around)
    {
        if (std::exchange(m_rows[row].around, around) != around)
            m_rows[row].changed = ++m_changes;
    }
    // With all it lies in. The offset is in whole pixels, so that letters stay sharp.
    UIMotion Whole(u32 row) const;
    // The number of the last change of any row, and of the row or one it lies in.
    u32 Changes() const { return m_changes; }
    u32 ChangedAt(u32 row) const;

private:
    struct Row
    {
        UIMotion own;
        u32 around{}, changed{};
        bool taken{};
    };
    xr_vector<Row> m_rows{1};
    u32 m_changes{};
};

class UIOrder
{
public:
    // Neighbours in a call.
    struct Piece
    {
        u32 command, first, count;
    };
    struct Call
    {
        u32 command; // whose shader and window it is
        UIDrawList::Kind kind;
        bool clipped;
        Irect scissor;
        u32 piece, pieces;
        u32 first, count; // among all elements of the order of its sort: corners or shapes
    };

    void Make(const UIStream& stream, u32 from, u32 to, const UIMotions& motions);
    void Clear();

    const xr_vector<Call>& Calls() const { return m_calls; }
    const xr_vector<Piece>& Pieces() const { return m_pieces; }
    u32 Corners() const { return m_corners; }
    u32 Shapes() const { return m_shapes; }

private:
    xr_vector<Call> m_calls;
    xr_vector<Piece> m_pieces;
    u32 m_corners{}, m_shapes{};
};

// The colour as it stands under a motion.
inline u32 ui_tinted(u32 color, u32 tint)
{
    if (tint == 0xFFFFFFFF)
        return color;
    const auto part = [&](u32 shift) { return ((color >> shift & 0xFF) * (tint >> shift & 0xFF) + 127) / 255 << shift; };
    return part(0) | part(8) | part(16) | part(24);
}
} // namespace xray::render
