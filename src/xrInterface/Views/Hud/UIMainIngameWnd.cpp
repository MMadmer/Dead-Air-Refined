// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIMainIngameWnd.h"

#include "xrInterface/Views/Hud/UIArtefactPanel.h"
#include "xrInterface/Views/Hud/UIHudLook.h"
#include "xrInterface/Views/Hud/UIHudStatesWnd.h"
#include "xrInterface/Views/Hud/UIHudTasks.h"
#include "xrInterface/Views/Hud/UIHudTip.h"
#include "xrInterface/Views/Hud/UIMotionIcon.h"
#include "xrInterface/Views/Hud/UIZoneMap.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/TunedLook.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrEngine/AddedActions.h"
#include "xrEngine/CustomHUD.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UILanimController.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/UIQuads.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
constexpr u8 maingame_blinks = LA_CYCLIC | LA_ONLYALPHA | LA_TEXTURECOLOR;

constexpr pcstr maingame_signs[] = {"indicator_bleeding", "indicator_radiation", "indicator_starvation",
    "indicator_weapon_broken", "indicator_helmet_broken", "indicator_outfit_broken", "indicator_overweight"};
static_assert(std::size(maingame_signs) == size_t(ui::HudSign::Count));

struct SignLook
{
    struct Sign
    {
        shared_str texture;
        bool blinks{}; // the faster the worse
    };
    std::array<Sign, size_t(ui::HudSign::Count)> signs;
    std::array<shared_str, size_t(ui::HudDegree::High)> degrees, blinks; // of the degrees over None
    float clean_most, disk_fades;
    int blood_across, blood_down, effect_ends;
    shared_str effect_ends_blink;
    std::array<shared_str, ui::HudScriptSign::Worst + 1> script_colors;
    u32 used_up;
    void Read(const Tuning::Section& in)
    {
        constexpr pcstr names[] = {"bleeding", "radiation", "hunger", "weapon", "helmet", "outfit", "weight"};
        static_assert(std::size(names) == size_t(ui::HudSign::Count));
        xr_vector<shared_str> blinking;
        in(blinking, "blinking");
        for (size_t i = 0; i < std::size(names); ++i)
        {
            in(signs[i].texture, names[i]);
            signs[i].blinks = std::ranges::any_of(blinking, [name = names[i]](const shared_str& sign) { return !xr_strcmp(sign, name); });
        }
        in(degrees, "degrees");
        in(blinks, "blinks");
        in(clean_most, "clean_most", 0.f, 0.99f);
        in(blood_across, "blood_across", 1, 64);
        in(blood_down, "blood_down", 1, 64);
        in(effect_ends, "effect_ends");
        in(effect_ends_blink, "effect_ends_blink");
        in(script_colors, "script_colors");
        in(used_up, "used_up", 0, 255);
        in(disk_fades, "disk_fades", 0.01f);
    }
};
const Tuning::Table<SignLook> g_sign_look{"engine_hud_look_signs"};

constexpr pcstr maingame_boosts[] = {"indicator_booster_psy", "indicator_booster_radia", "indicator_booster_chem",
    "indicator_booster_wound", "indicator_booster_weight", "indicator_booster_health", "indicator_booster_power",
    "indicator_booster_rad"};
static_assert(std::size(maingame_boosts) == size_t(ui::HudBoost::Count));
} // namespace

// Blood at the edges of sight, the middle of it clean: the attribute "clean" of the sign of bleeding, how much of the way
// from the middle to an edge.
class CUIMainIngameWnd::Blood final : public CUIStatic
{
public:
    Blood(pcstr name, float clean) : CUIStatic(name), m_clean(std::min(clean, g_sign_look->clean_most)) {}

    // The texture is faint: the more blood, the more layers of it.
    void Layers(int count) { Change(m_layers, count); }

    void DrawTexture() override
    {
        Fvector2 pixels;
        if (!GetShader()->inited() || !GetShader()->GetBaseTextureResolution(pixels) || pixels.x <= 0.f || pixels.y <= 0.f)
            return;
        const int across = g_sign_look->blood_across, down = g_sign_look->blood_down;
        // A picture that is no part of a sheet is whole.
        const Frect frame = GetTextureRect().width() > 0.f ? GetTextureRect() : Frect{{0.f, 0.f}, pixels};
        const u32 color = GetTextureColor();
        Frect place;
        GetAbsoluteRect(place);

        const auto vertex = [&](int x, int y) -> UIVertex
        {
            const Fvector2 at{float(x) / float(across), float(y) / float(down)};
            const float far = std::min(Fvector2{at.x * 2.f - 1.f, at.y * 2.f - 1.f}.magnitude(), 1.f);
            const float share = clampr((far - m_clean) / (1.f - m_clean), 0.f, 1.f);
            Fvector2 screen;
            UI().ClientToScreenScaled(screen, place.lt.x + at.x * place.width(), place.lt.y + at.y * place.height());
            return {screen.x, screen.y, 0.f, ui::hud_look::Faded(color, share * share * (3.f - 2.f * share)),
                (frame.lt.x + at.x * frame.width()) / pixels.x, (frame.lt.y + at.y * frame.height()) / pixels.y};
        };

        UIQuads quads;
        for (int layer = 0; layer < m_layers; ++layer)
            for (int y = 0; y < down; ++y)
                for (int x = 0; x < across; ++x)
                    quads.Quad(vertex(x, y + 1), vertex(x, y), vertex(x + 1, y + 1), vertex(x + 1, y));
        quads.Draw(GetShader(), UI().m_currentPointType);
    }

private:
    float m_clean;
    int m_layers{1};
};

// The key of a quick slot, or the button of a gamepad in its place.
class CUIMainIngameWnd::QuickKey final : public CUIStatic
{
public:
    QuickKey(pcstr name, int index) : CUIStatic(name), m_index(index) {}

    void Name()
    {
        string32 text;
        const shared_str key = UIHelper::QuickSlotKey(size_t(m_index), "quick_use_str_%d");
        xr_strncpy(text, sizeof(text), key.c_str(), 3);
        if (text[2] == ',')
            text[2] = '\0';
        SetText(text);
    }

    void Draw() override
    {
        if (UIPadGlyph::InUse())
            UIPadGlyph::DrawInPlaceOf(*this, GetActionDik(QuickUseAction(size_t(m_index)), 2));
        else
            CUIStatic::Draw();
    }

private:
    int m_index;
};

CUIMainIngameWnd::CUIMainIngameWnd() : CUIWindow("CUIMainIngameWnd") { StayAwake(true); }

CUIMainIngameWnd::~CUIMainIngameWnd()
{
    ShowInvincible(false);
    xr_delete(m_invincible);
}

void CUIMainIngameWnd::Init()
{
    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "maingame.xml");
    CUIXmlInit::InitWindow(xml, "main", 0, this);
    m_boosts_right = xml.ReadAttribFlt("main", 0, "boosters_right", 0.f);
    m_boosts_step = xml.ReadAttribFlt("main", 0, "boosters_step", 0.f);
    Enable(false);

    InitSigns(xml);

    auto* const motion = xr_new<CUIMotionIcon>();
    m_zone_map = xr_new<CUIZoneMap>(motion->RoundMap());
    AttachChild(m_zone_map);
    if (motion->RoundMap())
    {
        m_zone_map->MapFrame().AttachChild(motion);
        motion->AttachToMinimap(m_zone_map->MapFrame().GetWndRect());
    }
    else
        AttachChild(motion);

    m_icons = UIHelper::CreateScrollView(xml, "icons_scroll_view", this);
    m_invincible = UIHelper::CreateStatic(xml, "invincible_static", nullptr);
    // Only the layout of a mod has it.
    m_disk = UIHelper::CreateStatic(xml, "disk_io", this, false);

    InitBoosts(xml);
    InitScriptSigns(xml);
    InitFlashingIcons(xml);

    if (xml.NavigateToNode("artefact_panel", 0))
    {
        m_belt = xr_new<CUIArtefactPanel>();
        m_belt->SetAutoDelete(true);
        m_belt->InitFromXML(xml, "artefact_panel", 0);
        AttachChild(m_belt);
    }

    m_states = xr_new<CUIHudStatesWnd>();
    m_states->SetAutoDelete(true);
    AttachChild(m_states);
    m_states->InitFromXml(xml, "hud_states");

    InitQuickSlots(xml);
    AttachChild(xr_new<CUIHudTasks>(xml));
    AttachChild(xr_new<CUIHudTip>(xml));

    ui::Hud& hud = ui::hud();
    m_binder.Bind(hud.alive, [this](bool) { Stale(); });
    m_binder.Bind(hud.signs, this, &CUIMainIngameWnd::ShowSigns);
    m_binder.Bind(hud.boosts, this, &CUIMainIngameWnd::ShowBoosts);
    m_binder.Bind(hud.named_boosts, this, &CUIMainIngameWnd::ShowNamedBoosts);
    m_binder.Bind(hud.script_signs, this, &CUIMainIngameWnd::ShowScriptSigns);
    m_binder.Bind(hud.invincible, this, &CUIMainIngameWnd::ShowInvincible);
    m_binder.Bind(hud.contact_came, [this](u32) { m_zone_map->AnimateContacts(); });
    m_binder.Watch(hud.quick, [this] { ShowQuickSlots(); });
}

void CUIMainIngameWnd::InitSigns(CUIXml& xml)
{
    for (size_t i = 0; i < m_signs.size(); ++i)
    {
        cpcstr node = maingame_signs[i];
        SSign& sign = m_signs[i];
        if (const float clean = xml.ReadAttribFlt(node, 0, "clean", 0.f); clean > 0.f)
        {
            sign.icon = sign.blood = xr_new<Blood>(node, clean);
            sign.icon->SetAutoDelete(true);
            CUIXmlInit::InitStatic(xml, node, 0, sign.icon);
            AttachChild(sign.icon);
        }
        else
            sign.icon = UIHelper::CreateStatic(xml, node, this, false);
        if (sign.icon)
            sign.icon->Show(false);
    }
}

void CUIMainIngameWnd::InitBoosts(CUIXml& xml)
{
    for (size_t i = 0; i < m_boosts.size(); ++i)
        m_boosts[i] = MakeBoost(xml, maingame_boosts[i]);
}

CUIMainIngameWnd::SBoost CUIMainIngameWnd::MakeBoost(CUIXml& xml, pcstr node)
{
    SBoost boost;
    boost.icon = UIHelper::CreateStatic(xml, node, this, false);
    if (!boost.icon)
        return boost;
    string128 path;
    boost.time = UIHelper::CreateStatic(xml, strconcat(path, node, ":time"), boost.icon, false);
    boost.color = boost.icon->GetTextureColor();
    boost.icon->Show(false);
    return boost;
}

// By a node of its own, which a module adds to the layout, or like the medicines of the game with another picture.
CUIMainIngameWnd::SBoost CUIMainIngameWnd::MakeNamedBoost(const ui::HudNamedBoost& boost)
{
    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "maingame.xml");
    string128 node;
    strconcat(node, "indicator_booster_", boost.name.c_str());
    if (xml.NavigateToNode(node, 0))
        return MakeBoost(xml, node);

    const auto model = std::ranges::find_if(maingame_boosts, [&xml](pcstr of) { return bool(xml.NavigateToNode(of, 0)); });
    if (m_boosts_right <= 0.f || model == std::end(maingame_boosts))
        return {};
    const SBoost made = MakeBoost(xml, *model);
    if (!made.icon)
        return made;
    SUIShapeStyle::Kind kind;
    if (!UIShape::FindKind(boost.icon.c_str(), kind))
    {
        made.icon->SetShapeSkin(nullptr);
        made.icon->InitTexture(boost.icon.c_str());
        made.icon->SetStretchTexture(true);
    }
    else if (SUIShapeSkin* const skin = made.icon->GetShapeSkin())
        skin->looks[SUIShapeSkin::Normal].kind = kind;
    else
    {
        auto sign = std::make_unique<SUIShapeSkin>();
        sign->looks[SUIShapeSkin::Normal] = ui::hud_look::Sign(kind, 0xFFFFFFFF);
        made.icon->SetShapeSkin(std::move(sign));
    }
    return made;
}

void CUIMainIngameWnd::InitScriptSigns(CUIXml& xml)
{
    constexpr pcstr root = "script_signs";
    auto& looks = ui::hud().sign_looks;
    looks.clear();
    const CONST_XML_NODE signs = xml.NavigateToNode(root, 0);
    for (CONST_XML_NODE child = signs ? signs->FirstElement() : nullptr; child; child = child->NextElement())
    {
        string256 path, part;
        strconcat(path, root, ":", child->Value());
        SScriptSign& sign = m_script_signs.emplace_back();
        sign.name = child->Value();
        sign.icon = UIHelper::CreateStatic(xml, path, this);
        sign.ring = UIHelper::CreateStatic(xml, strconcat(part, path, ":time"), sign.icon, false);
        sign.icon->Show(false);
        looks.push_back(sign.name);
    }
}

void CUIMainIngameWnd::InitQuickSlots(CUIXml& xml)
{
    string32 path;
    const auto path_of = [&path](pcstr format, int i) { xr_sprintf(path, format, i); return path; };
    int placed = 0;
    while (xml.NavigateToNode(path_of("quick_slot%d", placed), 0))
        ++placed;
    // The slots of a module that the layout has no places for go on with the row of those it has.
    int all = placed;
    while (placed >= int(AddedActions::OwnQuickSlots) && QuickUseAction(size_t(all)) != kNOTBINDED)
        ++all;

    for (int i = 0; i < all; ++i)
    {
        const int like = std::min(i, placed - 1);
        path_of("quick_slot%d", like);

        SQuickSlot& slot = m_quick.emplace_back();
        slot.icon = xr_new<CUIItemIcon>(path);
        slot.icon->SetAutoDelete(true);
        CUIXmlInit::InitStatic(xml, path, 0, slot.icon);
        AttachChild(slot.icon);
        xr_strcat(path, ":counter");
        slot.count = UIHelper::CreateStatic(xml, path, slot.icon);

        path_of("quick_slot%d_text", like);
        slot.key = xr_new<QuickKey>(path, i);
        slot.key->SetAutoDelete(true);
        CUIXmlInit::InitStatic(xml, path, 0, slot.key);
        AttachChild(slot.key);

        if (i < placed)
            continue;
        const Fvector2 last = m_quick[placed - 1].icon->GetWndPos(), before = m_quick[placed - 2].icon->GetWndPos();
        const Fvector2 moved{(last.x - before.x) * float(i - like), (last.y - before.y) * float(i - like)};
        for (CUIWindow* const part : std::initializer_list<CUIWindow*>{slot.icon, slot.key})
            part->SetWndPos({part->GetWndPos().x + moved.x, part->GetWndPos().y + moved.y});
    }
}

void CUIMainIngameWnd::InitFlashingIcons(CUIXml& xml)
{
    const XML_NODE stored_root = xml.GetLocalRoot();
    xml.SetLocalRoot(xml.NavigateToNode("flashing_icons"));
    constexpr pcstr node = "flashing_icon";
    const int count = xml.GetNodesNum("", 0, node);
    for (int i = 0; i < count; ++i)
    {
        const shared_str type = xml.ReadAttrib(node, i, "type", "none");
        const bool mail = type == "mail";
        R_ASSERT3(mail || type == "pda", "Unknown type of a flashing icon of the HUD", type.c_str());
        CUIStatic*& icon = m_flashing[mail ? efiMail : efiPdaTask];
        R_ASSERT3(!icon, "Two flashing icons of the HUD of one type", type.c_str());
        icon = UIHelper::CreateStatic(xml, node, i, this);
        icon->Show(false);
    }
    xml.SetLocalRoot(stored_root);
}

void CUIMainIngameWnd::SetFlashIconState_(EFlashingIcons type, bool enable)
{
    R_ASSERT2(m_flashing[type], "The HUD has no flashing icon of this type");
    m_flashing[type]->Show(enable);
}

void CUIMainIngameWnd::ShowSigns(const std::array<ui::HudDegree, size_t(ui::HudSign::Count)>& signs)
{
    const SignLook& tuned = *g_sign_look;
    for (size_t i = 0; i < m_signs.size(); ++i)
    {
        const size_t degree = size_t(signs[i]);
        const SSign& sign = m_signs[i];
        if (!sign.icon)
            continue;
        // A sign may stand off the screen: the layout keeps its node for the modules and shows nothing of it.
        Frect place;
        sign.icon->GetAbsoluteRect(place);
        const bool seen = degree != 0 && place.lt.x < UI_BASE_WIDTH && place.lt.y < UI_BASE_HEIGHT;
        sign.icon->Show(seen);
        if (!seen)
            continue;
        string128 texture;
        strconcat(texture, tuned.signs[i].texture.c_str(), tuned.degrees[degree - 1].c_str());
        sign.icon->InitTexture(texture);
        if (tuned.signs[i].blinks)
            sign.icon->SetColorAnimation(tuned.blinks[degree - 1].c_str(), maingame_blinks);
        if (sign.blood)
            sign.blood->Layers(int(degree));
    }
}

void CUIMainIngameWnd::ShowBoost(SBoost& boost, const int left, const int whole)
{
    if (!boost.icon)
        return;
    boost.icon->Show(left > 0);
    if (const bool ends = left > 0 && left <= g_sign_look->effect_ends; std::exchange(boost.ends, ends) != ends)
    {
        boost.icon->SetColorAnimation(ends ? g_sign_look->effect_ends_blink.c_str() : nullptr, maingame_blinks);
        if (!ends)
            boost.icon->SetTextureColor(boost.color);
    }
    if (left > 0 && boost.time)
        UIHelper::TellTimeLeft(*boost.time, left, whole);
}

void CUIMainIngameWnd::ShowBoosts(const std::array<ui::HudBoostView, size_t(ui::HudBoost::Count)>& boosts)
{
    for (size_t i = 0; i < m_boosts.size(); ++i)
        ShowBoost(m_boosts[i], boosts[i].left, boosts[i].whole);
    LayEffects();
}

void CUIMainIngameWnd::ShowNamedBoosts(const xr_vector<ui::HudNamedBoost>& boosts)
{
    for (const ui::HudNamedBoost& boost : boosts)
    {
        if (std::ranges::find(m_named_boosts, boost.name, &SNamedBoost::name) == m_named_boosts.end())
            m_named_boosts.push_back({boost.name, MakeNamedBoost(boost)});
    }
    for (SNamedBoost& shown : m_named_boosts)
    {
        const auto boost = std::ranges::find(boosts, shown.name, &ui::HudNamedBoost::name);
        ShowBoost(shown.boost, boost == boosts.end() ? 0 : boost->left, boost == boosts.end() ? 0 : boost->whole);
    }
    LayEffects();
}

void CUIMainIngameWnd::ShowScriptSigns(const xr_vector<ui::HudScriptSign>& signs)
{
    for (const SScriptSign& shown : m_script_signs)
    {
        const auto sign = std::ranges::find(signs, shown.name, &ui::HudScriptSign::name);
        shown.icon->Show(sign != signs.end());
        if (sign == signs.end())
            continue;
        const u32 color = ui::hud_look::Color(g_sign_look->script_colors[size_t(sign->degree)].c_str());
        shown.icon->SetTextureColor(color);
        SUIShapeSkin* const skin = shown.ring ? shown.ring->GetShapeSkin() : nullptr;
        if (!skin)
            continue;
        SUIShapeStyle& dial = skin->looks[SUIShapeSkin::Normal];
        dial.fraction = float(sign->degree) / float(ui::HudScriptSign::Worst);
        dial.fill = subst_alpha(color, color_get_A(dial.fill));
        shown.ring->Stale();
    }
    LayEffects();
}

// One beside another from the right edge: the medicines, then what the scripts tell.
void CUIMainIngameWnd::LayEffects()
{
    if (m_boosts_right <= 0.f)
        return;
    float x = m_boosts_right;
    const auto lay = [this, &x](CUIStatic* icon)
    {
        if (!icon || !icon->IsShown())
            return;
        icon->SetWndPos({x - icon->GetWidth(), icon->GetWndPos().y});
        x -= m_boosts_step;
    };
    for (size_t i = m_boosts.size(); i-- > 0;)
        lay(m_boosts[i].icon);
    for (const SNamedBoost& named : m_named_boosts)
        lay(named.boost.icon);
    for (const SScriptSign& sign : m_script_signs)
        lay(sign.icon);
}

void CUIMainIngameWnd::ShowQuickSlots()
{
    const auto& slots = ui::hud().quick;
    for (size_t i = 0; i < m_quick.size(); ++i)
    {
        const SQuickSlot& shown = m_quick[i];
        const ui::QuickSlotView slot = i < slots.Size() ? slots[i] : ui::QuickSlotView{};
        const bool filled = slot.section.size() != 0;
        // Of a module that this game is not for.
        shown.key->Show(i < slots.Size() || slots.Size() == 0);
        shown.icon->TextureOn();
        shown.icon->SetTextureColor(color_rgba(255, 255, 255, !filled ? 0 : slot.count ? 255 : g_sign_look->used_up));
        shown.count->Show(filled && slot.count);
        if (!filled)
            continue;
        shown.icon->Show(slot.item);
        string32 text;
        xr_sprintf(text, "x%u", slot.count);
        shown.count->SetText(text);
    }
}

void CUIMainIngameWnd::ShowInvincible(bool invincible)
{
    if (!m_invincible || invincible == (m_invincible->GetParent() != nullptr))
        return;
    m_invincible->Show(invincible);
    if (invincible)
        m_icons->AddWindow(m_invincible, false);
    else
        m_icons->RemoveWindow(m_invincible);
}

void CUIMainIngameWnd::ShowDisk()
{
    if (!m_disk)
        return;
    if (FS.dwOpenCounter.exchange(0) > 0)
        m_disk_at = Device.fTimeGlobal;
    const float left = m_disk_at < 0.f ? 0.f : 1.f - (Device.fTimeGlobal - m_disk_at) / g_sign_look->disk_fades;
    m_disk->Show(left > 0.f);
    if (left > 0.f)
        m_disk->SetTextureColor(color_rgba(255, 255, 255, u32(iFloor(std::min(left, 1.f) * 255.f))));
}

void CUIMainIngameWnd::Update()
{
    m_binder.Show(ui::hud());
    if (const u32 texts = CStringTable::Revision(); std::exchange(m_texts, texts) != texts)
        for (const SQuickSlot& slot : m_quick)
            slot.key->Name();
    if (const float moved = ui::hud_look::KeepSafe(*this, m_kept); moved != 0.f && m_boosts_right > 0.f)
    {
        m_boosts_right -= moved * UI_BASE_WIDTH;
        LayEffects();
    }
    ShowDisk();
    m_zone_map->Show(psHUD_Flags.test(HUD_DRAW_MAP));
    if (m_belt && m_belt->ByOption())
        m_belt->Show(g_hud_belt != 0);
    m_map_shown = true;
    CUIWindow::Update();
}

void CUIMainIngameWnd::Draw()
{
    if (ui::hud().alive)
        CUIWindow::Draw();
}

void CUIMainIngameWnd::DrawMainIndicatorsForInventory()
{
    m_binder.Show(ui::hud());
    if (!ui::hud().alive)
        return;
    for (const SQuickSlot& slot : m_quick)
        slot.icon->Paint();
    for (const SQuickSlot& slot : m_quick)
    {
        if (slot.key->IsShown())
            slot.key->Paint();
    }
    const auto paint = [](CUIStatic* icon)
    {
        if (!icon || !icon->IsShown())
            return;
        icon->Update();
        icon->Paint();
    };
    for (const SBoost& boost : m_boosts)
        paint(boost.icon);
    for (const SNamedBoost& named : m_named_boosts)
        paint(named.boost.icon);
    for (const SScriptSign& sign : m_script_signs)
        paint(sign.icon);
    m_states->PaintHazards();
}
