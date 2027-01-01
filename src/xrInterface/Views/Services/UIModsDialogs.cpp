// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Services/UIModsDialogs.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/EditBox/UIEditBox.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
struct ModsDialogsData
{
    float line_gap, star_step;
    void Read(const Tuning::Section& in)
    {
        in(line_gap, "line_gap");
        in(star_step, "star_step");
    }
};
const Tuning::Table<ModsDialogsData> g_mods_dialogs{"engine_mods_dialogs"};

// Printable characters, the way the reader counts them: what the edit box holds, trimmed.
size_t mods_dialog_length(pcstr text)
{
    std::string_view view(text ? text : "");
    while (!view.empty() && static_cast<u8>(view.front()) <= ' ')
        view.remove_prefix(1);
    while (!view.empty() && static_cast<u8>(view.back()) <= ' ')
        view.remove_suffix(1);
    return view.size();
}

void mods_dialog_shift(CUIWindow* window, float by)
{
    if (window)
        window->SetWndPos(Fvector2{window->GetWndPos().x + by, window->GetWndPos().y});
}
} // namespace

// ---- the prompt -------------------------------------------------------------------------------------

CUIModsPrompt::CUIModsPrompt() : CUIDialogWnd(CUIModsPrompt::GetDebugType())
{
    m_bWorkInPause = true;
    StayAwake(true);
}

bool CUIModsPrompt::Init(CUIXml& xml)
{
    CUIXmlInit::InitWindow(xml, "prompt", 0, this);
    for (const pcstr part : {"prompt:shade", "prompt:shadow", "prompt:frame"})
        ServiceParts::CreateSign(xml, part, this);
    m_caption = UIHelper::CreateStatic(xml, "prompt:caption", this, false);
    if (m_caption)
        m_caption->SetEllipsis(true);

    m_step = xml.ReadAttribFlt("prompt:picture", 0, "step", 0.f);
    for (int i = 0; i < xml.ReadAttribInt("prompt:picture", 0, "most", 1); ++i)
    {
        Picture picture;
        picture.thumb = UIHelper::CreateStatic(xml, "prompt:picture", this, false);
        if (!picture.thumb)
            break;
        picture.initial = UIHelper::CreateStatic(xml, "prompt:picture_initial", this, false);
        picture.scan = ServiceParts::CreateSign(xml, "prompt:picture_scan", this);
        picture.sign = ServiceParts::CreateSign(xml, "prompt:picture_sign", this);
        for (CUIWindow* part : {picture.thumb, picture.initial, picture.scan, picture.sign})
            mods_dialog_shift(part, m_step * static_cast<float>(i));
        m_pictures.push_back(picture);
    }
    m_note = UIHelper::CreateStatic(xml, "prompt:note", this, false);
    m_size = UIHelper::CreateStatic(xml, "prompt:size", this, false);
    m_network = UIHelper::CreateStatic(xml, "prompt:network", this, false);
    m_doubt = UIHelper::CreateStatic(xml, "prompt:doubt", this, false);
    for (size_t i = 0; i < m_linesLeft.size(); ++i)
        if (const CUIStatic* line = Lines()[i])
            m_linesLeft[i] = line->GetWndPos().x;
    if (m_note)
    {
        m_linesTop = m_note->GetWndPos().y;
        m_lineGap = xml.ReadAttribFlt("prompt:note", 0, "gap", g_mods_dialogs->line_gap);
    }

    m_text = UIHelper::CreateStatic(xml, "prompt:text", this);
    m_inputBack = ServiceParts::CreateSign(xml, "prompt:input_back", this);
    m_input = UIHelper::CreateEditBox(xml, "prompt:input", this);
    m_inputScale = UIHelper::CreateProgressBar(xml, "prompt:input_scale", this, false);
    m_error = UIHelper::CreateStatic(xml, "prompt:error", this, false);
    m_accept = ServiceParts::CreateButton(xml, "prompt:accept", this);
    m_cancel = ServiceParts::CreateButton(xml, "prompt:cancel", this);
    if (!m_accept || !m_cancel)
        return false;
    m_buttons.Init(m_accept, m_cancel);

    const float text = m_text->GetWndPos().y, input = m_input->GetWndPos().y;
    m_folds.Init(*this);
    if (!m_pictures.empty())
        m_pictureFold = m_folds.Add(m_pictures.front().thumb->GetWndPos().y, text);
    m_textFold = m_folds.Add(text, input);
    m_inputFold = m_folds.Add(input, m_accept->GetWndPos().y);
    m_textGap = std::max(input - text - m_text->GetHeight(), 0.f);

    Register(m_accept);
    Register(m_cancel);
    AddCallback(m_accept, BUTTON_CLICKED, MakeDelegate<&CUIModsPrompt::OnAccept>(this));
    AddCallback(m_cancel, BUTTON_CLICKED, MakeDelegate<&CUIModsPrompt::OnCancel>(this));
    return true;
}

void CUIModsPrompt::Ask(Question question)
{
    m_question = std::move(question);
    if (m_caption)
        m_caption->SetText(m_question.caption.c_str());
    if (m_pictures.empty() && !m_question.said.empty())
        m_question.text = m_question.said + (m_question.text.empty() ? "" : "\\n \\n") + m_question.text;
    m_text->SetText(m_question.text.c_str());
    m_input->SetText("");
    m_length = size_t(-1);

    const bool info = m_question.accept.empty();
    m_buttons.Show(true, !info);
    m_accept->SetText(info ? StringTable().translate("st_mods_ok").c_str() : m_question.accept.c_str());
    m_cancel->SetText(m_question.cancel.empty() ? StringTable().translate("st_mods_cancel").c_str() :
                                                  m_question.cancel.c_str());

    ShowOffers();
    ShowError(nullptr);
    Lay();
    if (!IsShown())
        ShowDialog(true);
    // with a gamepad the keyboard opens when the field is chosen
    if (m_question.input && !UIPadGlyph::InUse())
        m_input->CaptureFocus(true);
}

// The mods it is about: a picture of each that there is room for, and beside them how much is to be loaded and what to
// look out for.
void CUIModsPrompt::ShowOffers()
{
    const auto& offers = m_question.offers;
    for (size_t i = 0; i < m_pictures.size(); ++i)
    {
        const Picture& picture = m_pictures[i];
        const bool shown = i < offers.size();
        ServiceParts::SetPicture(picture.thumb, picture.initial, shown ? offers[i].picture : xr_string(),
            shown ? offers[i].name : xr_string());
        if (picture.scan)
            picture.scan->Show(shown);
        if (picture.sign)
        {
            picture.sign->Show(shown);
            if (shown)
                ServiceParts::SetSign(*picture.sign, m_question.sign);
        }
    }

    u64 bytes = 0;
    bool network = false;
    xr_string doubt;
    for (const ui::ModOffer& offer : offers)
    {
        bytes += offer.bytes;
        network |= offer.network;
        if (doubt.empty())
            doubt = offer.doubt;
    }
    const auto say = [](CUIStatic* line, const xr_string& words)
    {
        if (!line)
            return;
        line->SetText(words.c_str());
        line->Show(!words.empty());
    };
    say(m_note, !m_question.note.empty() ? m_question.note : offers.size() == 1 ? offers.front().version : xr_string());
    say(m_size, bytes ? ui::SizeText(bytes) : xr_string());
    say(m_doubt, doubt);
    if (m_network)
        m_network->Show(network);

    const size_t shown = std::min(offers.size(), m_pictures.size());
    const float further = m_step * static_cast<float>(shown ? shown - 1 : 0);
    for (size_t i = 0; i < m_linesLeft.size(); ++i)
        if (CUIStatic* line = Lines()[i])
            line->SetWndPos(Fvector2{m_linesLeft[i] + further, line->GetWndPos().y});
}

void CUIModsPrompt::ShowError(pcstr id)
{
    if (!m_error)
        return;
    if (id)
        ServiceParts::SetWords(m_error, id);
    m_error->Show(id != nullptr);
}

// The box is as tall as what it says, and stays in the middle of the screen.
void CUIModsPrompt::Lay()
{
    const bool text = !m_question.text.empty(), input = m_question.input;
    m_text->Show(text);
    m_text->AdjustHeightToText();
    const float height = m_text->GetHeight();
    if (m_pictureFold)
        m_folds.Size(*m_pictureFold, m_question.offers.empty() ? 0.f : m_folds.Height(*m_pictureFold));
    m_folds.Size(*m_textFold, text ? height + m_textGap : 0.f);
    m_folds.Size(*m_inputFold, input ? m_folds.Height(*m_inputFold) : 0.f);
    m_folds.Apply();
    m_text->SetHeight(height);
    ServiceParts::Flow({m_note, m_size, m_network, m_doubt}, m_linesTop, m_lineGap);

    m_input->Show(input);
    if (m_inputBack)
        m_inputBack->Show(input);
    if (m_inputScale)
        m_inputScale->Show(input && m_question.inputLength);
}

pcstr CUIModsPrompt::Input() const { return m_input->GetText(); }

void CUIModsPrompt::Update()
{
    inherited::Update();
    if (!m_question.input || !m_question.inputLength)
        return;
    const size_t length = mods_dialog_length(m_input->GetText());
    if (length == m_length)
        return;
    m_length = length;
    if (m_inputScale)
        m_inputScale->ForceSetProgressPos(100.f * static_cast<float>(std::min(length, m_question.inputLength)) /
            static_cast<float>(m_question.inputLength));
    m_accept->Enable(length == m_question.inputLength);
    ShowError(nullptr);
}

void CUIModsPrompt::SendMessage(CUIWindow* window, s16 message, void* data)
{
    CUIWndCallback::OnEvent(window, message, data);
    inherited::SendMessage(window, message, data);
}

bool CUIModsPrompt::OnKeyboardAction(int dik, EUIMessages keyboardAction)
{
    if (keyboardAction == WINDOW_KEY_PRESSED)
    {
        if (IsBinded(kQUIT, dik))
        {
            OnCancel(nullptr, nullptr);
            return true;
        }
        // Enter answers with the safe button unless nothing can be lost
        if (dik == SDL_SCANCODE_RETURN || dik == SDL_SCANCODE_KP_ENTER)
        {
            if (!m_question.enterAccepts && !m_question.accept.empty())
                OnCancel(nullptr, nullptr);
            else if (m_accept->IsEnabled())
                OnAccept(nullptr, nullptr);
            return true;
        }
    }
    return inherited::OnKeyboardAction(dik, keyboardAction);
}

CUIWindow* CUIModsPrompt::PadEntry()
{
    if (m_question.input)
        return m_input;
    return m_question.enterAccepts || m_question.accept.empty() ? m_accept : m_cancel;
}

void CUIModsPrompt::OnAccept(CUIWindow*, void*)
{
    const auto accept = m_question.accept.empty() ? std::function<pcstr()>() : m_question.onAccept;
    if (m_question.input && accept)
    {
        if (const pcstr wrong = accept())
            ShowError(wrong);
        else
            HideDialog();
        return;
    }
    // the answer may open the next question in this same box
    HideDialog();
    if (accept)
        accept();
}

void CUIModsPrompt::OnCancel(CUIWindow*, void*) { HideDialog(); }

void CUIModsPrompt::Answer(bool accept)
{
    if (accept)
        OnAccept(nullptr, nullptr);
    else
        OnCancel(nullptr, nullptr);
}

void CUIModsPrompt::SetInput(pcstr text) { m_input->SetText(text ? text : ""); }

// ---- the review ---------------------------------------------------------------------------------------

CUIModsReview::CUIModsReview(ui::ModReview& model) : CUIDialogWnd(CUIModsReview::GetDebugType()), m_model(model)
{
    m_bWorkInPause = true;
    StayAwake(true);
}

bool CUIModsReview::Init(CUIXml& xml)
{
    CUIXmlInit::InitWindow(xml, "review", 0, this);
    for (const pcstr part : {"review:shade", "review:shadow", "review:frame"})
        ServiceParts::CreateSign(xml, part, this);
    m_caption = UIHelper::CreateStatic(xml, "review:caption", this, false);
    if (m_caption)
        m_caption->SetEllipsis(true);
    UIHelper::CreateStatic(xml, "review:stars_label", this, false);
    // five stars in a row from one template: the first one's place, then a step
    const float step = xml.ReadAttribFlt("review:star", 0, "step", g_mods_dialogs->star_step);
    for (size_t star = 0; star < std::size(m_stars); ++star)
    {
        m_stars[star] = ServiceParts::CreateButton(xml, "review:star", this);
        mods_dialog_shift(m_stars[star], step * static_cast<float>(star));
        if (m_stars[star])
            Register(m_stars[star]);
    }
    UIHelper::CreateStatic(xml, "review:name_label", this, false);
    ServiceParts::CreateSign(xml, "review:name_back", this);
    m_name = UIHelper::CreateEditBox(xml, "review:name", this);
    UIHelper::CreateStatic(xml, "review:text_label", this, false);
    ServiceParts::CreateSign(xml, "review:text_back", this);
    m_text = UIHelper::CreateEditBox(xml, "review:text", this);
    m_scale = UIHelper::CreateProgressBar(xml, "review:scale", this, false);
    m_counter = UIHelper::CreateStatic(xml, "review:counter", this, false);
    UIHelper::CreateStatic(xml, "review:note", this, false);
    m_status = UIHelper::CreateStatic(xml, "review:status", this, false);
    m_send = ServiceParts::CreateButton(xml, "review:send", this);
    m_cancel = ServiceParts::CreateButton(xml, "review:cancel", this);
    m_name->SetNextFocusCapturer(m_text);
    m_text->SetNextFocusCapturer(m_name);

    if (m_send)
    {
        Register(m_send);
        AddCallback(m_send, BUTTON_CLICKED, MakeDelegate<&CUIModsReview::OnSend>(this));
    }
    if (m_cancel)
    {
        Register(m_cancel);
        AddCallback(m_cancel, BUTTON_CLICKED, MakeDelegate<&CUIModsReview::OnCancel>(this));
    }
    m_binder.Bind(m_model.busy, [this](bool) { ShowState(); });
    m_binder.Bind(m_model.failure, [this](const xr_string&) { ShowState(); });
    m_binder.Bind(m_model.sent, [this](bool sent)
    {
        if (!sent)
            return;
        HideDialog();
        m_model.begin();
        if (onSent)
            onSent();
    });
    return true;
}

void CUIModsReview::Open(const xr_string& moduleId, const xr_string& name)
{
    m_module = moduleId;
    m_rating = 0;
    if (m_caption)
        m_caption->SetText(StringTable().Format("st_mods_review_caption",
            name.empty() ? moduleId.c_str() : name.c_str()).c_str());
    m_name->SetText("");
    m_text->SetText("");
    m_length = size_t(-1);
    m_model.begin();
    if (!IsShown())
        ShowDialog(true);
    if (!UIPadGlyph::InUse())
        m_text->CaptureFocus(true);
}

void CUIModsReview::Fill(u32 stars, pcstr text)
{
    m_rating = std::min<u32>(stars, u32(std::size(m_stars)));
    m_text->SetText(text ? text : "");
}

bool CUIModsReview::Valid() const
{
    const size_t length = mods_dialog_length(m_text->GetText());
    return m_rating >= 1 && length >= ui::ModReview::Shortest && length <= ui::ModReview::Longest;
}

void CUIModsReview::Show(bool status)
{
    inherited::Show(status);
    if (status)
        m_binder.Show(m_model);
}

void CUIModsReview::Update()
{
    inherited::Update();
    m_binder.Show(m_model);
    if (!IsShown())
        return;
    ShowStars();
    if (m_model.busy)
    {
        if (m_scale)
            ServiceParts::RunScale(*m_scale);
        return;
    }
    const size_t length = mods_dialog_length(m_text->GetText());
    if (length == m_length)
        return;
    m_length = length;
    ShowState();
}

// The stars show what a click would give while the cursor is over them.
void CUIModsReview::ShowStars()
{
    u32 shown = m_rating;
    for (u32 star = 0; star < std::size(m_stars); ++star)
        if (m_stars[star] && m_stars[star]->CursorOverWindow() && !m_model.busy)
            shown = star + 1;
    if (m_starsShown == shown)
        return;
    m_starsShown = shown;
    for (u32 star = 0; star < std::size(m_stars); ++star)
        if (m_stars[star])
            ServiceParts::SetOn(*m_stars[star], star < shown);
}

void CUIModsReview::ShowState()
{
    const bool busy = m_model.busy, failed = !m_model.failure->empty();
    const size_t length = mods_dialog_length(m_text->GetText());
    if (m_scale)
    {
        // short of what a review takes, or on its way
        m_scale->Show(busy || length < ui::ModReview::Shortest);
        if (!busy)
            m_scale->ForceSetProgressPos(
                100.f * static_cast<float>(length) / static_cast<float>(ui::ModReview::Shortest));
    }
    if (m_counter)
        m_counter->SetText(StringTable().Format("st_mods_review_counter", u32(length),
            u32(ui::ModReview::Shortest)).c_str());
    if (m_status)
    {
        // a layout without the scale says it by words
        m_status->SetText(busy ? StringTable().translate("st_mods_review_sending").c_str() : m_model.failure->c_str());
        m_status->Show(failed || (busy && !m_scale));
    }
    if (m_send)
    {
        m_send->Enable(Valid() && !busy);
        m_send->SetText(StringTable().translate(failed ? "st_mods_retry" : "st_mods_review_send").c_str());
    }
    if (m_cancel)
        m_cancel->Enable(!busy);
    m_name->Enable(!busy);
    m_text->Enable(!busy);
}

void CUIModsReview::SendMessage(CUIWindow* window, s16 message, void* data)
{
    if (message == BUTTON_CLICKED && window && !m_model.busy)
        for (u32 star = 0; star < std::size(m_stars); ++star)
            if (window == m_stars[star])
            {
                m_rating = star + 1;
                ShowState();
            }
    CUIWndCallback::OnEvent(window, message, data);
    inherited::SendMessage(window, message, data);
}

bool CUIModsReview::OnKeyboardAction(int dik, EUIMessages keyboardAction)
{
    if (keyboardAction == WINDOW_KEY_PRESSED && IsBinded(kQUIT, dik) && !m_model.busy)
    {
        HideDialog();
        return true;
    }
    return inherited::OnKeyboardAction(dik, keyboardAction);
}

void CUIModsReview::OnSend(CUIWindow*, void*)
{
    if (Valid() && !m_model.busy)
        m_model.send(m_module, m_rating, m_text->GetText(), m_name->GetText());
}

void CUIModsReview::OnCancel(CUIWindow*, void*)
{
    if (!m_model.busy)
        HideDialog();
}
