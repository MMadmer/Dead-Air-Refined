#pragma once
#include "xrUICore/ui_defs.h"
#include "xrCore/_flags.h"
#include "xrCore/_vector2.h"

class UIQuads;

enum class EUIMirroring : u8
{
    None,
    Horisontal,
    Vertical,
    Both
};

class CUIStaticItem
{
public:
    enum : u8
    {
        flValidSize = (1 << 0),
        flValidTextureRect = (1 << 1),
        flValidHeadingPivot = (1 << 2),
        flFixedLTWhileHeading = (1 << 3),
    };

    Frect TextureRect;
    Fvector2 vHeadingPivot;
    Fvector2 vHeadingOffset;
    Flags8 uFlags;
    EUIMirroring eMirrorMode{};

    Fvector2 vPos;
    Fvector2 vSize;
    u32 dwColor;

    ui_shader hShader;

    void CreateShader(LPCSTR tex, LPCSTR sh = "hud" DELIMITER "default");
    // what CreateShader made it of (empty for a shader set as it is)
    const shared_str& TextureName() const { return m_texture; }
    const shared_str& ShaderName() const { return m_shader; }
    void SetShader(const ui_shader& sh) { hShader = sh; };
    void Render();
    void Render(float angle);

    IC void SetPos(float left, float top) { vPos.set(left, top); }
    IC float GetPosX() const { return vPos.x; }
    IC float GetPosY() const { return vPos.y; }
    IC void SetTextureColor(u32 clr) { dwColor = clr; }
    IC u32 GetTextureColor() const { return dwColor; }
    ui_shader& GetShader() { return hShader; }

public:
    CUIStaticItem();
    IC void SetSize(const Fvector2& sz)
    {
        vSize.set(sz);
        uFlags.set(flValidSize, true);
    }
    void SetTextureRect(const Frect& r)
    {
        TextureRect = r;
        uFlags.set(flValidTextureRect, true);
    }
    const Frect& GetTextureRect() const { return TextureRect; };
    IC Fvector2 GetSize() const { return vSize; }
    void SetHeadingPivot(const Fvector2& p, const Fvector2& offset, bool fixedLT);
    void ResetHeadingPivot();
    IC bool GetFixedLTWhileHeading() const { return uFlags.test(flFixedLTWhileHeading); }
    Fvector2 GetHeadingPivot() const { return vHeadingPivot; }
    IC void SetMirrorMode(EUIMirroring m) { eMirrorMode = m; }
    IC EUIMirroring GetMirrorMode() const { return eMirrorMode; }

private:
    // The part of the texture shown, 0..1, and the size of its texel.
    Frect TextureCoords(Fvector2& texel);
    void RenderInternal(const Fvector2& pos, UIQuads& quads);
    void RenderInternal(float angle, UIQuads& quads);

    shared_str m_texture;
    shared_str m_shader;
};
