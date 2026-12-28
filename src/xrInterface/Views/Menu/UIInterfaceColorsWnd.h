// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/UIMessages.h"

class CUI3tButton;
class CUIColorPicker;
class CUIComboBox;
class CUIShape;

// The interface colours (Options -> Interface): a palette of ui_themes.xml, and the two seeds of the game windows' palette,
// main and accent, set by hand over it. What is tried is seen at once on a sample of a game window, chosen from a drop-down
// (ui_interface_colors*.xml). Applied, it is kept (ui_theme, ui_color_main, ui_color_accent) and the game's windows are made
// anew; the way back puts back what the window opened with. The window itself keeps the colours it was made in.
class CUIInterfaceColorsWnd final : public CUIDialogWnd, public CUIWndCallback
{
    using inherited = CUIDialogWnd;

public:
    CUIInterfaceColorsWnd();
    ~CUIInterfaceColorsWnd() override;

    bool Init();
    void Show(bool status) override;
    void Update() override;
    void Draw() override;
    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboardAction) override;
    CUIWindow* PadEntry() override;
    pcstr GetDebugType() override { return "CUIInterfaceColorsWnd"; }

private:
    static constexpr u8 Targets = 2;

    struct SColors
    {
        shared_str palette;
        u32 seed[Targets]{};
        bool chosen[Targets]{}; // by hand; else it is the palette's own

        bool operator==(const SColors&) const = default;
    };
    struct SPaletteRow
    {
        shared_str name;
        CUI3tButton* button;
    };

    static SColors Now();
    static void Try(const SColors& colors);
    void BuildPalettes();
    void SelectTarget(u8 target);
    // `all`: the one under the cursor too, which may be pressed just now.
    void ShowChoice(bool all);
    void OnPicked(u32 color);
    void BuildPreview();
    void TakeDefaults();
    void Close(bool apply);
    void OnTemplate(CUIWindow*, void*);
    void OnTarget(CUIWindow* window, void*);
    void OnPalette(CUIWindow* window, void*);

    CUIXml m_xml;
    CUIComboBox* m_template{};
    CUIWindow* m_preview{};
    CUIWindow* m_shown{}; // the sample on show
    CUI3tButton* m_targets[Targets]{};
    CUIShape* m_swatches[Targets]{};
    CUIColorPicker* m_picker{};
    xr_vector<SPaletteRow> m_palettes;

    SColors m_before;
    // colours are being tried: they leave with the window unless applied
    bool m_trying{};
    u8 m_target{};
    bool m_padSigns{};
    bool m_previewDirty{};
    u32 m_previewBuiltAt{};
};
