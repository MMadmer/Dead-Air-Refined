#pragma once
#include "xrUICore/Options/UIOptionsItem.h"
#include "xrUICore/EditBox/UICustomEdit.h"

class CUIFrameLineWnd;

class XRUICORE_API CUIEditBox : public CUIOptionsItem, public CUICustomEdit
{
public:
    CUIEditBox();

    void InitCustomEdit(Fvector2 pos, Fvector2 size) override;

    // CUIOptionsItem
    void SetCurrentOptValue() override; // opt->current
    void SaveBackUpOptValue() override; // current->backup
    void SaveOptValue() override; // current->opt
    void UndoOptValue() override; // backup->current
    bool IsChangedOptValue() const override; // backup!=current

    // CUIMultiTextureOwner
    bool InitTexture(pcstr texture, bool fatal = true) override;
    bool InitTextureEx(pcstr texture, pcstr shader, bool fatal = true) override;

    pcstr GetDebugType() override { return "CUIEditBox"; }

protected:
    CUIFrameLineWnd* m_frameLine;
    shared_str m_opt_backup_value;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIWindow);
};
