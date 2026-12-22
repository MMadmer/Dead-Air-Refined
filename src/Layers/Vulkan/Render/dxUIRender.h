#pragma once

#include "Include/xrRender/UIRender.h"

namespace xray::render::RENDER_NAMESPACE
{
class dxUIRender : public IUIRender
{
public:
    dxUIRender() : PrimitiveType(ptNone), m_PointType(pttNone) { ; }
    void CreateUIGeom() override;
    void DestroyUIGeom() override;

    void SetShader(IUIShader& shader) override;
    void SetAlphaRef(int aref) override;
    //.	virtual void StartTriList(u32 iMaxVerts);
    //.	virtual void FlushTriList();
    //.	virtual void StartTriFan(u32 iMaxVerts);
    //.	virtual void FlushTriFan();
    // virtual void StartTriStrip(u32 iMaxVerts);
    // virtual void FlushTriStrip();
    //.	virtual void StartLineStrip(u32 iMaxVerts);
    //.	virtual void FlushLineStrip();
    //.	virtual void StartLineList(u32 iMaxVerts);
    //.	virtual void FlushLineList();
    void SetScissor(Irect* rect = nullptr) override;

    //.	virtual void PushPoint(float x, float y, u32 c, float u, float v);
    //	virtual void PushPoint(int x, int y, u32 c, float u, float v);
    void PushPoint(float x, float y, float z, u32 C, float u, float v) override;

    void StartPrimitive(u32 iMaxVerts, ePrimitiveType primType, ePointType pointType) override;
    void FlushPrimitive() override;
    void SetShapeParams(const Fvector4& box, const Fvector4& line, const Fvector4& mode) override;

    LPCSTR UpdateShaderName(LPCSTR tex_name, LPCSTR sh_name) override;

    void CacheSetXformWorld(const Fmatrix& M) override;
    void CacheSetCullMode(CullMode) override;

private:
    ref_geom hGeom_TL;
    ref_geom hGeom_LIT;

    ePrimitiveType PrimitiveType;
    ePointType m_PointType;

    //	Vertex buffer attributes
    u32 m_iMaxVerts;
    u32 vOffset;

    FVF::TL* TL_start_pv;
    FVF::TL* TL_pv;

    FVF::LIT* LIT_start_pv;
    FVF::LIT* LIT_pv;

    // applied to the shader of the next FlushPrimitive, then forgotten
    Fvector4 m_shapeBox{}, m_shapeLine{}, m_shapeMode{};
    bool m_shapePending{};
};

extern dxUIRender UIRenderImpl;
} // namespace xray::render::RENDER_NAMESPACE
