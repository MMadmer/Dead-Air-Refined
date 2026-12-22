#pragma once

#include "xrEngine/IGameFont.hpp"
#include "xrCommon/xr_vector.h"
#include "xrCore/_vector3d.h"
#ifdef DEBUG
#include "xrCore/xrstring.h"
#endif

namespace xray::render
{
namespace render_r6
{
class dxFontRender;
}
} // namespace xray::render

class IFontRender;

class ENGINE_API CGameFont final : public IGameFont
{
    friend class xray::render::render_r6::dxFontRender;

private:
    struct String
    {
        string1024 string;
        float x, y;
        float height;
        u32 c;
        EAligment align;
    };

protected:
    Fvector2 vHalfPixel;
    Ivector2 vTS;
    EAligment eCurrentAlignment;
    u8 uFlags;
    u32 dwCurrentColor;
    float fCurrentHeight;
    float fCurrentX, fCurrentY;
    Fvector2 vInterval;
    float fHeight;
    float fXStep;
    float fYStep;
    float fTCHeight;
    u32 nNumChars{ 256 };
    xr_vector<String> strings;
    Fvector* TCMap{};
    IFontRender* pFontRender;

protected:
    const Fvector& GetCharTC(u16 c) const { return TCMap[c]; }

public:
    CGameFont(pcstr section, u8 flags = 0);
    CGameFont(pcstr shader, pcstr texture, u8 flags = 0);
    ~CGameFont() override;

    void Initialize(pcstr shader, pcstr texture) override;
    void SetColor(u32 C) override { dwCurrentColor = C; }
    u32 GetColor() const override { return dwCurrentColor; }
    void SetHeightI(float S) override;
    void SetHeight(float S) override;
    float GetHeight() const override { return fCurrentHeight; };
    void SetInterval(float x, float y) override { vInterval.set(x, y); };
    void SetInterval(const Fvector2& v) override { vInterval.set(v); };
    void SetAligment(EAligment aligment) override { eCurrentAlignment = aligment; }
    float SizeOf_(pcstr s) override;
    float SizeOf_(const xr_wide_char* wsStr) override;
    float SizeOf_(const char cChar) override; // only ANSII
    float CurrentHeight_() override;
    void OutSetI(float x, float y) override;
    void OutSet(float x, float y) override;
    Fvector2 GetPosition() const override { return {fCurrentX, fCurrentY}; }
    void MasterOut(bool bCheckDevice, bool bUseCoords, bool bScaleCoords, bool bUseSkip, float _x, float _y,
        float _skip, pcstr fmt, va_list p) override;
    u32 smart_strlen(pcstr S) override;
    std::pair<u32, u32> get_actions_text_length(pcstr s) override; // returns count of actions plus total text size of all actions
    bool IsMultibyte() const override { return (uFlags & fsMultibyte); };
    u16 SplitByWidth(u16* puBuffer, u16 uBufferSize, float fTargetWidth, pcstr pszText) override;
    u16 GetCutLengthPos(float fTargetWidth, pcstr pszText) override;
    void OutI(float _x, float _y, pcstr fmt, ...) override;
    void Out(float _x, float _y, pcstr fmt, ...) override;
    void OutNext(pcstr fmt, ...) override;
    void OutNextVA(pcstr format, va_list args) override;
    void OutSkip(float val = 1.f) override;
    void OnRender() override;
    void Clear() override { strings.clear(); }
#ifdef DEBUG
    shared_str m_font_name;
#endif
};
