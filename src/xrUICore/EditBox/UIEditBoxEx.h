#pragma once
#include "xrUICore/EditBox/UICustomEdit.h"

class CUIFrameWindow;

class CUIEditBoxEx final : public CUICustomEdit
{
public:
    CUIEditBoxEx();
    ~CUIEditBoxEx() override;

    void InitCustomEdit(Fvector2 pos, Fvector2 size) override;

    // CUIMultiTextureOwner
    bool InitTexture(pcstr texture, bool fatal = true) override;
    bool InitTextureEx(pcstr texture, pcstr shader, bool fatal = true) override;

    pcstr GetDebugType() override { return "CUIEditBoxEx"; }

protected:
    CUIFrameWindow* m_pFrameWindow;
};
