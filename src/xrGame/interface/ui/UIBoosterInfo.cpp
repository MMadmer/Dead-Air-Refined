#include "StdAfx.h"
#include "interface/ui/UIBoosterInfo.h"
#include "xrUICore/Static/UIStatic.h"
#include "Common/object_broker.h"
#include "object/EntityCondition.h"
#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "interface/ui/UIXmlInit.h"
#include "interface/ui/UIHelper.h"
#include "xrCommon/xr_hash_map.h"
#include "xrUICore/Static/UIShape.h"
#include "object/Level.h"
#include "xrEngine/IGame_Level.h"
#include "base/alife_space.h"
#include "xrUICore/Lines/UILines.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// Side storage preserves the legacy UI object layout.
xr_flat_hash_map<const CUIBoosterInfo*, UIBoosterInfoItem*> instantBleedingItems;
}

CUIBoosterInfo::CUIBoosterInfo() : CUIWindow(CUIBoosterInfo::GetDebugType()) {}

CUIBoosterInfo::~CUIBoosterInfo()
{
    if (const auto bleeding = instantBleedingItems.find(this); bleeding != instantBleedingItems.end())
    {
        xr_delete(bleeding->second);
        instantBleedingItems.erase(bleeding);
    }

    delete_data(m_booster_items);
    xr_delete(m_booster_satiety);
    xr_delete(m_booster_radiation);
    xr_delete(m_booster_anabiotic);
    xr_delete(m_booster_time);
    xr_delete(m_Prop_line);
}

constexpr pcstr boost_influence_caption[] =
{
    "ui_inv_health", "ui_inv_power", "ui_inv_radiation", "ui_inv_bleeding",
    "ui_inv_outfit_additional_weight", "ui_inv_outfit_radiation_protection", "ui_inv_outfit_telepatic_protection",
    "ui_inv_outfit_chemical_burn_protection", "ui_inv_outfit_burn_immunity", "ui_inv_outfit_shock_immunity",
    "ui_inv_outfit_radiation_immunity", "ui_inv_outfit_telepatic_immunity", "ui_inv_outfit_chemical_burn_immunity"
};

bool CUIBoosterInfo::InitFromXml(CUIXml& xml)
{
    LPCSTR base = "booster_params";
    XML_NODE stored_root = xml.GetLocalRoot();
    XML_NODE base_node = xml.NavigateToNode(base, 0);
    if (!base_node)
        return false;

    CUIXmlInit::InitWindow(xml, base, 0, this);
    xml.SetLocalRoot(base_node);

    m_Prop_line = UIHelper::CreateStatic(xml, "prop_line", this, false);
    m_Prop_line->SetAutoDelete(false);

    for (u32 i = 0; i < eBoostExplImmunity; ++i)
    {
        m_booster_items[i] = xr_new<UIBoosterInfoItem>();
        m_booster_items[i]->Init(xml, ef_boosters_section_names[i]);
        m_booster_items[i]->SetAutoDelete(false);

        m_booster_items[i]->SetCaption(StringTable().translate(boost_influence_caption[i]).c_str());

        xml.SetLocalRoot(base_node);
    }

    m_booster_satiety = xr_new<UIBoosterInfoItem>();
    m_booster_satiety->Init(xml, "boost_satiety");
    m_booster_satiety->SetAutoDelete(false);
    m_booster_satiety->SetCaption(StringTable().translate("ui_inv_satiety").c_str());
    xml.SetLocalRoot(base_node);

    auto [bleeding, inserted] = instantBleedingItems.try_emplace(this);
    if (!inserted)
        xr_delete(bleeding->second);
    bleeding->second = xr_new<UIBoosterInfoItem>();
    bleeding->second->Init(xml, "boost_bleeding_restore");
    bleeding->second->SetDisplayFormat(1250.0f, false, "st_ml_min",
        "ui_am_prop_restore_bleeding", "ui_am_prop_bleeding_restore");
    bleeding->second->SetAutoDelete(false);
    bleeding->second->SetCaption(StringTable().translate("ui_inv_bleeding").c_str());
    xml.SetLocalRoot(base_node);

    m_booster_radiation = xr_new<UIBoosterInfoItem>();
    m_booster_radiation->Init(xml, "boost_radiation_restore");
    m_booster_radiation->SetDisplayFormat(10000.0f, true, "st_msv",
        "ui_am_prop_radiation_protection", "ui_am_prop_radiation_immunity");
    m_booster_radiation->SetAutoDelete(false);
    m_booster_radiation->SetCaption(StringTable().translate("ui_inv_radiation").c_str());
    xml.SetLocalRoot(base_node);

    m_booster_anabiotic = xr_new<UIBoosterInfoItem>();
    m_booster_anabiotic->Init(xml, "boost_anabiotic");
    m_booster_anabiotic->SetAutoDelete(false);
    m_booster_anabiotic->SetCaption(StringTable().translate("ui_inv_survive_surge").c_str());
    xml.SetLocalRoot(base_node);

    m_booster_time = xr_new<UIBoosterInfoItem>();
    m_booster_time->Init(xml, "boost_time");
    m_booster_time->SetAutoDelete(false);
    m_booster_time->SetCaption(StringTable().translate("ui_inv_effect_time").c_str());

    xml.SetLocalRoot(stored_root);
    return true;
}

void CUIBoosterInfo::SetInfo(shared_str const& section)
{
    DetachAll();
    if (m_Prop_line)
        AttachChild(m_Prop_line);

    CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());
    if (!actor)
    {
        return;
    }

    float val = 0.0f, max_val = 1.0f, h = 0.0f;
    Fvector2 pos;
    if (m_Prop_line)
        h = m_Prop_line->GetWndPos().y + m_Prop_line->GetWndSize().y;

    for (u32 i = 0; i < eBoostExplImmunity; ++i)
    {
        if (pSettings->line_exist(section.c_str(), ef_boosters_section_names[i]))
        {
            val = pSettings->r_float(section, ef_boosters_section_names[i]);
            if (fis_zero(val))
                continue;

            auto type = static_cast<EBoostParams>(i);
            switch (type)
            {
            case eBoostHpRestore:
            case eBoostPowerRestore:
            case eBoostBleedingRestore:
            case eBoostMaxWeight:
                max_val = 1.0f;
                break;
            case eBoostRadiationRestore:
                max_val = -1.0f;
                break;
            case eBoostBurnImmunity:
                max_val = actor->conditions().GetZoneMaxPower(ALife::infl_fire);
                break;
            case eBoostShockImmunity:
                max_val = actor->conditions().GetZoneMaxPower(ALife::infl_electra);
                break;
            case eBoostRadiationImmunity:
            case eBoostRadiationProtection:
                max_val = actor->conditions().GetZoneMaxPower(ALife::infl_rad);
                break;
            case eBoostTelepaticImmunity:
            case eBoostTelepaticProtection:
                max_val = actor->conditions().GetZoneMaxPower(ALife::infl_psi);
                break;
            case eBoostChemicalBurnImmunity:
            case eBoostChemicalBurnProtection:
                max_val = actor->conditions().GetZoneMaxPower(ALife::infl_acid);
                break;
            default: break;
            } // switch (type)

            val /= max_val;
            m_booster_items[i]->SetValue(val);

            pos.set(m_booster_items[i]->GetWndPos());
            pos.y = h;
            m_booster_items[i]->SetWndPos(pos);

            h += m_booster_items[i]->GetWndSize().y;
            AttachChild(m_booster_items[i]);
        }
    }

    if (pSettings->line_exist(section.c_str(), "eat_satiety"))
    {
        val = pSettings->r_float(section, "eat_satiety");
        if (!fis_zero(val))
        {
            m_booster_satiety->SetValue(val);
            pos.set(m_booster_satiety->GetWndPos());
            pos.y = h;
            m_booster_satiety->SetWndPos(pos);

            h += m_booster_satiety->GetWndSize().y;
            AttachChild(m_booster_satiety);
        }
    }

    if (const auto bleeding = instantBleedingItems.find(this);
        bleeding != instantBleedingItems.end() && pSettings->line_exist(section.c_str(), "wounds_heal_perc"))
    {
        val = pSettings->r_float(section, "wounds_heal_perc");
        if (!fis_zero(val))
        {
            bleeding->second->SetValue(val);
            pos.set(bleeding->second->GetWndPos());
            pos.y = h;
            bleeding->second->SetWndPos(pos);

            h += bleeding->second->GetWndSize().y;
            AttachChild(bleeding->second);
        }
    }

    if (m_booster_radiation && pSettings->line_exist(section.c_str(), "eat_radiation"))
    {
        val = pSettings->r_float(section, "eat_radiation");
        if (!fis_zero(val))
        {
            m_booster_radiation->SetValue(val);
            pos.set(m_booster_radiation->GetWndPos());
            pos.y = h;
            m_booster_radiation->SetWndPos(pos);

            h += m_booster_radiation->GetWndSize().y;
            AttachChild(m_booster_radiation);
        }
    }

    if (!xr_strcmp(section.c_str(), "drug_anabiotic"))
    {
        pos.set(m_booster_anabiotic->GetWndPos());
        pos.y = h;
        m_booster_anabiotic->SetWndPos(pos);

        h += m_booster_anabiotic->GetWndSize().y;
        AttachChild(m_booster_anabiotic);
    }

    if (pSettings->line_exist(section.c_str(), "boost_time"))
    {
        val = pSettings->r_float(section, "boost_time");
        if (!fis_zero(val))
        {
            m_booster_time->SetValue(val);
            pos.set(m_booster_time->GetWndPos());
            pos.y = h;
            m_booster_time->SetWndPos(pos);

            h += m_booster_time->GetWndSize().y;
            AttachChild(m_booster_time);
        }
    }
    SetHeight(h);
}

/// ----------------------------------------------------------------

UIBoosterInfoItem::UIBoosterInfoItem() : CUIWindow(UIBoosterInfoItem::GetDebugType())
{
    m_magnitude = 1.0f;
    m_show_sign = false;

    m_unit_str._set("");
    m_texture_minus._set("");
    m_texture_plus._set("");
}

void UIBoosterInfoItem::Init(CUIXml& xml, LPCSTR section)
{
    CUIXmlInit::InitWindow(xml, section, 0, this);
    xml.SetLocalRoot(xml.NavigateToNode(section));

    m_caption = UIHelper::CreateStatic(xml, "caption", this);
    m_value = UIHelper::CreateStatic(xml, "value", this);
    m_magnitude = xml.ReadAttribFlt("value", 0, "magnitude", 1.0f);
    m_show_sign = (xml.ReadAttribInt("value", 0, "show_sign", 1) == 1);

    LPCSTR unit_str = xml.ReadAttrib("value", 0, "unit_str", "");
    m_unit_str._set(StringTable().translate(unit_str));

    LPCSTR texture_minus = xml.Read("texture_minus", 0, "");
    if (texture_minus && xr_strlen(texture_minus))
    {
        m_texture_minus._set(texture_minus);

        LPCSTR texture_plus = xml.Read("caption:texture", 0, "");
        m_texture_plus._set(texture_plus);
        // a pictogram the shader draws has no texture of its own: the sign tints it
        VERIFY(m_texture_plus.size() || m_caption->GetShapeSkin());
    }
}

void UIBoosterInfoItem::SetDisplayFormat(
    float magnitude, bool showSign, pcstr unit, pcstr positiveTexture, pcstr negativeTexture)
{
    m_magnitude = magnitude;
    m_show_sign = showSign;
    m_unit_str._set(StringTable().translate(unit));
    m_texture_plus._set(positiveTexture);
    m_texture_minus._set(negativeTexture);
}

void UIBoosterInfoItem::SetCaption(LPCSTR name) { m_caption->TextItemControl()->SetText(name); }
void UIBoosterInfoItem::SetValue(float value)
{
    value *= m_magnitude;
    string32 buf;
    if (m_show_sign)
        xr_sprintf(buf, "%+.0f", value);
    else
        xr_sprintf(buf, "%.0f", value);

    xr_string text = buf;
    if (m_unit_str.size())
        text.append(" ").append(m_unit_str.c_str());
    m_value->SetText(text.c_str());

    bool positive = (value >= 0.0f);
    m_value->SetTextColor(color_rgba(170, 170, 170, 255));

    // A pictogram drawn by the shader has no second texture: a negative effect takes the theme's
    // "negative" colour instead.
    if (m_caption->GetShapeSkin())
    {
        u32 negative = color_rgba(220, 100, 90, 255);
        UITheme::Color("negative", negative);
        m_caption->SetTextureColor(positive || !m_texture_minus.size() ? 0xFFFFFFFF : negative);
    }
    else if (m_texture_minus.size())
    {
        if (positive)
            m_caption->InitTexture(m_texture_plus.c_str());
        else
            m_caption->InitTexture(m_texture_minus.c_str());
    }
}
