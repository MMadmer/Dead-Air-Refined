// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrUICore/Callbacks/UIWndCallback.h"

class CUIMessageBox;

// A question over the game or the menu. It closes with any answer.
class CUIMessageBoxEx final : public CUIDialogWnd, public CUIWndCallback
{
public:
    CUIMessageBoxEx();
    ~CUIMessageBoxEx() override;
    void SetText(LPCSTR text);
    virtual bool InitMessageBox(LPCSTR xml_template);
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;

    LPCSTR GetHost();
    LPCSTR GetPassword();

    CUIWndCallback::void_function func_on_ok;
    CUIWndCallback::void_function func_on_no;
    void OnOKClicked(CUIWindow*, void*);
    void OnNOClicked(CUIWindow*, void*);

    bool NeedCenterCursor() const override { return false; }
    // Its buttons carry the answers.
    pcstr BackWords() const override { return nullptr; }
    CUIWindow* PadEntry() override;

    CUIMessageBox* m_pMessageBox;

    pcstr GetDebugType() override { return "CUIMessageBoxEx"; }

private:
    // The window is as large as the box and stands where it wants to.
    void Fit();
};
