#include "stdafx.h"
#include "dxUIRender.h"

#include "dxUIShader.h"
#include "da_item_pictures.h"
#include "xrEngine/da_media.h"

namespace xray::render
{
dxUIRender UIRenderImpl;

void dxUIRender::CreateUIGeom()
{
    hGeom_TL.create(FVF::F_TL, RImplementation.Vertex.Buffer(), nullptr);
    hGeom_LIT.create(FVF::F_LIT, RImplementation.Vertex.Buffer(), nullptr);
}

void dxUIRender::DestroyUIGeom()
{
    hGeom_TL = nullptr;
    hGeom_LIT = nullptr;
}

void dxUIRender::SetShader(IUIShader& shader)
{
    dxUIShader* pShader = (dxUIShader*)&shader;
    VERIFY(&pShader);
    VERIFY(pShader->hShader);
    RCache.set_Shader(pShader->hShader);
}

void dxUIRender::SetAlphaRef(int aref)
{
    RCache.set_AlphaRef(aref);
}
void dxUIRender::SetScissor(Irect* rect)
{
    RCache.set_Scissor(rect);
    RCache.StateManager.OverrideScissoring(rect ? true : false, TRUE);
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

void dxUIRender::PushPoint(float x, float y, float z, u32 C, float u, float v)
{
    switch (m_PointType)
    {
    case pttLIT:
        LIT_pv->set(x, y, z, C, u, v);
        ++LIT_pv;
        break;
    case pttTL:
        TL_pv->set(x, y, C, u, v);
        ++TL_pv;
        break;
    }
}

void dxUIRender::StartPrimitive(u32 iMaxVerts, ePrimitiveType primType, ePointType pointType)
{
    VERIFY(PrimitiveType == ptNone);
    VERIFY(m_PointType == pttNone);

    m_iMaxVerts = iMaxVerts;
    PrimitiveType = primType;
    m_PointType = pointType;

    switch (m_PointType)
    {
    case pttLIT:
        LIT_start_pv = (FVF::LIT*)RImplementation.Vertex.Lock(m_iMaxVerts, hGeom_LIT.stride(), vOffset);
        LIT_pv = LIT_start_pv;
        break;
    case pttTL:
        TL_start_pv = (FVF::TL*)RImplementation.Vertex.Lock(m_iMaxVerts, hGeom_TL.stride(), vOffset);
        TL_pv = TL_start_pv;
        break;
    }
}

void dxUIRender::FlushPrimitive()
{
    u32 primCount = 0;
    gvk::PrimitiveType d3dPrimType = gvk::PT_FORCE_DWORD;
    std::ptrdiff_t p_cnt = 0;

    switch (m_PointType)
    {
    case pttLIT:
        p_cnt = LIT_pv - LIT_start_pv;
        VERIFY(u32(p_cnt) <= m_iMaxVerts);

        RImplementation.Vertex.Unlock(u32(p_cnt), hGeom_LIT.stride());
        RCache.set_Geometry(hGeom_LIT);
        break;
    case pttTL:
        p_cnt = TL_pv - TL_start_pv;
        VERIFY(u32(p_cnt) <= m_iMaxVerts);

        RImplementation.Vertex.Unlock(u32(p_cnt), hGeom_TL.stride());
        RCache.set_Geometry(hGeom_TL);
        break;
    default: NODEFAULT;
    }

    //	Update data for primitive type
    switch (PrimitiveType)
    {
    case ptTriStrip:
        primCount = (u32)(p_cnt - 2);
        d3dPrimType = gvk::PT_TRIANGLESTRIP;
        break;
    case ptTriList:
        primCount = (u32)(p_cnt / 3);
        d3dPrimType = gvk::PT_TRIANGLELIST;
        break;
    case ptLineStrip:
        primCount = (u32)(p_cnt - 1);
        d3dPrimType = gvk::PT_LINESTRIP;
        break;
    case ptLineList:
        primCount = (u32)(p_cnt / 2);
        d3dPrimType = gvk::PT_LINELIST;
        break;
    default: NODEFAULT;
    }

    // The window a shader of the interface's own draws (da_media.h): set for each draw, as a binder
    // runs only when the shader changes, before the static has said where it is.
    static const shared_str rect_name("xms_ui_rect"), uv_name("xms_ui_uv");
    RCache.set_c(rect_name, g_da_ui_shader.rect);
    RCache.set_c(uv_name, g_da_ui_shader.uv);

    if (m_shapePending)
    {
        RCache.set_c("xms_shape_box", m_shapeBox);
        RCache.set_c("xms_shape_line", m_shapeLine);
        RCache.set_c("xms_shape_mode", m_shapeMode);
        m_shapePending = false;
    }

    if (primCount > 0)
        RCache.Render(d3dPrimType, vOffset, primCount);

    PrimitiveType = ptNone;
    m_PointType = pttNone;
}

void dxUIRender::SetShapeParams(const Fvector4& box, const Fvector4& line, const Fvector4& mode)
{
    m_shapeBox = box;
    m_shapeLine = line;
    m_shapeMode = mode;
    m_shapePending = true;
}

bool dxUIRender::DrawModelPicture(const UIModelPicture& model, const Irect& rect, bool upright, u32 color)
{
    const u32 w = u32(std::max(rect.width(), 0)), h = u32(std::max(rect.height(), 0));
    const ref_shader* shader = upright ? da_item_picture(model, h, w) : da_item_picture(model, w, h);
    if (!shader)
        return false;

    // Clockwise from the left top, and the picture's corner at each; the interface's vertex shader adds the half pixel back.
    const float x0 = float(rect.x1) - 0.5f, y0 = float(rect.y1) - 0.5f;
    const float x1 = float(rect.x2) - 0.5f, y1 = float(rect.y2) - 0.5f;
    const Fvector2 at[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    const Fvector2 uv[4] = {{0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}};
    RCache.set_Shader(shader->_get());
    StartPrimitive(6, ptTriList, pttTL);
    for (const u32 corner : {0u, 1u, 2u, 0u, 2u, 3u})
    {
        const Fvector2& t = uv[upright ? (corner + 1) % 4 : corner];
        PushPoint(at[corner].x, at[corner].y, 0.f, color, t.x, t.y);
    }
    FlushPrimitive();
    return true;
}

void dxUIRender::CacheSetXformWorld(const Fmatrix& M) { RCache.set_xform_world(M); }
void dxUIRender::CacheSetCullMode(CullMode m) { RCache.set_CullMode(CULL_NONE + m); }
} // namespace xray::render
