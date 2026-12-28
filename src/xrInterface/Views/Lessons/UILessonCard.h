// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/Lessons.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/XML/xrUIXmlParser.h"

class CUIShape;
class CUIStatic;
class CUILessonKeys;

// The card of a lesson over the game (ui::Lessons): the button, a few words, a pictogram or a picture. It takes no
// input.
class CUILessonCard final : public CUIWindow
{
public:
    explicit CUILessonCard(ui::Lessons& model);

    // The game calls it once a frame, whether there is a card or not.
    void Update() override;
    pcstr GetDebugType() override { return "CUILessonCard"; }

private:
    void Fill(const ui::LessonCard& card);
    void FillPicture(const shared_str& name);
    bool FillKeys(); // false: nothing has changed
    void Place();

    ui::Lessons& m_model;
    ui::Binder m_binder;
    CUIXml m_xml;

    CUIWindow* m_card{};
    CUIWindow* m_picture{};
    CUIWindow* m_row{};
    CUILessonKeys* m_keys{};
    CUIStatic* m_title{};
    CUIStatic* m_words{};
    CUIShape* m_sign{};

    xr_vector<int> m_actions;
    float m_height{}; // of the card without a picture
    float m_line{};   // of the words, in one line
    float m_words_left{}, m_words_width{};
    float m_share{};  // of its way onto the screen
};
