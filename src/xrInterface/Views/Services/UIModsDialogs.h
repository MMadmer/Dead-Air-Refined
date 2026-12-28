// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/Mods.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Views/Services/ServiceParts.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/UIMessages.h"

#include <array>

class CUIEditBox;

// A question in the Mods window's own look: a caption, what it is about as pictures or as a text, an optional line of
// input and two buttons. Escape is Cancel, and so is Enter unless the question asks for nothing that loses data.
class CUIModsPrompt final : public CUIDialogWnd, public CUIWndCallback
{
    using inherited = CUIDialogWnd;

public:
    struct Question
    {
        xr_string caption, text; // UI code page
        xr_string said;          // what the pictures and the field show by themselves, for a layout without them
        xr_string accept;        // empty: an information box with one button
        xr_string cancel;        // empty: Cancel
        bool enterAccepts{};     // nothing is lost by answering yes
        bool input{};            // a line of input, masked
        size_t inputLength{};    // the answer has to be so long
        xr_vector<ui::ModOffer> offers; // what comes or goes
        ui::ModSign sign{};      // in the corner of their pictures
        xr_string note;          // beside a picture, in place of the version
        // After the box is closed. Of a question with an input it is asked before that: the id of what is wrong with
        // the answer keeps the box open.
        std::function<pcstr()> onAccept;
    };

    CUIModsPrompt();
    bool Init(CUIXml& xml);
    void Ask(Question question);
    pcstr Input() const;
    const xr_string& Caption() const { return m_question.caption; }
    // what the buttons and the keyboard do, for the console
    void Answer(bool accept);
    void SetInput(pcstr text);

    void Update() override;
    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboardAction) override;
    CUIWindow* PadEntry() override;
    pcstr GetDebugType() override { return "CUIModsPrompt"; }

private:
    // One of the pictures.
    struct Picture
    {
        CUIStatic* thumb{};
        CUIStatic* initial{};
        CUIStatic* scan{};
        CUIStatic* sign{};
    };

    void OnAccept(CUIWindow*, void*);
    void OnCancel(CUIWindow*, void*);
    void ShowOffers();
    void ShowError(pcstr id);
    void Lay();

    CUIStatic* m_caption{};
    xr_vector<Picture> m_pictures;
    CUIStatic* m_note{};
    CUIStatic* m_size{};
    CUIStatic* m_network{};
    CUIStatic* m_doubt{};
    // What is said beside the pictures, one under another, and where each of them begins.
    [[nodiscard]] std::array<CUIStatic*, 4> Lines() const { return {m_note, m_size, m_network, m_doubt}; }
    std::array<float, 4> m_linesLeft{};
    float m_step{}, m_lineGap{}, m_linesTop{};
    CUIStatic* m_text{};
    CUIWindow* m_inputBack{};
    CUIEditBox* m_input{};
    CUIProgressBar* m_inputScale{};
    CUIStatic* m_error{};
    CUIButton* m_accept{};
    CUIButton* m_cancel{};
    ServiceParts::ButtonPair m_buttons;
    ServiceParts::Folds m_folds;
    std::optional<size_t> m_pictureFold, m_textFold, m_inputFold;
    float m_textGap{};
    size_t m_length{size_t(-1)};
    Question m_question;
};

// Writing a review (MOD_CATALOG 12): stars picked by a click, a text of 30 characters at least, a
// name if the player wants one. The review is signed and paid for with a proof of work on a
// worker, so the dialog stays until the catalog client says how it went.
class CUIModsReview final : public CUIDialogWnd, public CUIWndCallback
{
    using inherited = CUIDialogWnd;

public:
    explicit CUIModsReview(ui::ModReview& model = ui::mod_review());
    bool Init(CUIXml& xml);
    // `name` is the module's name in the UI code page
    void Open(const xr_string& moduleId, const xr_string& name);
    const xr_string& ModuleId() const { return m_module; }
    // what the console hands over for a test: the stars and the text, UI code page
    void Fill(u32 stars, pcstr text);
    void Send() { OnSend(nullptr, nullptr); }
    // called once the review is on its way
    std::function<void()> onSent;

    void Show(bool status) override;
    void Update() override;
    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboardAction) override;
    CUIWindow* PadEntry() override { return m_stars[0]; }
    pcstr BackWords() const override { return m_model.busy ? nullptr : inherited::BackWords(); }
    pcstr GetDebugType() override { return "CUIModsReview"; }

private:
    void OnSend(CUIWindow*, void*);
    void OnCancel(CUIWindow*, void*);
    void ShowState();
    void ShowStars();
    [[nodiscard]] bool Valid() const;

    CUIStatic* m_caption{};
    CUIButton* m_stars[5]{};
    u32 m_starsShown{u32(-1)};
    CUIEditBox* m_name{};
    CUIEditBox* m_text{};
    CUIProgressBar* m_scale{};
    CUIStatic* m_counter{};
    CUIStatic* m_status{};
    CUIButton* m_send{};
    CUIButton* m_cancel{};
    xr_string m_module;
    u32 m_rating{};
    size_t m_length{size_t(-1)};

    ui::ModReview& m_model;
    ui::Binder m_binder;
};
