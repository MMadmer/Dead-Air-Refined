// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/Audit.h"

#include "xrInterface/Stage/Screens.h"
#include "xrUICore/ListWnd/UIListWnd.h"
#include "xrUICore/ScrollBar/UIScrollBar.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/ui_focus.h"

namespace
{
// What the eye does not see: a line of rounding.
constexpr float Slack = 1.5f;

// "st_some_id", which the string table gave back.
bool is_id(std::string_view text)
{
    return text.find('_') != text.npos && std::ranges::all_of(text, [](char c) { return c == '_' || std::isdigit(u8(c)) || (c >= 'a' && c <= 'z'); });
}

struct SAudit
{
    xr_vector<xr_string>& faults;
    xr_vector<pcstr> path;

    void Say(pcstr what, pcstr more = "")
    {
        xr_string line;
        for (const pcstr part : path)
            line.append(line.empty() ? "" : ":").append(part);
        faults.push_back(line + ": " + what + more);
    }

    // `scrolled`: it lies in a list, whose rows are cut by its edge.
    void Look(CUIWindow& window, bool scrolled)
    {
        Frect rect = window.AbsoluteRect();
        const bool chosen = window.IsEnabled() && UI().Focus().IsRegistered(&window);
        CUILines* text = nullptr;
        if (const auto label = smart_cast<CUIStatic*>(&window); label && *label->TextItemControl()->GetText())
            text = label->TextItemControl();
        // Of a text its letters are seen, not the room it was given.
        if (text && text->GetFont() && !chosen)
        {
            const float room = rect.width() - std::min(text->GetVisibleWidth(), rect.width());
            const auto side = text->GetTextAlignment();
            if (side != CGameFont::alLeft)
                rect.lt.x += side == CGameFont::alCenter ? room * 0.5f : room;
            if (side != CGameFont::alRight)
                rect.rb.x -= side == CGameFont::alCenter ? room * 0.5f : room;
        }

        // What a layout keeps away lies wholly outside: a mod may bring it back.
        const bool cut = rect.lt.x < -Slack || rect.lt.y < -Slack || rect.rb.x > UI_BASE_WIDTH + Slack || rect.rb.y > UI_BASE_HEIGHT + Slack;
        const bool away = rect.rb.x <= 0.f || rect.rb.y <= 0.f || rect.lt.x >= UI_BASE_WIDTH || rect.lt.y >= UI_BASE_HEIGHT;
        if (cut && !scrolled && (chosen || (text && !away)))
        {
            string128 place;
            xr_sprintf(place, " %.0f %.0f, %.0f x %.0f", rect.lt.x, rect.lt.y, rect.width(), rect.height());
            Say("lies outside the screen:", place);
        }
        if (chosen && (rect.width() < 1.f || rect.height() < 1.f))
            Say("can be chosen and has no size");
        if (text)
        {
            if (!text->GetFont())
                Say("has no font: ", text->GetText());
            else if (is_id(text->GetText()))
                Say("has no string: ", text->GetText());
            else if (!text->Cuts() && text->GetVisibleWidth() > window.GetWidth() + Slack)
                Say("is wider than its place: ", text->GetText());
            else if (text->Lines().size() > 1 && text->GetVisibleHeight() > window.GetHeight() + Slack)
                Say("is higher than its place: ", text->GetText());
        }

        scrolled |= smart_cast<CUIScrollView*>(&window) || smart_cast<CUIListWnd*>(&window) ||
            std::ranges::any_of(window.GetChildWndList(), [](CUIWindow* child) { return smart_cast<CUIScrollBar*>(child); });
        for (CUIWindow* child : window.GetChildWndList())
        {
            if (!child->IsShown())
                continue;
            const shared_str name = child->WindowName();
            path.push_back(name.size() ? name.c_str() : child->GetDebugType());
            Look(*child, scrolled);
            path.pop_back();
        }
    }
};
} // namespace

void AuditWindow(const CUIWindow& window, pcstr name, xr_vector<xr_string>& faults)
{
    SAudit{ faults, { name } }.Look(const_cast<CUIWindow&>(window), false);
}

size_t AuditScreens(pcstr mask, xr_vector<xr_string>& faults)
{
    size_t made = 0;
    for (const auto& group : Screens())
    {
        for (const SScreen& screen : group)
        {
            if (mask && !strstr(screen.name, mask))
                continue;
            ++made;
            if (const std::unique_ptr<CUIWindow, void (*)(CUIWindow*)> window{ screen.make(), [](CUIWindow* w) { xr_delete(w); } })
            {
                window->Update();
                AuditWindow(*window, screen.name, faults);
            }
            else
                faults.push_back(xr_string(screen.name) + ": is not made of " + screen.layout);
        }
    }
    return made;
}
