#pragma once

#include <memory>
#include <string_view>

struct CFontManager : public CUIResetNotifier
{
    CFontManager();
    ~CFontManager();

    void Render();

    // hud font
    CGameFont* pFontMedium{};
    CGameFont* pFontDI{};

    CGameFont* pFontArial14{};
    CGameFont* pFontGraffiti19Russian{};
    CGameFont* pFontGraffiti22Russian{};
    CGameFont* pFontLetterica16Russian{};
    CGameFont* pFontLetterica18Russian{};
    CGameFont* pFontGraffiti32Russian{};
    CGameFont* pFontGraffiti50Russian{};
    CGameFont* pFontLetterica25{};
    CGameFont* pFontStat{};

    // The font a layout calls so; null for a name there is no font of. `size`: of its em, in units of the interface of 768
    // lines; nought: its own. A font lives as long as the manager and is the same for the same name and size.
    CGameFont* Find(std::string_view name, float size = 0.f);
    // The same for a name out of the data, where it has to be that of a font.
    CGameFont* Get(const shared_str& name);
    // Of a part of a window for which nobody has named one.
    CGameFont* Usual();

    void OnUIReset() override;

private:
    struct Known;
    struct Sized
    {
        const Known* known;
        float size;
        std::unique_ptr<CGameFont> font;
    };
    static const Known s_known[];
    xr_vector<Sized> m_sized;

    void InitializeFonts();
    static void InitializeFont(CGameFont*& font, const Known& known, float size);
};
