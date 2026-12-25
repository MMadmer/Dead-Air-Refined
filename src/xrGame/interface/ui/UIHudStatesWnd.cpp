#include "StdAfx.h"
#include "interface/ui/UIHudStatesWnd.h"
#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "object/EntityCondition.h"
#include "item/CustomOutfit.h"
#include "item/Inventory.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/ProgressBar/UIProgressShape.h"
#include "interface/ui/UIXmlInit.h"
#include "interface/ui/UIHelper.h"
#include "xrUICore/arrow/ui_arrow.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "xrEngine/CustomHUD.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "base/hazard_math.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "object/item_brief.h"
#include "base/item_def.h"
#include "object/Level.h"
#include "xrEngine/IGame_Level.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/Static/UILanimController.h"
#include "xrUICore/Static/UIStaticItem.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUIHudStatesWnd::CUIHudStatesWnd() : CUIWindow(CUIHudStatesWnd::GetDebugType())
{
    m_health_blink = pSettings->read_if_exists<float>("actor_condition", "hud_health_blink", 0.f);
    clamp(m_health_blink, 0.0f, 1.0f);
}

void CUIHudStatesWnd::InitFromXml(CUIXml& xml, LPCSTR path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    XML_NODE stored_root = xml.GetLocalRoot();

    XML_NODE new_root = xml.NavigateToNode(path, 0);
    xml.SetLocalRoot(new_root);

    m_back = UIHelper::CreateStatic(xml, "back", this);
    m_back_v = UIHelper::CreateStatic(xml, "back_v", this, false);

    // XXX: replace with UIHelper
    if (xml.NavigateToNode("arrow"))
    {
        m_arrow = xr_new<UI_Arrow>();
        m_arrow->init_from_xml(xml, "arrow", this);
    }

    // XXX: replace with UIHelper
    if (xml.NavigateToNode("arrow_shadow"))
    {
        m_arrow_shadow = xr_new<UI_Arrow>();
        m_arrow_shadow->init_from_xml(xml, "arrow_shadow", this);
    }

    m_back_over_arrow = UIHelper::CreateStatic(xml, "back_over_arrow", this, false);
    m_static_health = UIHelper::CreateStatic(xml, "static_health", this, false);
    m_static_armor = UIHelper::CreateStatic(xml, "static_armor", this, false);
    m_static_weapon = UIHelper::CreateStatic(xml, "static_weapon", this, false);;

    CUIWindow* healthBarParent = this;
    CUIWindow* armorBarParent = this;
    CUIWindow* weaponsParent = this;
    if (m_static_health && m_static_armor)
    {
        healthBarParent = m_static_health;
        armorBarParent = m_static_armor;
    }
    if (m_static_weapon)
    {
        weaponsParent = m_static_weapon;
    }

    m_ui_health_bar = UIHelper::CreateProgressBar(xml, "progress_bar_health", healthBarParent);
    m_ui_stamina_bar = UIHelper::CreateProgressBar(xml, "progress_bar_stamina", this, false);
    m_ui_armor_bar = UIHelper::CreateProgressBar(xml, "progress_bar_armor", armorBarParent, false);

    if (m_static_armor || m_ui_armor_bar)
    {
        R_ASSERT3(m_static_armor && m_ui_armor_bar,
            "Please, provide both [m_static_armor] and [m_ui_armor_bar] tags in xml file",
            xml.m_xml_file_name);
    }

    for (pcstr node : { "resist_back_rad", "resist_back_fire", "resist_back_acid", "resist_back_psi" })
        UIHelper::CreateStatic(xml, node, this, false);

    InitHazard(ALife::infl_rad, xml, "indik_rad", "ui_inGame2_triangle_Radiation_");
    InitHazard(ALife::infl_fire, xml, "indik_fire", "ui_inGame2_triangle_Fire_");
    InitHazard(ALife::infl_acid, xml, "indik_acid", "ui_inGame2_triangle_Biological_");
    InitHazard(ALife::infl_psi, xml, "indik_psi", "ui_inGame2_triangle_Psy_");

    m_danger_animation = xml.ReadAttrib("indik_rad", 0, "light_anim", "");

    m_ui_weapon_sign_ammo = UIHelper::CreateStatic(xml, "static_ammo", weaponsParent, false);

    m_ui_weapon_cur_ammo = UIHelper::CreateStatic(xml, "static_cur_ammo", this, false);
    m_ui_weapon_fmj_ammo = UIHelper::CreateStatic(xml, "static_fmj_ammo", this, false);
    m_ui_weapon_ap_ammo = UIHelper::CreateStatic(xml, "static_ap_ammo", this, false);
    m_ui_weapon_third_ammo = UIHelper::CreateStatic(xml, "static_third_ammo", this, false); //Alundaio: Option to display a third ammo type
    m_fire_mode = UIHelper::CreateStatic(xml, "static_fire_mode", this);
    m_ui_grenade = UIHelper::CreateStatic(xml, "static_grenade", this, false);

    m_ui_weapon_icon = UIHelper::CreateStatic(xml, "static_wpn_icon", weaponsParent);
    m_ui_weapon_icon->SetShader(InventoryUtilities::GetEquipmentIconsShader());

    m_progress_self = UIHelper::CreateProgressShape(xml, "progress", this, false);

    if ((m_bleeding = UIHelper::CreateStatic(xml, "bleeding", this, false)))
    {
        m_bleeding->Show(false);
    }

    ShowBrief();

    xml.SetLocalRoot(stored_root);
}

void CUIHudStatesWnd::InitHazard(ALife::EInfluenceType type, CUIXml& xml, pcstr node, pcstr texture)
{
    HazardIndicator& indicator = m_hazards[type];
    indicator.icon = UIHelper::CreateStatic(xml, node, this);
    indicator.color = indicator.icon->GetTextureColor();

    constexpr pcstr colors[] = { "white", "green", "yellow", "red" };
    for (u32 level = 0; level < std::size(colors); ++level)
    {
        string256 name;
        xr_sprintf(name, "%s%s", texture, colors[level]);
        if (CUITextureMaster::ItemExist(name))
            indicator.textures[level] = name;
    }
}

void CUIHudStatesWnd::Update()
{
    CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());
    if (!actor)
    {
        return;
    }

    UpdateHealth(actor);
    UpdateActiveItemInfo(actor);

    const HazardSense& sense = actor->hazards();
    ShowHazards(sense);
    if (m_arrow)
        m_arrow->SetNewValue(sense.Radiation());
    if (m_arrow && m_arrow_shadow)
        m_arrow_shadow->SetPos(m_arrow->GetPos());

    inherited::Update();
}

void CUIHudStatesWnd::UpdateHealth(CActor* actor)
{

    const bool drawInfo = psHUD_Flags.test(HUD_DRAW_INFO);
    m_ui_health_bar->Show(drawInfo);
    if (m_ui_stamina_bar)
        m_ui_stamina_bar->Show(drawInfo);

    const float cur_health = actor->GetfHealth();
    m_ui_health_bar->SetProgressPos(iCeil(cur_health * 100.0f * 35.f) / 35.f);
    if (_abs(cur_health - m_last_health) > m_health_blink)
    {
        m_last_health = cur_health;
        m_ui_health_bar->m_UIProgressItem.ResetColorAnimation();
    }

    if (m_ui_stamina_bar)
    {
        const float cur_stamina = actor->conditions().GetPower();
        m_ui_stamina_bar->SetProgressPos(iCeil(cur_stamina * 100.0f * 35.f) / 35.f);
        if (!actor->conditions().IsCantSprint())
        {
            m_ui_stamina_bar->m_UIProgressItem.ResetColorAnimation();
        }
    }

    if (m_static_armor && m_ui_armor_bar)
    {
        CCustomOutfit* outfit = actor->GetOutfit();
        if (outfit)
        {
            m_static_armor->Show(true);
            m_ui_armor_bar->Show(true);
            m_ui_armor_bar->SetProgressPos(outfit->GetCondition() * 100.0f);
        }
        else
        {
            m_static_armor->Show(false);
            m_ui_armor_bar->Show(false);
        }
    }

    if (m_bleeding)
    {
        if (actor->conditions().BleedingSpeed() > 0.01f)
            m_bleeding->Show(true);
        else
            m_bleeding->Show(false);
    }

    if (m_progress_self)
        m_progress_self->SetPos(actor->conditions().GetRadiation());
}

void CUIHudStatesWnd::UpdateActiveItemInfo(CActor* actor)
{
    const CInventoryItem* item = actor->inventory().ActiveItem();
    std::optional<ItemBrief> brief;
    // A weapon released under the hands (the arena takes its gun back as the fight ends) is not shown.
    if (item && item->m_pInventory && !item->object().getDestroy() && psHUD_Flags.test(HUD_DRAW_INFO))
        brief = item->Brief();

    if (brief == m_brief)
        return;
    m_brief = std::move(brief);
    ShowBrief();
}

void CUIHudStatesWnd::ShowBrief()
{
    const bool shown = m_brief.has_value();
    const ItemBrief brief = m_brief.value_or(ItemBrief{});

    struct Count
    {
        string16 text{};
        explicit Count(int count)
        {
            if (count == ItemBrief::UNLIMITED)
                xr_strcpy(text, "--");
            else if (count != ItemBrief::NONE)
                xr_sprintf(text, "%d", count);
        }
    };
    const auto tell = [shown](CUIStatic* place, pcstr text) {
        if (!place)
            return;
        place->Show(shown);
        place->SetText(text);
    };
    // The brighter one is what fires.
    const auto color = [](bool fires) { return color_rgba(238, 155, 23, fires ? 255 : 150); };

    SetAmmoIcon(brief.icon);
    tell(m_ui_weapon_cur_ammo, Count(brief.rounds).text);
    tell(m_fire_mode, brief.jammed ? "X" : brief.burst == ItemBrief::UNLIMITED ? "A" : Count(brief.burst).text);

    CUIStatic* const kinds[] = { m_ui_weapon_fmj_ammo, m_ui_weapon_ap_ammo, m_ui_weapon_third_ammo };
    for (int kind = 0; kind < int(std::size(kinds)); ++kind)
    {
        tell(kinds[kind], Count(brief.kinds[kind]).text);
        if (kinds[kind])
            kinds[kind]->SetTextColor(color(kind == brief.kind));
    }

    tell(m_ui_grenade, brief.grenades ? Count(brief.grenades).text : "X");
    if (m_ui_grenade)
        m_ui_grenade->SetTextColor(color(brief.launcher));

    if (m_ui_weapon_sign_ammo)
    {
        const bool counted = brief.rounds != ItemBrief::NONE && brief.total != ItemBrief::NONE;
        m_ui_weapon_sign_ammo->Show(counted);
        if (counted)
        {
            string64 text;
            xr_sprintf(text, "%s/%s", Count(brief.rounds).text, Count(brief.total).text);
            m_ui_weapon_sign_ammo->SetText(text);
            const bool narrow = UICore::is_widescreen() || xr_strlen(text) > 5;
            const auto& fonts = GEnv.UI->Font();
            m_ui_weapon_sign_ammo->SetFont(narrow ? fonts.pFontGraffiti22Russian : fonts.pFontGraffiti32Russian);
        }
    }
}

void CUIHudStatesWnd::SetAmmoIcon(const shared_str& sect_name)
{
    if (!sect_name.size())
    {
        m_ui_weapon_icon->Show(false);
        return;
    }
    m_ui_weapon_icon->Show(true);
    m_ui_weapon_icon->SetShader(InventoryUtilities::GetItemIconsShader(sect_name));

    const Frect texture_rect = item_icon(sect_name).texture_rect();
    m_ui_weapon_icon->GetUIStaticItem().SetTextureRect(texture_rect);
    m_ui_weapon_icon->SetStretchTexture(true);

    float w, h;
    h = texture_rect.height() * 0.8f;
    w = texture_rect.width() * 0.8f;
    // now perform only width scale for ammo, which (W)size >2
    if (texture_rect.width() > 2.01f * INV_GRID_WIDTH)
        w = INV_GRID_WIDTH * 1.5f;
    m_ui_weapon_icon->SetWidth(w * UI().get_current_kx());
    m_ui_weapon_icon->SetHeight(h);
}

void CUIHudStatesWnd::ShowHazards(const HazardSense& sense)
{
    using hazard::Level;

    for (u32 type = 0; type < m_hazards.size(); ++type)
    {
        HazardIndicator& indicator = m_hazards[type];
        const HazardSense::Reading& reading = sense.Get(ALife::EInfluenceType(type));
        if (indicator.shown == reading)
            continue;
        indicator.shown = reading;

        CUIStatic& icon = *indicator.icon;
        icon.SetColorAnimation(reading.level == Level::Danger && !reading.scripted ? m_danger_animation.c_str() : nullptr,
            LA_CYCLIC | LA_TEXTURECOLOR);

        // An interface with a green sign and no white one shows nothing where nothing is felt.
        const auto& textures = indicator.textures;
        const bool idle = reading.level == Level::None;
        icon.Show(!idle || (!reading.scripted && (textures[size_t(Level::None)] || !textures[size_t(Level::Covered)])));

        constexpr u32 colors[] = { color_rgba(255, 255, 255, 255), color_rgba(0, 255, 0, 255),
            color_rgba(255, 255, 0, 255), color_rgba(255, 0, 0, 255) };
        const shared_str& texture = textures[size_t(reading.level)];
        icon.SetTextureColor(texture ? indicator.color : colors[size_t(reading.level)]);
        if (texture)
            icon.InitTexture(texture.c_str());
    }
}

void CUIHudStatesWnd::DrawHazards(const HazardSense& sense)
{
    ShowHazards(sense);
    for (const HazardIndicator& indicator : m_hazards)
        if (indicator.icon->IsShown())
            indicator.icon->Draw();
}
