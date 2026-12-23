#ifndef UIRender_included
#define UIRender_included
#pragma once
#include "xrCore/xr_types.h"

// fwd. decl.
class IUIShader;
template <class T> struct _rect;
using Irect = _rect<int>;
template <class T> struct _vector2;
using Fvector2 = _vector2<float>;
template <class T> struct _vector4;
using Fvector4 = _vector4<float>;
struct Fmatrix;
struct UIModelPicture;

class IUIRender
{
public:
    enum ePrimitiveType
    {
        ptNone = -1,
        ptTriList,
        //		ptTriFan,
        ptTriStrip,
        ptLineStrip,
        ptLineList
    };

    enum ePointType
    {
        pttNone = -1,
        pttTL,
        pttLIT
    };

    enum CullMode
    {
        cmNONE = 0,
        cmCW,
        cmCCW,
    };

public:
    // virtual ~IUIRender() {;}

    virtual void CreateUIGeom() = 0;
    virtual void DestroyUIGeom() = 0;

    virtual void SetShader(IUIShader& shader) = 0;
    virtual void SetAlphaRef(int aref) = 0;

    virtual void SetScissor(Irect* rect = nullptr) = 0;

    virtual void PushPoint(float x, float y, float z, u32 C, float u, float v) = 0;

    virtual void StartPrimitive(u32 iMaxVerts, ePrimitiveType primType, ePointType pointType) = 0;
    virtual void FlushPrimitive() = 0;

    // The parameters of the next flushed primitive drawn with the XMS shape shader
    // (xms_ui_shape.ps): the shape is computed per pixel, so it has no texture to blur.
    virtual void SetShapeParams(const Fvector4& /*box*/, const Fvector4& /*line*/, const Fvector4& /*mode*/) {}

    // Draws the model over the rectangle (screen pixels, one texel of the picture to each); `upright` stands the picture
    // on its left end. False while the picture is being made, and for a model that no picture can show.
    virtual bool DrawModelPicture(const UIModelPicture& /*model*/, const Irect& /*rect*/, bool /*upright*/, u32 /*color*/)
    {
        return false;
    }

    virtual LPCSTR UpdateShaderName(LPCSTR tex_name, LPCSTR sh_name) = 0;

    virtual void CacheSetXformWorld(const Fmatrix& M) = 0;
    virtual void CacheSetCullMode(CullMode) = 0;
};

#endif //	UIRender_included
