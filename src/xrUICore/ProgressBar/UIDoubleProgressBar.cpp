#include "pch.hpp"
#include "UIDoubleProgressBar.h"
#include "Static/UIShapeStyle.h"
#include "XML/UIXmlInitBase.h"
#include "TunedColor.h"

namespace
{
struct ComparedBar
{
    u32 less, more;

    void Read(const Tuning::Section& in)
    {
        ui::tuned::Color(in, less, "less");
        ui::tuned::Color(in, more, "more");
    }
};
const Tuning::Table<ComparedBar> g_compared{"engine_progress_bar"};
} // namespace

CUIDoubleProgressBar::CUIDoubleProgressBar() : CUIWindow("CUIDoubleProgressBar")
{
    AttachChild(&m_progress_one);
    AttachChild(&m_progress_two);
}

void CUIDoubleProgressBar::InitFromXml(CUIXml& xml_doc, LPCSTR path)
{
    CUIXmlInitBase::InitProgressBar(xml_doc, path, 0, &m_progress_one);
    CUIXmlInitBase::InitProgressBar(xml_doc, path, 0, &m_progress_two);

    u32 less_color = g_compared->less;
    u32 more_color = g_compared->more;

    if (m_progress_one.m_bUseColor)
    {
        less_color = m_progress_one.m_minColor.get();
        more_color = m_progress_one.m_maxColor.get();
    }

    string256 buf;
    strconcat(sizeof(buf), buf, path, ":color_less");
    m_less_color = CUIXmlInitBase::GetColor(xml_doc, buf, 0, less_color);
    strconcat(sizeof(buf), buf, path, ":color_more");
    m_more_color = CUIXmlInitBase::GetColor(xml_doc, buf, 0, more_color);

    m_progress_one.SetRange(0.0f, 100.0f);
    m_progress_two.SetRange(0.0f, 100.0f);

    m_progress_one.ShowBackground(true);
    m_progress_two.ShowBackground(false);

    m_own_color = m_progress_two.m_UIProgressItem.GetTextureColor();
    // of two scales of ticks one over the other the upper one draws only what is lit
    if (SUIShapeSkin* skin = m_progress_two.m_UIProgressItem.GetShapeSkin();
        skin && skin->looks[SUIShapeSkin::Normal].kind == SUIShapeStyle::Kind::Ticks)
        skin->looks[SUIShapeSkin::Normal].line = 0;
}

void CUIDoubleProgressBar::SetFillColor(u32 color)
{
    m_progress_two.m_UIProgressItem.SetTextureColor(color ? color : m_own_color);
}

void CUIDoubleProgressBar::SetBarWidth(float width)
{
    for (CUIProgressBar* bar : {&m_progress_one, &m_progress_two})
    {
        bar->SetWidth(width);
        bar->m_UIProgressItem.SetWidth(width);
        bar->m_UIBackgroundItem.SetWidth(width);
    }
}

void CUIDoubleProgressBar::SetTwoPos(float cur_value, float compare_value)
{
    if (cur_value < compare_value) // red
    {
        m_progress_one.SetProgressPos(compare_value);
        m_progress_two.SetProgressPos(cur_value);
        m_progress_one.m_UIProgressItem.SetTextureColor(m_less_color);
    }
    else if (cur_value > compare_value) // green
    {
        m_progress_one.SetProgressPos(cur_value);
        m_progress_two.SetProgressPos(compare_value);
        m_progress_one.m_UIProgressItem.SetTextureColor(m_more_color);
    }
    else
    {
        m_progress_one.m_UIProgressItem.SetTextureColor(m_progress_two.m_UIProgressItem.GetTextureColor());
        m_progress_one.SetProgressPos(cur_value);
        m_progress_two.SetProgressPos(cur_value);
    }
}

void CUIDoubleProgressBar::FillDebugInfo()
{
    CUIWindow::FillDebugInfo();

    if (!ImGui::CollapsingHeader(CUIDoubleProgressBar::GetDebugType()))
        return;

    Fcolor color = m_less_color;
    if (ImGui::ColorEdit4("Less color", reinterpret_cast<float*>(&color)))
        m_less_color = color.get();

    color = m_more_color;
    if (ImGui::ColorEdit4("More color", reinterpret_cast<float*>(&color)))
        m_more_color = color.get();
}
