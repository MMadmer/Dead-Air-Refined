#pragma once
#include "xrUICore/Static/UIStatic.h"

class CUI3tButton;
class CUIEditBox;

class CUIMessageBox final : public CUIStatic
{
private:
    using inherited = CUIStatic;

public:
    CUIMessageBox();
    ~CUIMessageBox() override;

    //разновидности MessageBox
    enum E_MESSAGEBOX_STYLE {
        MESSAGEBOX_OK,
        MESSAGEBOX_INFO,
        MESSAGEBOX_YES_NO,
        MESSAGEBOX_YES_NO_CANCEL,
        MESSAGEBOX_DIRECT_IP,
        MESSAGEBOX_PASSWORD,
        MESSAGEBOX_RA_LOGIN,
        MESSAGEBOX_QUIT_WINDOWS,
        MESSAGEBOX_QUIT_GAME,
        MESSAGEBOX_YES_NO_COPY
    };

    virtual bool InitMessageBox(LPCSTR xml_template);
    void Clear();
    void SetText(LPCSTR str) override;
    LPCSTR GetText() const override;
    LPCSTR GetHost();
    LPCSTR GetPassword();
    E_MESSAGEBOX_STYLE GetBoxStyle() { return m_eMessageBoxStyle; };
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    void Update() override;
    // Where the gamepad begins: at the refusal, when the other answer cannot be taken back - refuse_first="1" of the
    // template, and whatever quits the game.
    CUIWindow* FirstAnswer() const;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData) override;

    void OnYesOk();

    pcstr GetDebugType() override { return "CUIMessageBox"; }

protected:
    xr_string m_ret_val;
    CUI3tButton* m_UIButtonYesOk;
    CUI3tButton* m_UIButtonNo;
    CUI3tButton* m_UIButtonCancel;
    CUI3tButton* m_UIButtonCopy;

    CUIStatic* m_UIStaticPicture;
    CUIStatic* m_UIStaticText;
    CUIStatic* m_UIStaticHost;
    CUIStatic* m_UIStaticPass;
    CUIStatic* m_UIStaticUserPass;
    CUIEditBox* m_UIEditHost;
    CUIEditBox* m_UIEditPass;
    CUIEditBox* m_UIEditUserPass;
    CUIEditBox* m_UIEditURL;

    E_MESSAGEBOX_STYLE m_eMessageBoxStyle;
    bool m_allowInputHandling{};
    bool m_refuse_first{};
    bool m_grows{};  // grows="1" of the template: the box is as high as its text needs
    float m_grown{}; // by how much it is higher than the template now

private:
    void Grow();
    CUI3tButton* Refusal() const;

    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIStatic);
};
