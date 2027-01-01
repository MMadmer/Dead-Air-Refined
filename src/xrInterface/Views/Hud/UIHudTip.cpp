// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIHudTip.h"

#include "xrLocalization/TextSigns.h"
#include "xrInterface/Views/Hud/UIHudLook.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/Icons.h"
#include "xrInterface/Views/Kit/TunedLook.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
using Kind = SUIShapeStyle::Kind;

struct TipLook
{
    struct Act
    {
        Kind sign{};
        bool crossed{}; // it is the thing that is missing
    };
    std::array<Act, size_t(ui::HudAct::Switch) + 1> acts;
    Kind crossing{}, drag{}, kill{};
    float gap, apart, hold_ring, hold_opacity;
    u32 thing_opacity;
    shared_str color, refused_color;
    void Read(const Tuning::Section& in)
    {
        constexpr pcstr names[] = {"words", "take", "search", "talk", "door", "locked", "skin", "no_knife", "drive", "sleep",
            "fire", "switch"};
        static_assert(std::size(names) == size_t(ui::HudAct::Switch) + 1);
        xr_vector<shared_str> crossed;
        in(crossed, "crossed");
        for (size_t i = 0; i < std::size(names); ++i)
        {
            ui::tuned::Sign(in, acts[i].sign, names[i]);
            acts[i].crossed = std::ranges::any_of(crossed, [name = names[i]](const shared_str& act) { return !xr_strcmp(act, name); });
        }
        ui::tuned::Sign(in, crossing, "crossing");
        ui::tuned::Sign(in, drag, "drag");
        ui::tuned::Sign(in, kill, "kill");
        in(gap, "gap");
        in(apart, "apart");
        in(hold_ring, "hold_ring");
        in(hold_opacity, "hold_opacity");
        in(thing_opacity, "thing_opacity", 0, 255);
        in(color, "color");
        in(refused_color, "refused_color");
    }
};
const Tuning::Table<TipLook> g_tip_look{"engine_hud_look_tip"};
} // namespace

// The keys and the signs, round the middle of the window. As high as the sign.
class CUIHudTip::Action final : public CUIWindow
{
public:
    Action(CUIXml& xml, pcstr path) : CUIWindow(path)
    {
        CUIXmlInit::InitWindow(xml, path, 0, this);
        m_key = xml.ReadAttribFlt(path, 0, "key", GetHeight());
        m_gap = xml.ReadAttribFlt(path, 0, "gap", g_tip_look->gap);
        m_apart = xml.ReadAttribFlt(path, 0, "apart", g_tip_look->apart);
        Show(false);
    }

    void Tell(const ui::HudTip& tip, float words, bool kills)
    {
        Change(m_tip, tip);
        Change(m_words, words);
        Change(m_kills, kills);
    }
    void Hold(float share) { Change(m_held, share); }
    // How much more of the row it makes with the words stands before them than after them.
    float KeyRoom() const { return Wide(Key()) - KillRoom(); }

    void Draw() override
    {
        const float kx = UICore::get_current_kx();
        const float sign = GetHeight();
        const bool any = m_tip.text.size() != 0, words = any && m_tip.act == ui::HudAct::None;
        // What is carried away needs the other key as well, or the same one held on a gamepad.
        const bool pad = UIPadGlyph::InUse();
        const int use = Key(), with = pad ? 0 : m_tip.drag_key;

        float width = Wide(use) + (words ? m_words : any ? sign * kx : 0.f) + KillRoom();
        if (m_tip.drag_key)
            width += m_apart + Wide(with) + Wide(use) + sign * kx;

        Fvector2 at = GetAbsoluteCenterPos();
        at.x -= width * 0.5f;

        const auto draw_key = [&](int key, bool held)
        {
            if (!key)
                return;
            const float across = UIPadGlyph::Width(key, m_key);
            if (held)
                DrawHeld({at.x + across * 0.5f, at.y});
            UIPadGlyph::DrawHint(key, "", at, m_key);
            at.x += across + m_gap;
        };
        const auto draw_sign = [&](Kind kind, u32 color)
        {
            UIShape::Draw(ui::hud_look::Square({at.x + sign * kx * 0.5f, at.y}, sign), ui::hud_look::Sign(kind, color));
            at.x += sign * kx;
        };

        draw_key(use, false);
        const TipLook& look = *g_tip_look;
        const TipLook::Act& act = look.acts[size_t(m_tip.act)];
        const u32 plain = ui::hud_look::Color(look.color.c_str()), bad = ui::hud_look::Color(look.refused_color.c_str());
        if (words)
            at.x += m_words;
        else if (any && act.crossed)
        {
            draw_sign(act.sign, plain);
            at.x -= sign * kx;
            draw_sign(look.crossing, bad);
        }
        else if (any)
            draw_sign(act.sign, m_tip.refused ? bad : plain);

        if (m_tip.drag_key)
        {
            at.x += m_apart;
            draw_key(with, false);
            draw_key(use, pad);
            draw_sign(look.drag, plain);
        }

        if (const int strike = KillKey())
        {
            if (any)
                at.x += m_apart;
            draw_key(strike, false);
            draw_sign(look.kill, plain);
        }
    }

    pcstr GetDebugType() override { return "CUIHudTip::Action"; }

private:
    float Wide(int key) const { return key ? UIPadGlyph::Width(key, m_key) + m_gap : 0.f; }

    int KillKey() const
    {
        const int key = m_kills ? GetActionDik(kWPN_4, UIPadGlyph::InUse() ? 2 : 0) : 0;
        return key == SDL_SCANCODE_UNKNOWN ? 0 : key;
    }
    float KillRoom() const
    {
        const int key = KillKey();
        return !key ? 0.f : (m_tip.text.size() ? m_apart : 0.f) + Wide(key) + GetHeight() * UICore::get_current_kx();
    }

    int Key() const
    {
        if (!m_tip.text.size())
            return 0;
        // Words with the sign of a key in them need no key beside them.
        if (m_tip.refused || (m_tip.act == ui::HudAct::None && strchr(m_tip.text.c_str(), GAME_ACTION_MARK)))
            return 0;
        const int key = GetActionDik(kUSE, UIPadGlyph::InUse() ? 2 : 0);
        return key == SDL_SCANCODE_UNKNOWN ? 0 : key;
    }

    // The ring of a key that is held fills up while it is.
    void DrawHeld(const Fvector2& centre) const
    {
        const SUIShapeSkin* const skin = UITheme::Skin("hud_hold");
        if (!skin)
            return;
        const Frect place = ui::hud_look::Square(centre, m_key * g_tip_look->hold_ring);
        SUIShapeStyle ring = skin->looks[SUIShapeSkin::Normal];
        ring.fraction = 0.f;
        ring.gap = PI_MUL_2;
        const u32 color = ring.fill;
        ring.fill = ui::hud_look::Faded(color, g_tip_look->hold_opacity);
        UIShape::Draw(place, ring);
        if (m_held > 0.f)
        {
            ring.fill = color;
            ring.fraction = m_held * PI;
            ring.gap = m_held * PI_MUL_2;
            UIShape::Draw(place, ring);
        }
    }

    ui::HudTip m_tip;
    float m_words{}, m_held{};
    bool m_kills{};
    float m_key{}, m_gap{}, m_apart{};
};

CUIHudTip::CUIHudTip(CUIXml& xml) : CUIWindow("CUIHudTip")
{
    SetWndRect(Frect{{0.f, 0.f}, {UI_BASE_WIDTH, UI_BASE_HEIGHT}});
    SetAutoDelete(true);
    StayAwake(true);

    m_thing = xr_new<CUIItemIcon>("pick_up_item");
    m_thing->SetAutoDelete(true);
    CUIXmlInit::InitStatic(xml, "pick_up_item", 0, m_thing);
    m_thing->SetTextureColor(color_rgba(255, 255, 255, g_tip_look->thing_opacity));
    AttachChild(m_thing);

    if (xml.NavigateToNode("quick_action", 0))
    {
        m_action = xr_new<Action>(xml, "quick_action");
        m_action->SetAutoDelete(true);
        AttachChild(m_action);
        m_words = xr_new<CUIHudText>("quick_info");
        m_words->SetAutoDelete(true);
        CUIXmlInit::InitStatic(xml, "quick_info", 0, m_words);
        AttachChild(m_words);
    }
    else
        m_words = UIHelper::CreateStatic(xml, "quick_info", this);

    ui::Hud& hud = ui::hud();
    m_binder.Bind(hud.tip, [this](const ui::HudTip&) { ShowTip(); });
    m_binder.Bind(hud.kills, [this](bool) { ShowTip(); });
    m_binder.Bind(hud.pointed, [this](const std::optional<ui::ItemView>&) { ShowThing(); });
    m_binder.Bind(hud.told, [this](bool) { ShowThing(); });
    m_binder.Bind(hud.holding, [this](float share)
    {
        if (m_action)
            m_action->Hold(share);
    });
}

void CUIHudTip::ShowTip()
{
    const ui::HudTip& tip = ui::hud().tip;
    const bool kills = ui::hud().kills;
    const bool any = tip.text.size() != 0;
    const bool words = any && (!m_action || tip.act == ui::HudAct::None);
    m_words->Show(words);
    m_words->SetText(words ? tip.text.c_str() : "");
    if (std::exchange(m_object, tip.object) != tip.object)
        m_words->ResetColorAnimation();
    if (!m_action)
        return;
    m_action->Show(any || kills);
    m_action->Tell(tip, words ? ui::hud_look::WidthOf(*m_words) : 0.f, kills);
    PlaceWords();
}

// The words stand in the middle, a half of the key's room to the right: another device has a wider key or a narrower one.
void CUIHudTip::PlaceWords()
{
    if (!m_action || !m_words->IsShown())
        return;
    if (const float room = m_action->KeyRoom(); std::exchange(m_key_room, room) != room)
        m_words->SetTextOffset(room * 0.5f, m_words->TextItemControl()->GetTextOffset().y);
}

void CUIHudTip::ShowThing()
{
    const std::optional<ui::ItemView>& thing = ui::hud().pointed;
    m_thing->Show(thing && ui::hud().told);
    // As large as its place allows, never larger than its own pixels.
    if (thing)
        m_thing->Show(*thing, false, ui::icons::g_sheets->cell.y);
}

void CUIHudTip::Update()
{
    m_binder.Show(ui::hud());
    PlaceWords();
    CUIWindow::Update();
}
