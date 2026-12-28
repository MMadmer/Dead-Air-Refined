// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIPdaPage.h"

#include "xrInterface/Model/Pda.h"
#include "xrInterface/Model/Person.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIFrameWindow.h"

namespace
{
// Whose rows the window of the PDA has now, compared only; which they are, and when that page was last updated, in real
// time.
const CUIPdaPage* offered{};
xr_vector<EGameActions> offered_rows;
u32 offered_seen{};

// Longer than any frame of a page that is seen.
constexpr u32 page_away = 500;

CUIDialogWnd* window_of(const CUIWindow& page)
{
    CUIDialogWnd* window = nullptr;
    for (CUIWindow* outer = page.GetParent(); outer; outer = outer->GetParent())
        if (CUIDialogWnd* const dialog = smart_cast<CUIDialogWnd*>(outer))
            window = dialog;
    return window;
}
} // namespace

bool CUIPdaPage::IsOpen() const { return offered == this && !Closed(); }
bool CUIPdaPage::Closed() { return Device.dwTimeContinual - offered_seen >= page_away; }

void CUIPdaPage::TakeBackRows(CUIDialogWnd& window)
{
    for (const EGameActions action : std::exchange(offered_rows, {}))
        window.RemoveInput(action);
}

void CUIPdaPage::Update()
{
    const bool stays = IsOpen();
    offered_seen = Device.dwTimeContinual;
    if (!stays)
    {
        offered = this;
        OfferInputs();
        Opened();
    }
    inherited::Update();
}

void CUIPdaPage::OfferInputs()
{
    CUIDialogWnd* const window = window_of(*this);
    if (!window || !IsOpen())
        return;
    TakeBackRows(*window);
    for (SInputRow& row : Inputs())
    {
        offered_rows.push_back(row.action);
        row.can = [alive = std::weak_ptr(m_alive), this, can = std::move(row.can)] {
            return !ui::pda().dark && !alive.expired() && IsOpen() && (!can || can());
        };
        window->AddInput(std::move(row));
    }
}

// ---- the words
void CUIPdaHint::Init(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_background = UIHelper::CreateFrameWindow(xml, pda::Node(path, "background"), this, false);
    m_text = UIHelper::CreateStatic(xml, pda::Node(path, "text"), this);
    SetVisible(false);
}

void CUIPdaHint::Tell(const CUIWindow* const owner, const shared_str& words)
{
    const bool shown = owner && words.size();
    SetVisible(shown);
    if (!shown)
        return;
    m_text->SetText(words.c_str());
    m_text->AdjustHeightToText();
    SetHeight(m_text->GetWndPos().y * 2.f + m_text->GetHeight());
    if (m_background)
        m_background->SetWndSize({m_background->GetWidth(), GetHeight()});
    pda::put_beside(*this, *owner, false);
}

// ---- a person
void SPersonParts::Init(CUIXml& xml, const pcstr path, CUIWindow* const parent)
{
    const auto part = [&](const pcstr node) {
        return UIHelper::CreateStatic(xml, pda::Node(path, node), parent, false);
    };
    portrait = part("portrait");
    name = part("name");
    if (name)
        name->SetEllipsis(true);
    rank = part("rank");
    faction = part("faction");
    hand = pda::make_shape(xml, pda::Node(path, "hand"), parent);
    attitude = pda::make_shape(xml, pda::Node(path, "attitude"), parent);
}

void SPersonParts::Show(const ui::PersonView* const person) const
{
    pda::show_cut(portrait, person ? person->portrait : shared_str());
    pda::show_picture(faction, person ? person->faction_sign : shared_str());
    pda::write(name, person ? person->name : shared_str());
    pda::write(rank, person ? person->rank_words : shared_str());
    if (hand)
    {
        hand->SetVisible(person != nullptr);
        if (person)
            hand->style.Edit().fill = person->reputation_color;
    }
    pda::set_attitude(attitude, person ? person->attitude : ui::Attitude::None);
}

// ---- what the pages share
CUIShape* pda::make_shape(CUIXml& xml, const pcstr path, CUIWindow* const parent)
{
    return xml.NavigateToNode(path) ? UIHelper::CreateShape(xml, path, parent) : nullptr;
}

void pda::put_beside(CUIWindow& sheet, const CUIWindow& owner, const bool left)
{
    Frect at, page;
    owner.GetAbsoluteRect(at);
    sheet.GetParent()->GetAbsoluteRect(page);
    constexpr float gap = 8.f;
    const Fvector2& size = sheet.GetWndSize();
    Fvector2 place;
    place.x = left ? at.lt.x - gap - size.x : (at.lt.x + at.rb.x - size.x) * 0.5f;
    place.y = left ? (at.lt.y + at.rb.y - size.y) * 0.5f : at.lt.y - gap - size.y;
    if (!left && place.y < page.lt.y)
        place.y = at.rb.y + gap;
    clamp(place.x, page.lt.x + gap, std::max(page.rb.x - gap - size.x, page.lt.x + gap));
    clamp(place.y, page.lt.y + gap, std::max(page.rb.y - gap - size.y, page.lt.y + gap));
    sheet.SetWndPos(place.sub(page.lt));
}

void pda::show_picture(CUIStatic* const picture, const shared_str& texture)
{
    if (!picture)
        return;
    const bool has = texture.size() != 0;
    if (has)
        picture->InitTexture(texture.c_str(), false);
    picture->SetVisible(has);
}

void pda::show_cut(CUIStatic* const picture, const shared_str& texture)
{
    show_picture(picture, texture);
    if (!picture || !texture.size())
        return;
    Frect cut = picture->GetTextureRect();
    if (cut.width() <= 0.f || picture->GetWidth() <= 0.f)
        return;
    const float height = cut.width() * picture->GetHeight() * UI().get_current_kx() / picture->GetWidth();
    if (height >= cut.height())
        return;
    cut.rb.y = cut.lt.y + height;
    picture->SetTextureRect(cut);
}

void pda::write(CUIStatic* const place, const pcstr words)
{
    if (place)
        place->SetText(words ? words : "");
}

void pda::write(CUIStatic* const place, const int number)
{
    string32 words;
    xr_sprintf(words, "%d", number);
    write(place, words);
}

shared_str pda::with_spaces(const int number)
{
    string32 digits, words;
    xr_sprintf(digits, "%d", _abs(number));
    const size_t count = xr_strlen(digits);
    char* to = words;
    if (number < 0)
        *to++ = '-';
    for (size_t i = 0; i < count; ++i)
    {
        if (i && (count - i) % 3 == 0)
            *to++ = ' ';
        *to++ = digits[i];
    }
    *to = 0;
    return words;
}

u32 pda::color(const pcstr name) { return UIShape::ParseColor(name, 0xFFFFFFFF); }

u32 pda::attitude_color(const ui::Attitude attitude)
{
    switch (attitude)
    {
    case ui::Attitude::Friend: return color("$good");
    case ui::Attitude::Neutral: return color("$warn");
    case ui::Attitude::Enemy:
    case ui::Attitude::Worst: return color("$bad");
    default: return color("$screen_dim");
    }
}

void pda::set_sign(CUIShape* const sign, const SUIShapeStyle::Kind kind, const u32 color)
{
    if (!sign)
        return;
    SUIShapeStyle style = sign->style;
    style.kind = kind;
    style.fill = color;
    style.radius = 0.f;
    if (kind == SUIShapeStyle::Kind::Check || kind == SUIShapeStyle::Kind::Cross)
        style.border = 1.8f;
    sign->style = style;
    sign->SetVisible(true);
}

void pda::set_attitude(CUIShape* const sign, const ui::Attitude attitude)
{
    if (!sign)
        return;
    pcstr look = nullptr;
    switch (attitude)
    {
    case ui::Attitude::None: break;
    case ui::Attitude::Friend: look = "attitude_friend"; break;
    case ui::Attitude::Neutral: look = "attitude_neutral"; break;
    case ui::Attitude::Enemy:
    case ui::Attitude::Worst: look = "attitude_enemy"; break;
    }
    const SUIShapeSkin* const skin = look ? UITheme::Skin(look) : nullptr;
    sign->SetVisible(skin != nullptr);
    if (!skin)
        return;
    sign->style = skin->looks[SUIShapeSkin::Normal];
    if (attitude == ui::Attitude::Friend)
        sign->style.Edit().radius = sign->GetHeight() * 0.5f;
}
