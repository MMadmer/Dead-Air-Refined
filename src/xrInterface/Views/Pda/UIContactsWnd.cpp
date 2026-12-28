// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIContactsWnd.h"

#include "xrInterface/Model/Person.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIFrameWindow.h"

// ---- a card
void CUIContactCard::Init(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_person.Init(xml, path, this);
    m_trader = pda::make_shape(xml, pda::Node(path, "trader"), this);
}

void CUIContactCard::Show(const ui::ContactView& contact)
{
    const std::optional<ui::PersonView> person = ui::person()(contact.id);
    m_person.Show(person ? &*person : nullptr);
    pda::set_attitude(m_person.attitude, contact.attitude);
    if (m_trader)
        m_trader->SetVisible(contact.trader);
    if (m_person.faction && contact.trader)
        m_person.faction->SetVisible(false);

    m_words = nullptr;
    if (!person)
        return;
    const auto line = [](const pcstr of, const shared_str& words) {
        return xr_string(StringTable().translate(of).c_str()) + ": " + words.c_str();
    };
    const xr_string words =
        line("ui_st_community", person->faction_words) + "\\n" + line("ui_st_relation", person->attitude_words) + "\\n" +
        line("ui_st_reputation", person->reputation_words);
    m_words = words.c_str();
}

// ---- the page
bool CUIContactsWnd::Init()
{
    if (!m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "pda_contacts.xml", false))
        return false;
    CUIXmlInit::InitWindow(m_xml, "main_wnd", 0, this);
    std::ignore = UIHelper::CreateFrameWindow(m_xml, "frame1", this, false);
    std::ignore = UIHelper::CreateFrameWindow(m_xml, "frame2", this, false);

    m_known = UIHelper::CreateCheck(m_xml, "show_all", this, false);
    if (m_known)
    {
        Register(m_known);
        AddCallback(m_known, BUTTON_CLICKED, MakeDelegate<&CUIContactsWnd::OnKnown>(this));
    }
    m_by_itself = UIHelper::CreateCheck(m_xml, "auto_check", this, false);
    if (m_by_itself)
    {
        Register(m_by_itself);
        AddCallback(m_by_itself, BUTTON_CLICKED, MakeDelegate<&CUIContactsWnd::OnByItself>(this));
    }
    if (m_xml.NavigateToNode("listbox") && m_xml.NavigateToNode("contact_item"))
    {
        m_people = xr_new<CUIRows>();
        m_people->SetAutoDelete(true);
        AttachChild(m_people);
        m_people->InitRows(m_xml, "listbox");
        m_people->SetRows(
            [this]() -> CUIWindow* {
                auto* const card = xr_new<CUIContactCard>();
                card->Init(m_xml, "contact_item");
                return card;
            },
            [](CUIWindow& card, const int number) {
                const auto& people = ui::contacts().people;
                if (size_t(number) < people.Size())
                    static_cast<CUIContactCard&>(card).Show(people[number]);
            });
    }
    if (m_xml.NavigateToNode("hint_wnd"))
    {
        m_hint = xr_new<CUIPdaHint>();
        m_hint->SetAutoDelete(true);
        AttachChild(m_hint);
        m_hint->Init(m_xml, "hint_wnd");
    }

    ui::Contacts& contacts = ui::contacts();
    m_binder.Watch(contacts.people, [this] {
        m_told = -1;
        if (m_people)
            m_people->Fill(int(ui::contacts().people.Size()));
    });
    m_binder.Bind(contacts.known_only, [this](const bool known) {
        if (m_known)
            m_known->SetCheck(known);
    });
    m_binder.Bind(contacts.by_itself, [this](const bool by_itself) {
        if (m_by_itself)
            m_by_itself->SetCheck(by_itself);
    });
    return true;
}

void CUIContactsWnd::Opened()
{
    ui::contacts().renew();
    ui::contacts().Expire();
}

void CUIContactsWnd::Update()
{
    m_binder.Show(ui::contacts());
    inherited::Update();
    if (!m_hint || !m_people)
        return;
    const int now = m_people->Hovered();
    if (now == m_told)
        return;
    m_told = now;
    const auto* const card = static_cast<const CUIContactCard*>(now >= 0 ? m_people->Row(now) : nullptr);
    m_hint->Tell(card, card ? card->Words() : shared_str());
}

void CUIContactsWnd::OnKnown(CUIWindow*, void*) { ui::contacts().show_known_only(m_known->GetCheck()); }
void CUIContactsWnd::OnByItself(CUIWindow*, void*) { ui::contacts().renew_by_itself(m_by_itself->GetCheck()); }

void CUIContactsWnd::SendMessage(CUIWindow* pWnd, const s16 msg, void* pData)
{
    inherited::SendMessage(pWnd, msg, pData);
    CUIWndCallback::OnEvent(pWnd, msg, pData);
}
