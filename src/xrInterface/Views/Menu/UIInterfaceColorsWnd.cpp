// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Menu/UIInterfaceColorsWnd.h"

#include "xrCore/Tuning.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_input.h"
#include "xrInterface/Model/Options.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Menu/UIColorPicker.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Buttons/UIBtnHint.h"
#include "xrUICore/ComboBox/UIComboBox.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"

namespace
{
constexpr pcstr color_seeds[] = { "main", "accent" };
constexpr pcstr color_commands[] = { "ui_color_main", "ui_color_accent" };

// configs\engine\interface_colours.ltx
struct ColoursLook
{
    u32 preview_every;
    float pad_key, pad_key_aside, sample_cell;
    Fvector4 badge;
    shared_str badge_font;
    float badge_font_size;

    void Read(const Tuning::Section& in)
    {
        in(preview_every, "preview_every");
        in(pad_key, "pad_key");
        in(pad_key_aside, "pad_key_aside");
        in(sample_cell, "sample_cell");
        in(badge, "badge");
        in(badge_font, "badge_font");
        in(badge_font_size, "badge_font_size");
    }
};
const Tuning::Table<ColoursLook> g_colours_look{"engine_interface_colours"};
} // namespace

CUIInterfaceColorsWnd::CUIInterfaceColorsWnd() : CUIDialogWnd("CUIInterfaceColorsWnd") {}
CUIInterfaceColorsWnd::~CUIInterfaceColorsWnd()
{
    // the game quit over the window: what was tried is not the player's choice (user.ltx is saved after)
    if (m_trying)
        Try(m_before);
}

bool CUIInterfaceColorsWnd::Init()
{
    if (!m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_interface_colors.xml", false))
        return false;

    CUIXmlInit::InitWindow(m_xml, "main", 0, this);
    m_preview = UIHelper::CreateNormalWindow(m_xml, "preview", this);

    // the samples, by the drop-down
    m_template = xr_new<CUIComboBox>();
    m_template->SetAutoDelete(true);
    AttachChild(m_template);
    CUIXmlInit::InitComboBox(m_xml, "template", 0, m_template);
    const XML_NODE templates = m_xml.NavigateToNode("templates", 0);
    const XML_NODE root = m_xml.GetLocalRoot();
    m_xml.SetLocalRoot(templates);
    for (int i = 0, count = int(m_xml.GetNodesNum(templates, "template")); i < count; ++i)
        m_template->AddItem_(StringTable().translate(m_xml.ReadAttrib("template", i, "caption", "")).c_str(), i);
    m_xml.SetLocalRoot(root);
    m_template->SetItemIDX(0);
    Register(m_template);
    AddCallback(m_template, LIST_ITEM_SELECT, MakeDelegate<&CUIInterfaceColorsWnd::OnTemplate>(this));

    // main and accent: which one the picker sets, each with its colour
    for (u8 i = 0; i < Targets; ++i)
    {
        string64 node;
        xr_sprintf(node, "target_%s", color_seeds[i]);
        m_targets[i] = UIHelper::Create3tButton(m_xml, node, this);
        m_targets[i]->SetButtonAsSwitch(true);
        Register(m_targets[i]);
        AddCallback(m_targets[i], BUTTON_CLICKED, MakeDelegate<&CUIInterfaceColorsWnd::OnTarget>(this));
        xr_strcat(node, "_swatch");
        m_swatches[i] = UIHelper::CreateShape(m_xml, node, this);
    }

    BuildPalettes();

    m_picker = xr_new<CUIColorPicker>();
    m_picker->SetAutoDelete(true);
    AttachChild(m_picker);
    m_picker->InitPicker(m_xml, "picker");
    m_picker->onChange = [this](u32 color) { OnPicked(color); };

    InitHintStrip(m_xml);
    const auto changed = [this] { return m_trying && !(Now() == m_before); };
    AddInput({ .action = kUI_ACTION_1, .key = SDL_SCANCODE_BACKSPACE, .words = "st_da_colors_reset", .act = [this](int) { TakeDefaults(); } });
    AddInput({ .action = kUI_ACTION_2, .key = SDL_SCANCODE_LSHIFT, .words = "st_da_colors_ok", .act = [this](int) { Close(true); }, .can = changed });
    AddInput({ .action = kUI_TAB_PREV, .with = kUI_TAB_NEXT, .act = [this](int) { SelectTarget(m_target ? 0 : 1); } });
    return true;
}

// A row for each palette the theme knows: its two seeds and its name.
void CUIInterfaceColorsWnd::BuildPalettes()
{
    CUIScrollView* list = UIHelper::CreateScrollView(m_xml, "palettes", this);
    for (const UITheme::SPalette& palette : UITheme::Palettes())
    {
        auto* row = xr_new<CUI3tButton>();
        CUIXmlInit::Init3tButton(m_xml, "palette", 0, row);
        row->SetButtonAsSwitch(true);
        row->SetTextST(palette.title.c_str());
        for (const pcstr seed : color_seeds)
        {
            string64 node;
            CUIShape* swatch = UIHelper::CreateShape(m_xml, strconcat(node, "palette:", seed), row);
            if (const auto colour = palette.seeds.find(seed); swatch && colour != palette.seeds.end())
                swatch->style.Edit().fill = colour->second | 0xFF000000;
        }
        list->AddWindow(row, true);
        Register(row);
        AddCallback(row, BUTTON_CLICKED, MakeDelegate<&CUIInterfaceColorsWnd::OnPalette>(this));
        m_palettes.push_back({ palette.name, row });
    }
}

CUIInterfaceColorsWnd::SColors CUIInterfaceColorsWnd::Now()
{
    SColors now;
    now.palette = UITheme::Palette();
    for (u8 i = 0; i < Targets; ++i)
    {
        UITheme::Seed(color_seeds[i], now.seed[i]);
        now.chosen[i] = UITheme::SeedChosen(color_seeds[i]);
    }
    return now;
}

// The theme is read again with them: the sample shows them, the game's windows keep theirs until they are made anew.
void CUIInterfaceColorsWnd::Try(const SColors& colors)
{
    if (colors.palette.size())
        UITheme::ChoosePalette(colors.palette.c_str());
    for (u8 i = 0; i < Targets; ++i)
    {
        if (colors.chosen[i])
            UITheme::SetSeed(color_seeds[i], colors.seed[i]);
        else
            UITheme::ResetSeed(color_seeds[i]);
    }
}

CUIWindow* CUIInterfaceColorsWnd::PadEntry()
{
    const shared_str now = UITheme::Palette();
    const auto it = std::ranges::find(m_palettes, now, &SPaletteRow::name);
    return it != m_palettes.end() ? it->button : m_targets[0];
}

void CUIInterfaceColorsWnd::Show(bool status)
{
    if (status && !IsShown())
    {
        m_before = Now();
        m_trying = true;
        m_picker->FinishInput(false);
        SelectTarget(0);
        BuildPreview();
    }
    else if (!status && IsShown())
    {
        // closed without the button, however: the colours it opened with come back
        m_picker->FinishInput(false);
        if (std::exchange(m_trying, false))
            Try(m_before);
    }
    inherited::Show(status);
}

void CUIInterfaceColorsWnd::SelectTarget(u8 target)
{
    m_target = target;
    m_picker->SetOldColor(m_before.seed[target]);
    m_picker->SetColor(Now().seed[target]);
    ShowChoice(true);
}

// The mark of a palette leaves with the first colour set by hand.
void CUIInterfaceColorsWnd::ShowChoice(bool all)
{
    const auto mark = [all](CUI3tButton* button, bool on)
    {
        if (all || !button->CursorOverWindow())
            button->SetButtonState(on ? CUIButton::BUTTON_PUSHED : CUIButton::BUTTON_NORMAL);
    };
    const SColors now = Now();
    const bool by_hand = now.chosen[0] || now.chosen[1];
    for (const SPaletteRow& row : m_palettes)
        mark(row.button, !by_hand && row.name == now.palette);
    for (u8 i = 0; i < Targets; ++i)
    {
        mark(m_targets[i], i == m_target);
        if (!m_swatches[i])
            continue;
        SUIShapeStyle swatch = m_swatches[i]->style;
        swatch.fill = now.seed[i] | 0xFF000000;
        m_swatches[i]->style = swatch;
    }
}

void CUIInterfaceColorsWnd::OnPicked(u32 color)
{
    UITheme::SetSeed(color_seeds[m_target], color);
    ShowChoice(true);
    m_previewDirty = true;
}

void CUIInterfaceColorsWnd::Update()
{
    inherited::Update();
    if (m_padSigns != UIPadGlyph::InUse())
        Stale();
    ShowChoice(false);
    if (m_previewDirty && Device.dwTimeContinual - m_previewBuiltAt >= g_colours_look->preview_every)
        BuildPreview();
}

// The bumpers beside the two seeds they turn.
void CUIInterfaceColorsWnd::Draw()
{
    inherited::Draw();
    m_padSigns = UIPadGlyph::InUse();
    if (!m_padSigns)
        return;

    const float size = g_colours_look->pad_key;
    const float aside = size * g_colours_look->pad_key_aside * UI().get_current_kx();
    Frect first, last;
    m_targets[0]->GetAbsoluteRect(first);
    m_targets[Targets - 1]->GetAbsoluteRect(last);
    const float y = (first.lt.y + first.rb.y) * 0.5f;
    UIPadGlyph::Draw(GetActionDik(kUI_TAB_PREV, 2), { first.lt.x - aside, y }, size);
    UIPadGlyph::Draw(GetActionDik(kUI_TAB_NEXT, 2), { last.rb.x + aside, y }, size);
}

void CUIInterfaceColorsWnd::BuildPreview()
{
    m_previewDirty = false;
    m_previewBuiltAt = Device.dwTimeContinual;
    if (m_shown)
    {
        m_preview->DetachChild(m_shown);
        m_shown = nullptr;
    }

    const int index = std::max(m_template->GetSelectedIDX(), 0);
    const XML_NODE root = m_xml.GetLocalRoot();
    m_xml.SetLocalRoot(m_xml.NavigateToNode("templates", 0));
    auto* sample = xr_new<CUIWindow>("template");
    sample->SetAutoDelete(true);
    CUIXmlInit::InitWindow(m_xml, "template", index, sample);

    // the items: the picture of the section's own, its cells' plate under it and its number over it
    const float kx = UI().get_current_kx();
    m_xml.SetLocalRoot(m_xml.NavigateToNode("template", index));
    for (int i = 0, count = int(m_xml.GetNodesNum(m_xml.GetLocalRoot(), "item")); i < count; ++i)
    {
        const auto view = ui::options().sample(m_xml.ReadAttrib("item", i, "section", ""));
        if (!view)
            continue;
        const float cell = m_xml.ReadAttribFlt("item", i, "cell", g_colours_look->sample_cell);
        const bool turn = m_xml.ReadAttribInt("item", i, "turn", 0) != 0;
        const float fitW = m_xml.ReadAttribFlt("item", i, "fit_w", 0.f), fitH = m_xml.ReadAttribFlt("item", i, "fit_h", 0.f);

        // the footprint: turned upright as a slot shows a long one, shrunk into fit_w x fit_h and centred there
        float width = float(turn ? view->size.y : view->size.x) * cell * kx, height = float(turn ? view->size.x : view->size.y) * cell;
        if (fitW > 0.f && fitH > 0.f)
        {
            const float scale = std::min({ 1.f, fitW / width, fitH / height });
            width *= scale;
            height *= scale;
        }
        Frect r;
        r.lt.x = m_xml.ReadAttribFlt("item", i, "x", 0.f) + (fitW > 0.f ? (fitW - width) * 0.5f : 0.f);
        r.lt.y = m_xml.ReadAttribFlt("item", i, "y", 0.f) + (fitH > 0.f ? (fitH - height) * 0.5f : 0.f);
        r.rb.set(r.lt.x + width, r.lt.y + height);

        if (const SUIShapeSkin* plate = UITheme::Skin(m_xml.ReadAttrib("item", i, "plate", nullptr)))
        {
            auto* under = xr_new<CUIWindow>("plate");
            under->SetAutoDelete(true);
            under->SetWndRect(r);
            under->SetShapeSkin(std::make_unique<SUIShapeSkin>(*plate));
            sample->AttachChild(under);
        }
        auto* picture = xr_new<CUIItemIcon>("icon");
        picture->SetAutoDelete(true);
        picture->SetWndRect(r);
        picture->Show(*view, turn);
        sample->AttachChild(picture);

        if (const pcstr number = m_xml.ReadAttrib("item", i, "count", nullptr))
        {
            auto* badge = xr_new<CUIStatic>("count");
            badge->SetAutoDelete(true);
            const auto& [left, right, top, bottom] = g_colours_look->badge;
            badge->SetWndRect(Frect().set(r.lt.x + left * kx, r.rb.y - top, r.lt.x + right * kx, r.rb.y - bottom));
            if (const SUIShapeSkin* look = UITheme::Skin("badge"))
                badge->SetShapeSkin(std::make_unique<SUIShapeSkin>(*look));
            badge->SetFont(UI().Font().Find(g_colours_look->badge_font.c_str(), g_colours_look->badge_font_size));
            badge->SetTextAlignment(CGameFont::alCenter);
            badge->SetVTextAlignment(valCenter);
            u32 text = 0xFFFFFFFF;
            UITheme::Color("text", text);
            badge->SetTextColor(text);
            badge->SetText(number);
            sample->AttachChild(badge);
        }
    }
    // what floats over the items: hints, menus
    if (m_xml.NavigateToNode("over", 0))
    {
        auto* over = xr_new<CUIWindow>("over");
        over->SetAutoDelete(true);
        CUIXmlInit::InitWindow(m_xml, "over", 0, over);
        sample->AttachChild(over);
    }
    m_xml.SetLocalRoot(root);

    m_preview->AttachChild(sample);
    m_shown = sample;
}

void CUIInterfaceColorsWnd::OnTemplate(CUIWindow*, void*) { BuildPreview(); }

void CUIInterfaceColorsWnd::OnTarget(CUIWindow* window, void*) { SelectTarget(window == m_targets[0] ? 0 : 1); }

void CUIInterfaceColorsWnd::OnPalette(CUIWindow* window, void*)
{
    const auto it = std::ranges::find_if(m_palettes, [window](const SPaletteRow& row) { return row.button == window; });
    if (it == m_palettes.end())
        return;
    Try({ .palette = it->name });
    SelectTarget(m_target);
    BuildPreview();
}

// The first palette of the theme and its own colours.
void CUIInterfaceColorsWnd::TakeDefaults()
{
    m_picker->FinishInput(false);
    Try({ .palette = m_palettes.empty() ? shared_str() : m_palettes.front().name });
    SelectTarget(m_target);
    BuildPreview();
}

void CUIInterfaceColorsWnd::Close(bool apply)
{
    CUIComboBox::CloseOpenList();
    // a value being typed counts when applied
    m_picker->FinishInput(apply);
    if (apply)
    {
        m_trying = false;
        const SColors now = Now();
        string128 command;
        if (now.palette.size())
        {
            xr_sprintf(command, "ui_theme %s", now.palette.c_str());
            Console->Execute(command);
        }
        for (u8 i = 0; i < Targets; ++i)
        {
            // a seed set back to the palette's own is "default", so a change of the palette reaches it
            u32 own = 0;
            UITheme::DefaultSeed(color_seeds[i], own);
            const u32 seed = now.seed[i];
            if (!now.chosen[i] || (own & 0x00FFFFFF) == (seed & 0x00FFFFFF))
                xr_sprintf(command, "%s default", color_commands[i]);
            else
                xr_sprintf(command, "%s #%02X%02X%02X", color_commands[i], color_get_R(seed), color_get_G(seed), color_get_B(seed));
            Console->Execute(command);
        }
    }
    if (m_shown)
    {
        m_preview->DetachChild(m_shown);
        m_shown = nullptr;
    }
    HideDialog();

    if (!apply)
        return;
    Console->Execute("cfg_save");
    // the hints keep the look they were made with
    if (g_btnHint)
    {
        xr_delete(g_btnHint);
        xr_delete(g_statHint);
        g_btnHint = xr_new<CUIButtonHint>();
        g_statHint = xr_new<CUIButtonHint>();
    }
    ui::options().rebuild();
}

void CUIInterfaceColorsWnd::SendMessage(CUIWindow* window, s16 message, void* data)
{
    CUIWndCallback::OnEvent(window, message, data);
    inherited::SendMessage(window, message, data);
}

bool CUIInterfaceColorsWnd::OnKeyboardAction(int dik, EUIMessages keyboardAction)
{
    // a field or an open drop-down takes the keys first, Escape included
    if (inherited::OnKeyboardAction(dik, keyboardAction))
        return true;
    if (keyboardAction == WINDOW_KEY_PRESSED && (IsBinded(kQUIT, dik) || IsBinded(kUI_BACK, dik, EKeyContext::UI)))
    {
        Close(false);
        return true;
    }
    return false;
}
