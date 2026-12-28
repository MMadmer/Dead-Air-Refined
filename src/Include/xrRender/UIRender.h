#ifndef UIRender_included
#define UIRender_included
#pragma once
#include "xrCore/xr_types.h"
#include "xrCore/_vector2.h"

#include <span>

// fwd. decl.
class IUIShader;
template <class T> struct _rect;
using Irect = _rect<int>;
struct Fmatrix;
struct UIModelPicture;

// A corner of what the interface draws: pixels of the screen, where the middle of the first one is at zero, or units
// of the world for pttLIT.
struct UIVertex
{
    float x, y, z;
    u32 color;
    float u, v;
};

// A shape computed per pixel by xms_ui_shape.ps, so it has no texture to blur. Pixels of the screen, where the first
// one begins at zero.
struct UIShapeQuad
{
    // What a motion of another size does to the numbers of a shape.
    enum class Growth : u32
    {
        Length, // mode[2] grows with it
        Number, // mode[2] is a number or an angle
        Ticks,  // so it is, and a tick and a gap are whole pixels
    };

    float x, y, half_x, half_y; // the centre and half the size
    float margin;               // how far past the rectangle it draws: the fade of an edge, a pictogram's glow
    float radius, border;
    u32 fill, line;
    float mode[4]; // xms_ui_shape.ps names them
    Growth growth;
};

// A place in what a surface holds: how many commands, corners and shapes stand before it.
struct UIMark
{
    u32 command{}, corner{}, shape{};

    UIMark operator+(const UIMark& o) const { return {command + o.command, corner + o.corner, shape + o.shape}; }
    UIMark operator-(const UIMark& o) const { return {command - o.command, corner - o.corner, shape - o.shape}; }
};

// How a part of a surface stands apart from what was drawn: nothing is drawn anew for it.
struct UIMotion
{
    Fvector2 offset{};      // pixels of the screen
    u32 tint{0xFFFFFFFF};   // the colours are multiplied by it
    float scale{1.f};       // the distances from the corner of the screen are multiplied by it before the offset

    bool operator==(const UIMotion& o) const
    {
        return offset.x == o.offset.x && offset.y == o.offset.y && tint == o.tint && scale == o.scale;
    }
};

// What the interface cost since the numbers were last taken.
struct UIDrawStats
{
    u32 opened{};         // surfaces drawn anew
    u32 commands{};       // given by windows
    u32 taken{};          // commands copied from what a surface held
    u32 joined{};         // orders worked out
    u32 calls{};          // of the video card
    u64 bytes{};          // written for the video card
};

// What the interface draws joins one list, and the renderer draws the list when a layer of the interface is complete.
// Two things that do not overlap may change their order in it, so everything of one shader is one call wherever the
// order cannot be seen.
//
// A surface keeps what was drawn into it, in the memory of the video card too: shown again, it costs its calls alone. What
// is drawn with no surface open is of this frame only and keeps its place among the surfaces shown.
class IUIRender
{
public:
    enum ePointType
    {
        pttTL,
        pttLIT
    };

    enum class Picture : u8
    {
        Drawn,
        Coming, // it is being made
        None    // no picture can show the model
    };

public:
    // virtual ~IUIRender() {;}

    virtual void CreateUIGeom() = 0;
    virtual void DestroyUIGeom() = 0;

    // Cuts what is drawn from here on by the rectangle (screen pixels); null: by the screen alone.
    virtual void SetScissor(const Irect* rect) = 0;
    // Where the plane of what is drawn from here on as pttLIT lies in the world, seen by the camera of this moment.
    virtual void SetWorld(const Fmatrix& M) = 0;

    // Four corners a quad: left bottom, left top, right bottom, right top. A triangle repeats its third corner.
    virtual void DrawQuads(IUIShader& shader, std::span<const UIVertex> corners, ePointType type) = 0;
    // Two ends a line, one pixel thick.
    virtual void DrawLines(IUIShader& shader, std::span<const UIVertex> ends, ePointType type) = 0;
    virtual void DrawShapes(IUIShader& shader, std::span<const UIShapeQuad> shapes) = 0;

    // Draws the model over the rectangle (screen pixels, one texel of the picture to each); `upright` stands the picture
    // on its left end.
    virtual Picture DrawModelPicture(const UIModelPicture& /*model*/, const Irect& /*rect*/, bool /*upright*/, u32 /*color*/)
    {
        return Picture::None;
    }

    // Numbers of surfaces and of motions are never zero.
    virtual u32 MakeSurface() = 0;
    virtual void DropSurface(u32 surface) = 0;
    // What is drawn from here on is the surface's, until CloseSurface; what it held before can be taken from it. False when
    // it holds nothing any more. One surface is open at a time, and nothing of pttLIT is drawn into it.
    virtual bool OpenSurface(u32 surface) = 0;
    virtual void CloseSurface() = 0;
    // The end of what the open surface holds.
    virtual UIMark Mark() const = 0;
    // Puts a part of what the surface held when it was opened at its end.
    virtual void Take(const UIMark& from, const UIMark& to) = 0;
    // Draws the surface here. False when it holds nothing any more: it was not shown for long, or the device was lost.
    virtual bool ShowSurface(u32 surface) = 0;
    // The first command that differs from what the surface held when it was opened; u32(-1) when none does.
    virtual u32 SurfaceDiffers(u32 surface) const = 0;

    virtual u32 MakeMotion() = 0;
    virtual void DropMotion(u32 motion) = 0;
    virtual void SetMotion(u32 motion, const UIMotion& value) = 0;
    // What is drawn between the two stands under the motion, and under the one around it.
    virtual void BeginMotion(u32 motion) = 0;
    virtual void EndMotion() = 0;

    virtual UIDrawStats TakeStats() = 0;

    // An array of square pages of RGBA texels, two or more, for shaders to name ("$user$..."). One of that name gets
    // more of them and keeps what they hold; without the memory for it, and then false is the answer, it stays as it is.
    virtual bool MakePages(pcstr name, u32 side, u32 count) = 0;
    // Puts texels, R lowest, into a rectangle of a page.
    virtual void UpdatePage(pcstr name, u32 page, const Irect& rect, std::span<const u32> texels) = 0;

    virtual pcstr UpdateShaderName(pcstr tex_name, pcstr sh_name) = 0;
};

#endif //	UIRender_included
