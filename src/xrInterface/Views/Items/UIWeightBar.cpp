#include "pch.hpp"
#include "xrInterface/Views/Items/UIWeightBar.h"
#include "xrInterface/Model/ItemDetails.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"

#include "xrUICore/Hint/UIHint.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIShapeStyle.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

// The scale ends where the player slows down; a mark stands where the overload begins, and the load takes the colour of
// the zone it has reached.
class CUIWeightLoad final : public UIHintWindow
{
public:
    enum Zone : u8
    {
        Free,
        Overload,
        Slow,
        Zones
    };

    bool Init(CUIXml& xml, pcstr path)
    {
        if (!xml.NavigateToNode(path, 0))
            return false;
        CUIXmlInit::InitWindow(xml, path, 0, this);
        set_hint_delay(xml.ReadAttribInt(path, 0, "hint_delay", g_carried_weight->hint_delay));

        string256 node;
        const auto look = [&](pcstr child, SUIShapeStyle& style, pcstr fallback)
        {
            strconcat(node, path, ":", child);
            if (const auto skin = UIShape::ReadSkin(xml, node, 0))
                style = skin->looks[SUIShapeSkin::Normal];
            else if (const SUIShapeSkin* theme = UITheme::Skin(fallback))
                style = theme->looks[SUIShapeSkin::Normal];
        };
        look("track", m_track, "load_track");
        look("fill", m_fill, "load_fill");
        look("mark", m_mark, "load_mark");

        constexpr std::pair<pcstr, pcstr> zones[Zones] = {
            {"normal", "$tip_bar"},
            {"overload", "$warn"},
            {"slow", "$bad"},
        };
        for (size_t i = 0; i < Zones; ++i)
        {
            strconcat(node, path, ":", zones[i].first);
            m_colors[i] = UIShape::ParseColor(xml.ReadAttrib(node, 0, "color", zones[i].second), 0xFFFFFFFF);
        }
        // A ruler is lit by its ticks alone.
        m_tint = xml.ReadAttribFlt(path, 0, "zone_tint", Ruler() ? 0.f : g_carried_weight->over_tint);
        return true;
    }

    void SetLoad(const ui::LoadView& load)
    {
        m_load = load;
        set_hint_text(load.hint);
    }

    [[nodiscard]] Zone Reached() const
    {
        const ui::LoadView& load = m_load;
        return load.weight >= load.over ? Slow : load.weight > load.walk ? Overload : Free;
    }

    void Draw() override
    {
        Frect rect;
        GetAbsoluteRect(rect);
        const ui::LoadView& load = m_load;
        const auto at = [&](float kg) { return rect.lt.x + rect.width() * std::clamp(kg / load.over, 0.f, 1.f); };
        const float limit = at(load.walk);

        UIShape::Draw(rect, m_track);
        if (m_tint > 0.f && rect.rb.x > limit)
        {
            SUIShapeStyle zone = m_track;
            zone.fill = subst_alpha(m_colors[Overload], u32(std::min(m_tint, 1.f) * 255.f));
            zone.radius = 0.f;
            UIShape::Draw(Frect().set(limit, rect.lt.y, rect.rb.x, rect.rb.y), zone);
        }

        SUIShapeStyle fill = m_fill;
        fill.fill = m_colors[Reached()];
        if (Ruler())
        {
            fill.fraction = std::clamp(load.weight / load.over, 0.f, 1.f);
            UIShape::Draw(rect, fill);
        }
        else if (load.weight > 0.f)
            UIShape::Draw(Frect().set(rect.lt.x, rect.lt.y, at(load.weight), rect.rb.y), fill);

        // A little taller than the scale.
        if (load.walk < load.over)
        {
            const float over = g_carried_weight->mark_over;
            const float half = g_carried_weight->mark * UI().get_current_kx();
            UIShape::Draw(Frect().set(limit - half, rect.lt.y - over, limit + half, rect.rb.y + over), m_mark);
        }
    }

    pcstr GetDebugType() override { return "CUIWeightLoad"; }

private:
    SUIShapeStyle m_track, m_fill, m_mark;
    u32 m_colors[Zones]{};
    float m_tint{};
    UIShown<ui::LoadView> m_load{this};

    [[nodiscard]] bool Ruler() const { return m_fill.kind == SUIShapeStyle::Kind::Ticks; }
};

void CUIWeightBar::init_from_xml(CUIXml& uiXml, pcstr path)
{
    const auto create = [&](pcstr part)
    {
        string64 node;
        strconcat(node, path, part);
        return UIHelper::CreateStatic(uiXml, node, this, false);
    };
    m_caption = create("_weight_caption");
    m_weight = create("_weight");
    m_most = create("_weight_max");

    string64 node;
    strconcat(node, path, "_weight_bar");
    m_load = xr_new<CUIWeightLoad>();
    if (m_load->Init(uiXml, node))
    {
        m_load->SetAutoDelete(true);
        AttachChild(m_load);
        m_load->Show(false);
    }
    else
        xr_delete(m_load);

    if (m_weight)
        m_weight_color = m_weight->TextItemControl()->GetTextColor();
    if (m_caption)
        m_caption->AdjustWidthToText();
    if (const CUIStatic* last = m_most ? m_most : m_weight)
        m_end = last->GetWndPos().x;
}

void CUIWeightBar::SetHintWnd(UIHint* hint)
{
    if (m_load)
        m_load->set_hint_wnd(hint);
}

void CUIWeightBar::Show(const ui::LoadView& load)
{
    // A body, a box or a trader's goods have no limit.
    const bool limited = load.over > 0.f;
    if (m_load)
    {
        m_load->Show(limited);
        if (limited)
            m_load->SetLoad(load);
    }

    const xr_string kg = xr_string(" ") + StringTable().translate("st_kg").c_str();
    if (m_weight)
    {
        m_weight->SetText((ui::decimal(load.weight, g_carried_weight->digits) + kg).c_str());
        m_weight->AdjustWidthToText();

        u32 color = m_weight_color;
        if (limited && load.weight > load.walk)
            UITheme::Color(load.weight >= load.over ? "negative" : "warn", color);
        m_weight->TextItemControl()->SetTextColor(color);
    }
    if (m_most)
    {
        m_most->SetVisible(load.most > 0.f);
        m_most->SetText(("/ " + ui::decimal(load.most, g_carried_weight->digits) + kg).c_str());
        m_most->AdjustWidthToText();
    }

    if (!m_caption || !m_weight)
        return;
    const float gap = g_carried_weight->gap;
    const float weight_at = m_end - m_weight->GetWidth() - gap;
    m_weight->SetWndPos({weight_at, m_weight->GetWndPos().y});
    m_caption->SetWndPos({weight_at - m_caption->GetWidth() - gap, m_caption->GetWndPos().y});
}
