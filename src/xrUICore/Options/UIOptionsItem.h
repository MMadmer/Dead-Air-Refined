#pragma once
#include "UIOptionsManager.h"

// fwd. decl.
struct xr_token;

class CUIOptionsItem
{
public:
    enum ESystemDepends : u8
    {
        sdNothing,
        sdVidRestart,
        sdSndRestart,
        sdUIRestart,
        sdSystemRestart,
        sdApplyOnChange
    };

public:
    CUIOptionsItem();
    virtual ~CUIOptionsItem();
    virtual void AssignProps(const shared_str& entry, const shared_str& group);
    void SetSystemDepends(ESystemDepends val) { m_dep = val; }
    // By its name in a layout: vid, snd, ui, restart, runtime. False: there is no such.
    bool SetSystemDepends(pcstr name);
    static CUIOptionsManager* GetOptionsManager() { return &m_optionsManager; }
    virtual void OnMessage(LPCSTR message);

    // Shows what the command holds. Nothing of it is written back: a value is the player's, and only he changes it.
    void SetCurrentOptValue();
    virtual void ShowOptValue() {} // opt->current
    virtual void SetDefaultOptValue() {} // default->current
    virtual void SaveBackUpOptValue() {} // current->backup
    virtual void SaveOptValue(); // current->opt
    virtual void UndoOptValue(); // backup->current
    virtual bool IsChangedOptValue() const = 0; // backup!=current
    void OnChangedOptValue();

protected:
    void SendMessage2Group(pcstr group, pcstr message);

    // The value of the command before the player's settings were read; none: it has no such.
    pcstr GetOptDefault() const;

    // string
    pcstr GetOptStringValue() const;
    void SaveOptStringValue(pcstr val) const;
    // integer
    void GetOptIntegerValue(int& val, int& min, int& max) const;
    void SaveOptIntegerValue(int val) const;
    // float
    void GetOptFloatValue(float& val, float& min, float& max) const;
    void SaveOptFloatValue(float val) const;
    // bool
    bool GetOptBoolValue() const;
    void SaveOptBoolValue(bool val) const;
    // token
    pcstr GetOptTokenValue() const;
    const xr_token* GetOptToken() const;

    shared_str m_entry;
    bool m_shown{}; // what the command holds; until then nothing is written
    ESystemDepends m_dep;

    static CUIOptionsManager m_optionsManager;
};
