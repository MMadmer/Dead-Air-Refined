//
#pragma once
#include "xrUICore/EditBox/UIEditBox.h"

class CUICDkey final : public CUIEditBox
{
private:
    using inherited = CUIEditBox;

public:
    CUICDkey();
    void SetText(LPCSTR str) override {}
    virtual LPCSTR GetText();

    // CUIOptionsItem
    void SetCurrentOptValue() override; // opt->current
    void SaveBackUpOptValue() override; // current->backup
    void SaveOptValue() override; // current->opt
    void UndoOptValue() override; // backup->current
    bool IsChangedOptValue() const override; // backup!=current

    void CreateCDKeyEntry();
    void assign_callbacks();

    void Show(bool status) override;
    void Draw() override;
    void OnFocusLost() override;

    pcstr GetDebugType() override { return "CUICDkey"; }

private:
    void paste_from_clipboard();

private:
    string512 m_opt_backup_value;
    bool m_view_access;
}; // class CUICDkey

class CUIMPPlayerName final : public CUIEditBox
{
private:
    using inherited = CUIEditBox;

public:
    CUIMPPlayerName() = default;

    //	virtual	void	SetText			(LPCSTR str) {}

    //	virtual void	SetCurrentValue();
    //	virtual void	SaveValue();
    //	virtual bool	IsChanged();

    void OnFocusLost() override;

    pcstr GetDebugType() override { return "CUIMPPlayerName"; }
}; // class CUIMPPlayerName

extern void GetCDKey_FromRegistry(char* cdkey);
extern void WriteCDKey_ToRegistry(pstr cdkey);
extern void GetPlayerName_FromRegistry(char* name, u32 const name_size);
extern void WritePlayerName_ToRegistry(pstr name);
