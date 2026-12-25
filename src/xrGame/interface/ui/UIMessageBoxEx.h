#pragma once
#include "interface/ui/UIDialogWnd.h"
#include "xrUICore/Callbacks/UIWndCallback.h"

class CUIWindow;

class CUIMessageBox;

class CUIMessageBoxEx final : public CUIDialogWnd, public CUIWndCallback
{
public:
    CUIMessageBoxEx();
    ~CUIMessageBoxEx() override;
    void SetText(LPCSTR text);
    LPCSTR GetText();
    virtual bool InitMessageBox(LPCSTR xml_template);
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;

    LPCSTR GetHost();
    LPCSTR GetPassword();

    void SetTextEditURL(LPCSTR text);
    LPCSTR GetTextEditURL();

    CUIWndCallback::void_function func_on_ok;
    CUIWndCallback::void_function func_on_no;
    void OnOKClicked(CUIWindow*, void*);
    void OnNOClicked(CUIWindow*, void*);

    bool NeedCursor() const override;
    bool NeedCenterCursor() const override { return false; }
    void PadHints(xr_vector<SPadHint>& hints) const override { hints.clear(); } // its buttons carry their signs
    CUIMessageBox* m_pMessageBox;

    pcstr GetDebugType() override { return "CUIMessageBoxEx"; }
};
