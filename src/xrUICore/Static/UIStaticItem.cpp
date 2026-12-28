#include "pch.hpp"
#include "UIStaticItem.h"
#include "UIQuads.h"
#include "Windows/UIWindow.h"

#include "xrEngine/da_media.h"

CUIStaticItem::CUIStaticItem()
{
    uFlags.zero();
    vSize.set(0, 0);
    TextureRect.set(0, 0, 0, 0);
    vHeadingPivot.set(0, 0);
    vHeadingOffset.set(0, 0);
    dwColor = 0xffffffff;
}

void CUIStaticItem::Changed()
{
    if (m_owner)
        m_owner->Stale();
}

void CUIStaticItem::ResetHeadingPivot()
{
    if (uFlags.test(flValidHeadingPivot | flFixedLTWhileHeading))
        Changed();
    uFlags.set(flValidHeadingPivot, FALSE);
    uFlags.set(flFixedLTWhileHeading, FALSE);
}

void CUIStaticItem::SetHeadingPivot(const Fvector2& p, const Fvector2& offset, bool fixedLT)
{
    Change(vHeadingPivot, p);
    Change(vHeadingOffset, offset);
    if (!uFlags.test(flValidHeadingPivot) || !!uFlags.test(flFixedLTWhileHeading) != fixedLT)
        Changed();
    uFlags.set(flValidHeadingPivot, TRUE);
    if (fixedLT)
        uFlags.set(flFixedLTWhileHeading, TRUE);
    else
        uFlags.set(flFixedLTWhileHeading, FALSE);
}

Frect CUIStaticItem::TextureCoords(Fvector2& texel)
{
    // A shader that samples no texture has the whole item from 0 to 1.
    Fvector2 ts{};
    if (!hShader->GetBaseTextureResolution(ts) || ts.x <= 0.f || ts.y <= 0.f)
    {
        texel = {};
        return Frect().set(0.f, 0.f, 1.f, 1.f);
    }

    if (!uFlags.test(flValidSize))
        SetSize(ts);

    if (!uFlags.test(flValidTextureRect))
    {
        Change(TextureRect, Frect{{0.f, 0.f}, ts});
        uFlags.set(flValidTextureRect, TRUE);
    }

    texel.set(1.f / ts.x, 1.f / ts.y);
    return Frect().set(TextureRect.lt.x / ts.x, TextureRect.lt.y / ts.y, TextureRect.rb.x / ts.x, TextureRect.rb.y / ts.y);
}

void CUIStaticItem::RenderInternal(const Fvector2& in_pos, UIQuads& quads)
{
    Fvector2 pos;
    UI().ClientToScreenScaled(pos, in_pos.x, in_pos.y);
    UI().AlignPixel(pos.x);
    UI().AlignPixel(pos.y);

    Fvector2 texel;
    const Frect coords = TextureCoords(texel);

    Fvector2 LTp, RBp;
    //координаты на экране в пикселях
    LTp.set(pos);

    UI().ClientToScreenScaled(RBp, vSize.x, vSize.y);
    RBp.add(pos);

    //текстурные координаты
    Fvector2 LTt = coords.lt, RBt = coords.rb;

    // Check mirror mode
    if (EUIMirroring::Horisontal == eMirrorMode || EUIMirroring::Both == eMirrorMode)
        std::swap(LTt.x, RBt.x);
    if (EUIMirroring::Vertical == eMirrorMode || EUIMirroring::Both == eMirrorMode)
        std::swap(LTt.y, RBt.y);

    // the window as a shader of its own sees it (xms_ui_rect, xms_ui_uv)
    g_da_ui_shader.rect.set(LTp.x, LTp.y, RBp.x, RBp.y);
    g_da_ui_shader.uv.set(LTt.x, LTt.y, RBt.x, RBt.y);

    float offset = -0.5f;
    if (UI().m_currentPointType == IUIRender::pttLIT)
        offset = 0.0f;

    // clip poly
    sPoly2D S;
    S.resize(4);
    // What is kept is cut where it is shown: a motion may bring it in.
    const bool kept = UICanvas::Recording();

    LTp.x += offset;
    LTp.y += offset;
    RBp.x += offset;
    RBp.y += offset;

    S[0].set(LTp.x, LTp.y, LTt.x, LTt.y); // LT
    S[1].set(RBp.x, LTp.y, RBt.x, LTt.y); // RT
    S[2].set(RBp.x, RBp.y, RBt.x, RBt.y); // RB
    S[3].set(LTp.x, RBp.y, LTt.x, RBt.y); // LB

    sPoly2D D;
    sPoly2D* R = nullptr;

    if (kept)
        R = &S;
    else if (UI().m_currentPointType != IUIRender::pttLIT)
        R = UI().ScreenFrustum().ClipPoly(S, D);
    else
    {
        R = UI().ScreenFrustumLIT().ClipPoly(S, D);
    }

    if (R)
        quads.Poly(*R, dwColor);
}

void CUIStaticItem::RenderInternal(float angle, UIQuads& quads)
{
    Fvector2 texel;
    const Frect coords = TextureCoords(texel);
    const Fvector2 hp{ 0.5f * texel.x, 0.5f * texel.y };

    Fvector2 pivot, offset, SZ;
    SZ.set(vSize);

    float cosA = _cos(angle);
    float sinA = _sin(angle);

    // Rotation
    if (!uFlags.test(flValidHeadingPivot))
        pivot.set(vSize.x / 2.f, vSize.y / 2.f);
    else
        pivot.set(vHeadingPivot.x, vHeadingPivot.y);

    offset.set(vPos);
    offset.add(vHeadingOffset);

    Fvector2 LTt, RBt;
    LTt.add(coords.lt, hp);
    RBt.add(coords.rb, hp);

    // Check mirror mode
    if (EUIMirroring::Horisontal == eMirrorMode || EUIMirroring::Both == eMirrorMode)
        std::swap(LTt.x, RBt.x);
    if (EUIMirroring::Vertical == eMirrorMode || EUIMirroring::Both == eMirrorMode)
        std::swap(LTt.y, RBt.y);

    float kx = UI().get_current_kx();

    // clip poly
    sPoly2D S;
    S.resize(4);
    // LT
    S[0].set(0.f, 0.f, LTt.x, LTt.y);
    S[0].rotate_pt(pivot, cosA, sinA, kx);
    S[0].pt.add(offset);

    // RT
    S[1].set(SZ.x, 0.f, RBt.x, LTt.y);
    S[1].rotate_pt(pivot, cosA, sinA, kx);
    S[1].pt.add(offset);
    // RB
    S[2].set(SZ.x, SZ.y, RBt.x, RBt.y);
    S[2].rotate_pt(pivot, cosA, sinA, kx);
    S[2].pt.add(offset);
    // LB
    S[3].set(0.f, SZ.y, LTt.x, RBt.y);
    S[3].rotate_pt(pivot, cosA, sinA, kx);
    S[3].pt.add(offset);

    for (int i = 0; i < 4; ++i)
        UI().ClientToScreenScaled(S[i].pt);

    sPoly2D D;
    sPoly2D* R = UICanvas::Recording() ? &S : UI().ScreenFrustum().ClipPoly(S, D);
    if (R)
        quads.Poly(*R, dwColor);
}

//---from static-item

void CUIStaticItem::Render()
{
    VERIFY(g_bRendering);
    UIQuads quads;
    RenderInternal(vPos, quads);
    quads.Draw(hShader, UI().m_currentPointType);
}

void CUIStaticItem::Render(float angle)
{
    VERIFY(g_bRendering);
    UIQuads quads;
    RenderInternal(angle, quads);
    quads.Draw(hShader, UI().m_currentPointType);
}

void CUIStaticItem::CreateShader(LPCSTR tex, LPCSTR sh)
{
    m_texture = tex;
    m_shader = sh;
    m_given = {};
    hShader->create(sh, tex);
    uFlags.set(flValidSize, FALSE);
    uFlags.set(flValidTextureRect, FALSE);
    Changed();
}
