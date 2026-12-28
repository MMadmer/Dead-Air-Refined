// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIBenchQuestion.h"
#include "xrEngine/xr_level_controller.h"
#include "xrInterface/Stage/PadStage.h"

#include "xrInterface/Views/Inventory/UIBenchPicture.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/UIMessages.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUIBenchQuestion::CUIBenchQuestion(ui::Workshop& model) : CUIDialogWnd("CUIBenchQuestion"), m_model(model) {}

void CUIBenchQuestion::Init(CUIXml& xml, pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    string256 node;
    strconcat(node, path, ":install");
    Read(xml, node, m_install);
    strconcat(node, path, ":repair");
    Read(xml, node, m_repair);
}

void CUIBenchQuestion::Read(CUIXml& xml, pcstr path, Pane& pane)
{
    pane.window = UIHelper::CreateNormalWindow(xml, path, this, false);
    if (!pane.window)
        return;
    pane.window->Show(false);
    pane.gap = xml.ReadAttribFlt(path, 0, "gap");
    pane.foot_room = xml.ReadAttribFlt(path, 0, "foot_room");
    pane.least = pane.window->GetHeight();

    string256 node;
    const auto has = [&](pcstr name)
    {
        strconcat(node, path, ":", name);
        return xml.NavigateToNode(node, 0) != nullptr;
    };
    for (const pcstr name : {"shadow", "case", "left", "right"})
    {
        if (has(name))
            pane.tall.push_back(UIHelper::CreateStatic(xml, node, pane.window, false));
    }
    for (const pcstr name : {"head", "foot"})
    {
        if (has(name))
            pane.foot = UIHelper::CreateStatic(xml, node, pane.window, false);
    }
    if (has("thing"))
    {
        pane.thing = xr_new<CUIBenchPicture>();
        pane.thing->SetAutoDelete(true);
        pane.window->AttachChild(pane.thing);
        pane.thing->Init(xml, node, 0, "pictures");
    }
    const auto text = [&](pcstr name)
    { return has(name) ? UIHelper::CreateStatic(xml, node, pane.window, false) : nullptr; };
    pane.upgrade = text("picture");
    pane.words = text("words");
    pane.name = text("name");
    pane.note = text("note");
    pane.price = text("price");
    const auto button = [&](pcstr name)
    {
        CUI3tButton* const made = has(name) ? UIHelper::Create3tButton(xml, node, pane.window, false) : nullptr;
        if (made)
            made->SetMessageTarget(this);
        return made;
    };
    pane.yes = button("btn_yes");
    pane.no = button("btn_no");
    pane.ok = button("btn_ok");
}

void CUIBenchQuestion::Ask(const ui::BenchQuestion& question)
{
    const ui::UpgradeView* const upgrade = question.upgrade.empty() ? nullptr : m_model.upgrades.Find(question.upgrade);
    Pane& pane = upgrade ? m_install : m_repair;
    m_shown = pane.window ? &pane : nullptr;
    for (const Pane* each : {&m_install, &m_repair})
    {
        if (each->window)
            each->window->Show(each == m_shown);
    }
    if (!m_shown)
        return;

    const auto say = [](CUIStatic* text, const shared_str& words)
    {
        if (!text)
            return;
        text->SetTextST(words.c_str());
        text->Show(!words.empty());
    };
    say(pane.words, question.words);
    say(pane.note, question.note);
    if (upgrade)
    {
        say(pane.name, upgrade->name);
        say(pane.price, upgrade->price ? ui::sum_words(*upgrade->price) : shared_str());
        if (pane.upgrade)
            pane.upgrade->InitTexture(upgrade->picture.c_str());
    }
    if (pane.thing)
        pane.thing->Show(m_model.bench.Get());

    if (pane.yes)
        pane.yes->Show(!question.refusal);
    if (pane.no)
        pane.no->Show(!question.refusal);
    if (pane.ok)
        pane.ok->Show(question.refusal);
    Arrange(pane);
}

void CUIBenchQuestion::Arrange(Pane& pane)
{
    float y = pane.words ? pane.words->GetWndPos().y : 0.f;
    for (CUIStatic* text : {pane.words, pane.name, pane.note, pane.price})
    {
        if (!text || !text->IsShown())
            continue;
        text->AdjustHeightToText();
        text->SetWndPos({text->GetWndPos().x, y});
        y += text->GetHeight() + pane.gap;
    }

    const float grown = _max(y - pane.gap + pane.foot_room, pane.least) - pane.window->GetHeight();
    pane.window->SetHeight(pane.window->GetHeight() + grown);
    pane.window->SetWndPos({pane.window->GetWndPos().x, (GetHeight() - pane.window->GetHeight()) * .5f});
    for (CUIStatic* side : pane.tall)
        side->SetHeight(side->GetHeight() + grown);
    for (CUIWindow* low : std::initializer_list<CUIWindow*>{pane.foot, pane.yes, pane.no, pane.ok})
    {
        if (low)
            low->SetWndPos({low->GetWndPos().x, low->GetWndPos().y + grown});
    }
}

CUIWindow* CUIBenchQuestion::PadEntry()
{
    if (!m_shown)
        return nullptr;
    return m_shown->no && m_shown->no->IsShown() ? m_shown->no : m_shown->ok;
}

void CUIBenchQuestion::SendMessage(CUIWindow* window, s16 msg, void* data)
{
    if (msg == BUTTON_CLICKED && m_shown && (window == m_shown->yes || window == m_shown->no || window == m_shown->ok))
        m_model.answer(window == m_shown->yes);
    else
        inherited::SendMessage(window, msg, data);
}

bool CUIBenchQuestion::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (inherited::OnKeyboardAction(dik, keyboard_action))
        return true;
    if (keyboard_action == WINDOW_KEY_PRESSED)
    {
        const bool agree = dik == SDL_SCANCODE_RETURN || dik == SDL_SCANCODE_KP_ENTER;
        if (agree || dik == SDL_SCANCODE_ESCAPE)
            m_model.answer(agree);
    }
    // The gamepad's buttons go on to its own part of the stage; nothing under the question hears a key.
    return !CPadStage::IsButton(dik);
}
