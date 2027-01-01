#pragma once

#include "xrUICore/TunedColor.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"

class CUIStatic;

struct WordList
{
    u32 words;
    float words_left, row_short;
    shared_str chosen_picture;

    void Read(const Tuning::Section& in)
    {
        ui::tuned::Color(in, words, "words");
        in(words_left, "words_left");
        in(row_short, "row_short");
        in(chosen_picture, "chosen_picture");
    }
};
inline const Tuning::Table<WordList> g_word_list{"engine_word_list"};

class CUIListBoxItem : public CUIFrameLineWnd, public CUISelectable
{
    using inherited = CUIFrameLineWnd;

public:
    CUIListBoxItem(float height);
    ~CUIListBoxItem() override;

    void Draw() override;
    void SetSelected(bool selected) override { Change(m_bSelected, selected); }
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnMouseDown(int mouse_btn) override;
    void OnFocusReceive() override;
    void InitDefault();
    void SetTAG(u32 value);
    u32 GetTAG();

    void SetData(void* data);
    void* GetData();

    CUIStatic* AddTextField(LPCSTR txt, float width);
    CUIStatic* AddIconField(float width);

    CUIStatic* GetTextItem() const { return m_text; }
    // TextControl
    void SetText(LPCSTR txt);
    LPCSTR GetText();
    void SetTextColor(u32 color);
    u32 GetTextColor();
    void SetFont(CGameFont* F) override;
    CGameFont* GetFont() override;

    pcstr GetDebugType() override { return "CUIListBoxItem"; }

protected:
    u8 ShapeLook() const override;
    // the text's own colour, for a look the skin gives none
    u32 m_skin_text_base{};
    bool m_skin_text_base_set{};
    CUIStatic* m_text;
    u32 tag;
    void* pData;
    float FieldsLength() const;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIFrameLineWnd);
};
