#pragma once
#include "xrUICore/ui_defs.h"
#include "xrCore/_flags.h"
#include "xrCore/_vector2.h"

class CUIWindow;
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
    CUIWindow* m_owner{};

    void Changed();
    template <class Field>
    void Change(Field& field, const Field& value)
    {
        if (!memcmp(&field, &value, sizeof(Field)))
            return;
        field = value;
        Changed();
    }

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
    void SetShader(const ui_shader& sh)
    {
        hShader = sh;
        m_given = {};
        Changed();
    }
    // The picture as its name was given, and whether it is a part of a sheet. A script may give the same one every frame.
    void Give(const shared_str& picture, const shared_str& shader, bool of_sheet) { m_given = {picture, shader, of_sheet}; }
    bool Holds(const shared_str& picture, const shared_str& shader) const
    {
        return m_given.picture.size() && m_given.picture == picture && m_given.shader == shader;
    }
    bool OfSheet() const { return m_given.of_sheet; }
    const shared_str& GivenPicture() const { return m_given.picture; }
    // The window that shows the item: it is stale when the item changes.
    void SetOwner(CUIWindow* owner) { m_owner = owner; }
    void Render();
    void Render(float angle);

    IC void SetPos(float left, float top) { Change(vPos, Fvector2{left, top}); }
    IC float GetPosX() const { return vPos.x; }
    IC float GetPosY() const { return vPos.y; }
    IC void SetTextureColor(u32 clr) { Change(dwColor, clr); }
    IC u32 GetTextureColor() const { return dwColor; }
    ui_shader& GetShader() { return hShader; }

public:
    CUIStaticItem();
    IC void SetSize(const Fvector2& sz)
    {
        Change(vSize, sz);
        uFlags.set(flValidSize, true);
    }
    void SetTextureRect(const Frect& r)
    {
        Change(TextureRect, r);
        uFlags.set(flValidTextureRect, true);
        m_given = {};
    }
    const Frect& GetTextureRect() const { return TextureRect; };
    IC Fvector2 GetSize() const { return vSize; }
    void SetHeadingPivot(const Fvector2& p, const Fvector2& offset, bool fixedLT);
    void ResetHeadingPivot();
    IC bool GetFixedLTWhileHeading() const { return uFlags.test(flFixedLTWhileHeading); }
    Fvector2 GetHeadingPivot() const { return vHeadingPivot; }
    IC void SetMirrorMode(EUIMirroring m) { Change(eMirrorMode, m); }
    IC EUIMirroring GetMirrorMode() const { return eMirrorMode; }

private:
    // The part of the texture shown, 0..1, and the size of its texel.
    Frect TextureCoords(Fvector2& texel);
    void RenderInternal(const Fvector2& pos, UIQuads& quads);
    void RenderInternal(float angle, UIQuads& quads);

    struct Given
    {
        shared_str picture, shader;
        bool of_sheet{};
    };

    shared_str m_texture;
    shared_str m_shader;
    Given m_given;
};
