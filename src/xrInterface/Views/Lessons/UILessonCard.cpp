// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Lessons/UILessonCard.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrCore/Tuning.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"

namespace
{
// configs\engine\lesson_card.ltx
struct LessonLook
{
    float comes, goes, way, key_gap;

    void Read(const Tuning::Section& in)
    {
        in(comes, "comes", EPS);
        in(goes, "goes", EPS);
        in(way, "way");
        in(key_gap, "key_gap");
    }
};
const Tuning::Table<LessonLook> g_lesson_look{"engine_lesson_card"};
} // namespace

// The buttons a lesson is about, as they are printed on what the player holds.
class CUILessonKeys final : public CUIWindow
{
public:
    CUILessonKeys() : CUIWindow("Keys of a lesson") {}

    // False: they are shown already.
    bool Show(xr_vector<int>&& keys) { return Change(m_keys, keys); }
    // Of them all, in layout units.
    float Taken() const
    {
        float width = 0.f;
        for (const int key : m_keys)
            width += UIPadGlyph::Width(key, GetHeight()) + Gap();
        return width;
    }

    void Draw() override
    {
        Fvector2 at;
        GetAbsolutePos(at);
        at.y += GetHeight() * 0.5f;
        for (const int key : m_keys)
        {
            UIPadGlyph::DrawHint(key, "", at, GetHeight());
            at.x += UIPadGlyph::Width(key, GetHeight()) + Gap();
        }
    }
    pcstr GetDebugType() override { return "CUILessonKeys"; }

private:
    float Gap() const { return GetHeight() * g_lesson_look->key_gap * UI().get_current_kx(); }

    xr_vector<int> m_keys;
};

CUILessonCard::CUILessonCard(ui::Lessons& model) : CUIWindow("Lesson card"), m_model(model)
{
    SetWndRect(Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT));
    m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_lesson.xml");

    m_card = UIHelper::CreateNormalWindow(m_xml, "lesson", this);
    m_height = m_card->GetHeight();

    m_row = xr_new<CUIWindow>("Row of a lesson");
    m_row->SetAutoDelete(true);
    m_card->AttachChild(m_row);
    m_row->SetWndRect(Frect().set(0.f, 0.f, m_card->GetWidth(), m_height));
    if (m_xml.NavigateToNode("lesson:keys", 0))
    {
        m_keys = xr_new<CUILessonKeys>();
        m_keys->SetAutoDelete(true);
        CUIXmlInit::InitWindow(m_xml, "lesson:keys", 0, m_keys);
        m_row->AttachChild(m_keys);
    }
    m_title = UIHelper::CreateStatic(m_xml, "lesson:title", m_row, false);
    m_words = UIHelper::CreateStatic(m_xml, "lesson:words", m_row, false);
    if (m_words)
    {
        m_line = m_words->GetHeight();
        m_words_left = m_words->GetWndPos().x;
        m_words_width = m_words->GetWidth();
    }
    if (m_xml.NavigateToNode("lesson:sign", 0))
        m_sign = UIHelper::CreateShape(m_xml, "lesson:sign", m_row);

    m_binder.Watch(m_model.card, [this]
    {
        if (const std::optional<ui::LessonCard>& card = m_model.card)
            Fill(*card);
    });
    m_binder.Show(m_model);
    m_share = m_model.card.Get() ? 1.f : 0.f;
    SetVisible(m_share > 0.f);
}

void CUILessonCard::Fill(const ui::LessonCard& card)
{
    if (m_title)
        m_title->SetTextST(card.title.c_str());
    if (m_words)
        m_words->SetTextST(card.words.c_str());
    FillPicture(card.picture);
    if (m_sign)
    {
        SUIShapeStyle::Kind kind{};
        const bool known = !m_picture && card.sign.size() && UIShape::FindKind(card.sign.c_str(), kind);
        m_sign->SetVisible(known);
        if (known)
            m_sign->style.Edit().kind = kind;
    }
    FillKeys(card);
    Place();
}

// A picture of the layout by its name, `picture_<name>`; else a texture in the node `picture`.
void CUILessonCard::FillPicture(const shared_str& name)
{
    if (m_picture)
        m_card->DetachChild(m_picture);
    m_picture = nullptr;
    if (name.empty())
        return;

    string128 path;
    xr_sprintf(path, "lesson:picture_%s", name.c_str());
    if (m_xml.NavigateToNode(path, 0))
        m_picture = UIHelper::CreateNormalWindow(m_xml, path, m_card);
    else if (CUIStatic* const texture = UIHelper::CreateStatic(m_xml, "lesson:picture", m_card, false))
    {
        texture->InitTexture(name.c_str(), false);
        m_picture = texture;
    }
}

bool CUILessonCard::FillKeys(const ui::LessonCard& card)
{
    if (!m_keys)
        return false;
    xr_vector<int> keys;
    for (const int action : card.actions)
    {
        if (const int key = ui::lesson_key(action))
            keys.push_back(key);
    }
    if (!m_keys->Show(std::move(keys)))
        return false;
    // The words begin where the buttons end.
    const float shift = std::max(0.f, m_keys->GetWndPos().x + m_keys->Taken() - m_words_left);
    if (m_title)
        m_title->SetWndPos({m_words_left + shift, m_title->GetWndPos().y});
    if (m_words)
    {
        m_words->SetWndPos({m_words_left + shift, m_words->GetWndPos().y});
        m_words->SetWidth(m_words_width - shift);
    }
    return true;
}

void CUILessonCard::Place()
{
    float more = 0.f;
    if (m_words)
    {
        m_words->AdjustHeightToText();
        more = std::max(0.f, m_words->GetHeight() - m_line);
    }
    const float above = m_picture ? m_picture->GetWndPos().y + m_picture->GetHeight() : 0.f;
    m_row->SetWndPos({0.f, above});
    m_card->SetHeight(above + m_height + more);
}

void CUILessonCard::Update()
{
    m_binder.Show(m_model);
    const std::optional<ui::LessonCard>& card = m_model.card;
    if (!card && m_share <= 0.f)
        return;

    if (card && FillKeys(*card)) // the player has taken the other device, or bound another key
        Place();
    const float way = card ? Device.fTimeDelta / g_lesson_look->comes : -Device.fTimeDelta / g_lesson_look->goes;
    const float share = std::clamp(m_share + way, 0.f, 1.f);
    if (share != m_share || !GetVisible())
    {
        m_share = share;
        SetMotion({(1.f - share) * g_lesson_look->way * UI().get_current_kx(), 0.f},
            color_rgba(255, 255, 255, iFloor(share * 255.f + 0.5f)));
        SetVisible(share > 0.f);
    }
    CUIWindow::Update();
}
