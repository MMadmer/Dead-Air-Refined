// file:		UISpinNum.h
// description:	Spin Button with text data (unlike numerical data)
// created:		15.06.2005
// author:		Serge Vynnychenko
//

#pragma once

#include "xrUICore/SpinBox/UICustomSpin.h"

class XRUICORE_API CUISpinText final : public CUICustomSpin
{
public:
    CUISpinText();

    // CUIOptionsItem
    void SetCurrentOptValue() override; // opt->current
    void SaveBackUpOptValue() override; // current->backup
    void SaveOptValue() override; // current->opt
    void UndoOptValue() override; // backup->current
    bool IsChangedOptValue() const override; // backup!=current

    // own
    void OnBtnUpClick() override;
    void OnBtnDownClick() override;

    void AddItem_(const char* item, int id);
    LPCSTR GetTokenText();

    pcstr GetDebugType() override { return "CUISpinText"; }

protected:
    bool CanPressUp() override;
    bool CanPressDown() override;
    void IncVal() override{};
    void DecVal() override{};
    void SetItem(int v);
    struct SInfo
    {
        shared_str _orig;
        shared_str _transl;
        int _id;
    };
    using Items = xr_vector<SInfo>;
    using Items_it = Items::iterator;

    Items m_list;
    int m_curItem;
    int m_opt_backup_value;
};
