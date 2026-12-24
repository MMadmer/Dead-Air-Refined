#ifndef UIRender_included
#define UIRender_included
#pragma once
#include "xrCore/xr_types.h"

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
    float x, y, half_x, half_y; // the centre and half the size
    float margin;               // how far past the rectangle it draws: the fade of an edge, a pictogram's glow
    float radius, border;
    u32 fill, line;
    float mode[4]; // xms_ui_shape.ps names them
};

// What the interface draws joins one list, and the renderer draws the list when a layer of the interface is complete.
// Two things that do not overlap may change their order in it, so everything of one shader is one call wherever the
// order cannot be seen.
class IUIRender
{
public:
    enum ePointType
    {
        pttTL,
        pttLIT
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
    // on its left end. False while the picture is being made, and for a model that no picture can show.
    virtual bool DrawModelPicture(const UIModelPicture& /*model*/, const Irect& /*rect*/, bool /*upright*/, u32 /*color*/)
    {
        return false;
    }

    // An array of square pages of RGBA texels, two or more, for shaders to name ("$user$..."). One of that name gets
    // more of them and keeps what they hold; without the memory for it, and then false is the answer, it stays as it is.
    virtual bool MakePages(pcstr name, u32 side, u32 count) = 0;
    // Puts texels, R lowest, into a rectangle of a page.
    virtual void UpdatePage(pcstr name, u32 page, const Irect& rect, std::span<const u32> texels) = 0;

    virtual LPCSTR UpdateShaderName(LPCSTR tex_name, LPCSTR sh_name) = 0;
};

#endif //	UIRender_included
