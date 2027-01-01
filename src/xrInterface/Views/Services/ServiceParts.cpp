// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Services/ServiceParts.h"

#include "xrCore/Text/CodePage.h"
#include "xrCore/Tuning.h"
#include "xrEngine/GameFont.h"
#include "Include/xrRender/UIShader.h"
#include "xrInterface/Model/Mods.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Lines/UILines.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
struct ServicePartsData
{
    float sign_stroke, scale_length;
    u32 scale_step, scale_steps;
    shared_str scale_colour, scale_failed;
    void Read(const Tuning::Section& in)
    {
        in(sign_stroke, "sign_stroke");
        in(scale_length, "scale_length");
        in(scale_step, "scale_step", 1);
        in(scale_steps, "scale_steps", 1);
        in(scale_colour, "scale_colour");
        in(scale_failed, "scale_failed");
    }
};
const Tuning::Table<ServicePartsData> g_service_parts{"engine_service_parts"};

struct ModSignsData
{
    shared_str official, installed, update, restart, removal, unfit, blocked, failed;
    void Read(const Tuning::Section& in)
    {
        in(official, "official");
        in(installed, "installed");
        in(update, "update");
        in(restart, "restart");
        in(removal, "removal");
        in(unfit, "unfit");
        in(blocked, "blocked");
        in(failed, "failed");
    }
};
const Tuning::Table<ModSignsData> g_mod_signs{"engine_mod_signs"};

// A picture keeps its shape and fills its window: what does not fit is cut off, on both sides alike.
void cut_to_window(CUIStatic& picture)
{
    Fvector2 size{}, window{};
    UI().ClientToScreenScaled(window, picture.GetWidth(), picture.GetHeight());
    if (!picture.GetShader()->GetBaseTextureResolution(size) || size.x < 1.f || size.y < 1.f || window.x < 1.f || window.y < 1.f)
        return;
    const float aspect = window.x / window.y;
    const Fvector2 part{std::min(size.x, size.y * aspect), std::min(size.y, size.x / aspect)};
    const Fvector2 at{(size.x - part.x) * 0.5f, (size.y - part.y) * 0.5f};
    picture.SetTextureRect(Frect().set(at.x, at.y, at.x + part.x, at.y + part.y));
}
} // namespace

CUIStatic* ServiceParts::CreateSign(CUIXml& xml, pcstr path, CUIWindow* parent)
{
    CUIStatic* sign = UIHelper::CreateStatic(xml, path, parent, false);
    if (sign && !sign->GetShapeSkin())
    {
        auto skin = std::make_unique<SUIShapeSkin>();
        UIShape::Read(xml, path, 0, skin->looks[SUIShapeSkin::Normal]);
        sign->SetShapeSkin(std::move(skin));
    }
    return sign;
}

void ServiceParts::SetSign(CUIWindow& sign, SUIShapeStyle::Kind kind, u32 color)
{
    SUIShapeSkin* skin = sign.GetShapeSkin();
    if (!skin)
        return;
    SUIShapeStyle& look = skin->looks[SUIShapeSkin::Normal];
    if (look.kind == kind && look.fill == color)
        return;
    look.kind = kind;
    look.fill = color;
    // a stroke has a width, round a solid sign the same width would glow
    look.border =
        kind == SUIShapeStyle::Kind::Check || kind == SUIShapeStyle::Kind::Cross ? g_service_parts->sign_stroke : 0.f;
    sign.Stale();
}

void ServiceParts::SetSign(CUIWindow& sign, ui::ModSign state)
{
    using Kind = SUIShapeStyle::Kind;
    using ui::ModSign;
    const auto [kind, color] = [state]() -> std::pair<Kind, pcstr>
    {
        const ModSignsData& colours = *g_mod_signs;
        switch (state)
        {
        case ModSign::Official: return {Kind::Shield, colours.official.c_str()};
        case ModSign::Installed: return {Kind::Check, colours.installed.c_str()};
        case ModSign::Update: return {Kind::Upgrade, colours.update.c_str()};
        case ModSign::Restart: return {Kind::Again, colours.restart.c_str()};
        case ModSign::Removal: return {Kind::Bin, colours.removal.c_str()};
        case ModSign::Unfit: return {Kind::Warning, colours.unfit.c_str()};
        case ModSign::Blocked: return {Kind::Shield, colours.blocked.c_str()};
        case ModSign::Refused:
        case ModSign::Failed: return {Kind::Cross, colours.failed.c_str()};
        // a scale shows the one that is loading, the shade over its picture the one that is off
        default: return {};
        }
    }();
    sign.Show(color != nullptr);
    if (color)
        SetSign(sign, kind, Color(color));
}

void ServiceParts::SetPart(CUIWindow& sign, float from, float to)
{
    SUIShapeSkin* skin = sign.GetShapeSkin();
    if (!skin)
        return;
    SUIShapeStyle& look = skin->looks[SUIShapeSkin::Normal];
    if (look.from == from && look.fraction == to)
        return;
    look.from = from;
    look.fraction = to;
    sign.Stale();
}

void ServiceParts::Stars::Init(CUIXml& xml, pcstr path, CUIWindow* parent)
{
    const float step = xml.ReadAttribFlt(path, 0, "step", 0.f);
    for (size_t i = 0; i < std::size(m_stars); ++i)
        if ((m_stars[i] = CreateSign(xml, path, parent)))
            m_stars[i]->SetWndPos(Fvector2{m_stars[i]->GetWndPos().x + step * static_cast<float>(i),
                m_stars[i]->GetWndPos().y});
}

void ServiceParts::Stars::Set(float average)
{
    for (size_t i = 0; i < std::size(m_stars); ++i)
        if (m_stars[i])
            SetPart(*m_stars[i], 0.f, std::clamp(average - static_cast<float>(i), 0.f, 1.f));
}

void ServiceParts::Stars::Show(bool shown)
{
    for (CUIStatic* star : m_stars)
        if (star)
            star->Show(shown);
}

void ServiceParts::Stars::SetTop(float y)
{
    for (CUIStatic* star : m_stars)
        if (star)
            star->SetWndPos(Fvector2{star->GetWndPos().x, y});
}

CUIButton* ServiceParts::CreateButton(CUIXml& xml, pcstr path, CUIWindow* parent)
{
    if (!xml.NavigateToNode(path, 0))
        return nullptr;
    string256 looks;
    strconcat(sizeof(looks), looks, path, ":normal");
    if (xml.NavigateToNode(looks, 0))
        return UIHelper::CreateShapeButton(xml, path, parent);
    return UIHelper::Create3tButton(xml, path, parent, false);
}

void ServiceParts::SetOn(CUIButton& button, bool on)
{
    if (auto* shape = dynamic_cast<CUIShapeButton*>(&button))
        shape->checked = on;
    else
    {
        // it keeps the state when the mouse lets it go
        button.SetButtonAsSwitch(true);
        button.SetButtonState(on ? CUIButton::BUTTON_PUSHED : CUIButton::BUTTON_NORMAL);
    }
}

u32 ServiceParts::Color(pcstr name)
{
    u32 color = 0xFFFFFFFF;
    UITheme::Color(name, color);
    return color;
}

float ServiceParts::WordsWidth(CUIStatic& owner, pcstr words)
{
    CGameFont* font = owner.TextItemControl()->GetFont();
    if (!font || !words)
        return 0.f;
    float width = font->SizeOf_(words);
    UI().ClientToScreenScaledWidth(width);
    return width;
}

void ServiceParts::SetWords(CUIStatic* owner, pcstr id)
{
    if (owner)
        owner->SetText(StringTable().translate(id).c_str());
}

xr_string ServiceParts::Initial(const xr_string& name)
{
    for (size_t at = 0; at < name.size();)
    {
        const char32_t c = NextCharacter(name, at);
        if (!std::u32string_view(U" \t\"'\u00AB").contains(c))
            return Capitalised(InPage(c));
    }
    return {};
}

void ServiceParts::SetPicture(CUIStatic* picture, CUIStatic* initial, const xr_string& texture, const xr_string& name)
{
    bool shown = false;
    if (picture)
    {
        // Its answer is whether the picture is a part of a sheet, not whether there is one.
        const bool of_sheet = !texture.empty() && picture->InitTexture(texture.c_str(), false);
        shown = !texture.empty() && picture->GetShader()->inited();
        if (!shown)
            picture->GetShader()->destroy();
        else if (!of_sheet)
            cut_to_window(*picture);
        picture->Show(shown);
    }
    if (initial)
    {
        initial->Show(!shown);
        initial->SetText(shown ? "" : Initial(name).c_str());
    }
}

float ServiceParts::Flow(std::initializer_list<CUIStatic*> lines, float top, float gap)
{
    float y = top, bottom = top;
    for (CUIStatic* line : lines)
    {
        if (!line || !line->IsShown())
            continue;
        line->SetWndPos(Fvector2{line->GetWndPos().x, y});
        line->AdjustHeightToText();
        bottom = y + line->GetHeight();
        y = bottom + gap;
    }
    return bottom;
}

void ServiceParts::RunScale(CUIProgressBar& scale)
{
    const u32 step = g_service_parts->scale_step, steps = g_service_parts->scale_steps;
    const float length = g_service_parts->scale_length;
    const float at =
        static_cast<float>(Device.dwTimeContinual / step % steps) / static_cast<float>(steps) * (1.f + length);
    SetPart(scale.m_UIProgressItem, std::max(at - length, 0.f), std::min(at, 1.f));
}

void ServiceParts::SetScaleState(CUIProgressBar& scale, const bool failed)
{
    const u32 color = Color((failed ? g_service_parts->scale_failed : g_service_parts->scale_colour).c_str());
    SUIShapeSkin* skin = scale.m_UIProgressItem.GetShapeSkin();
    if (!skin || skin->looks[SUIShapeSkin::Normal].fill == color)
        return;
    skin->looks[SUIShapeSkin::Normal].fill = color;
    scale.m_UIProgressItem.Stale();
}

// ---- the parts that fold ----------------------------------------------------------------------------

void ServiceParts::Folds::Init(CUIWindow& window)
{
    m_window = &window;
    m_top = window.GetWndPos().y;
    m_height = window.GetHeight();
    m_children.clear();
    for (CUIWindow* child : window.GetChildWndList())
        m_children.push_back({child, child->GetWndPos().y, child->GetWndPos().y + child->GetHeight()});
}

size_t ServiceParts::Folds::Add(float top, float bottom)
{
    const float height = std::max(bottom - top, 1.f);
    m_parts.push_back({top, height, height});
    return m_parts.size() - 1;
}

float ServiceParts::Folds::Moved(float y) const
{
    float to = y;
    for (const Part& part : m_parts)
        to += (part.height - part.natural) * std::clamp((y - part.top) / part.natural, 0.f, 1.f);
    return to;
}

void ServiceParts::Folds::Apply()
{
    float more = 0.f;
    for (const Part& part : m_parts)
        more += part.height - part.natural;
    const float y = m_top - more * 0.5f;
    for (const Child& child : m_children)
    {
        // what shades the whole screen behind the window stays where it is
        if (child.top + m_top < 1.f && child.bottom + m_top > UI_BASE_HEIGHT - 1.f)
        {
            child.window->SetWndPos(Fvector2{child.window->GetWndPos().x, child.top + m_top - y});
            continue;
        }
        const float top = Moved(child.top);
        child.window->SetWndPos(Fvector2{child.window->GetWndPos().x, top});
        child.window->SetHeight(Moved(child.bottom) - top);
    }
    m_window->SetWndPos(Fvector2{m_window->GetWndPos().x, y});
    m_window->SetHeight(m_height + more);
}

// ---- a pair of buttons ------------------------------------------------------------------------------

void ServiceParts::ButtonPair::Init(CUIWindow* left, CUIWindow* right)
{
    m_left = left;
    m_right = right;
    m_row = left && right && fsimilar(left->GetWndPos().y, right->GetWndPos().y) &&
        left->GetWndPos().x < right->GetWndPos().x;
    if (!m_row)
        return;
    m_x = left->GetWndPos().x;
    m_leftWidth = left->GetWidth();
    m_rightX = right->GetWndPos().x;
    m_rightWidth = right->GetWidth();
    m_width = m_rightX + m_rightWidth - m_x;
}

void ServiceParts::ButtonPair::Show(bool left, bool right)
{
    if (m_left)
        m_left->Show(left);
    if (m_right)
        m_right->Show(right);
    if (!m_row)
        return;
    m_left->SetWidth(right ? m_leftWidth : m_width);
    m_right->SetWndPos(Fvector2{left ? m_rightX : m_x, m_right->GetWndPos().y});
    m_right->SetWidth(left ? m_rightWidth : m_width);
}

// ---- what a release brings --------------------------------------------------------------------------

void ServiceParts::ChangeList::Init(CUIXml& xml, CUIWindow* parent)
{
    m_view = UIHelper::CreateScrollView(xml, "main:changes", parent, false);
    CUIXmlInitBase::InitStatic(xml, "main:changes_text", 0, &m_words, false);
    m_marked = xml.NavigateToNode("main:changes_mark", 0) &&
        CUIXmlInitBase::InitStatic(xml, "main:changes_mark", 0, &m_mark, false);
}

void ServiceParts::ChangeList::Set(const xr_string& changes)
{
    if (!m_view)
        return;
    m_view->Clear();
    m_view->Show(!changes.empty());
    if (!m_marked)
        Add(changes);
    else
    {
        // the notes break their lines the way the string tables do
        std::string_view rest(changes);
        while (!rest.empty())
        {
            const size_t end = rest.find("\\n");
            Add(rest.substr(0, end));
            rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 2);
        }
    }
    m_view->ScrollToBegin();
}

void ServiceParts::ChangeList::Add(std::string_view line)
{
    const bool marked = m_marked && line.starts_with("- ");
    if (marked)
        line.remove_prefix(2);
    if (line.empty())
        return;

    auto* row = xr_new<CUIWindow>("change");
    const float width = m_view->GetDesiredChildWidth();
    const float left = marked ? m_words.GetWndPos().x : 0.f;
    auto* words = xr_new<CUIStatic>("words");
    words->SetAutoDelete(true);
    words->SetFont(m_words.GetFont());
    words->SetTextColor(m_words.GetTextColor());
    words->SetTextComplexMode(true);
    words->SetWndPos(Fvector2{left, 0.f});
    words->SetWndSize(Fvector2{width - left, 1.f});
    words->SetText(xr_string(line).c_str());
    words->AdjustHeightToText();
    row->AttachChild(words);
    if (marked && m_mark.GetShapeSkin())
    {
        auto* mark = xr_new<CUIStatic>("mark");
        mark->SetAutoDelete(true);
        mark->SetWndRect(m_mark.GetWndRect());
        mark->SetShapeSkin(std::make_unique<SUIShapeSkin>(*m_mark.GetShapeSkin()));
        row->AttachChild(mark);
    }
    row->SetWndSize(Fvector2{width, words->GetHeight()});
    m_view->AddWindow(row, true);
}
