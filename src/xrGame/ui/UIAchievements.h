#pragma once
#include "xrUICore/Windows/UIWindow.h"

class CUIXml;
class CUIStatic;
class UIHint;
class CUIScrollView;

class CUIAchievements final : public CUIWindow
{
    using inherited = CUIWindow;

private:
    CUIScrollView* m_parent{};
    CUIStatic* m_name{};
    CUIStatic* m_descr{};
    CUIStatic* m_icon{};
    UIHint* m_hint{};
    string128 m_functor_str;
    bool m_repeat{};

public:
    CUIAchievements(CUIScrollView* parent);
    ~CUIAchievements() override;

    void init_from_xml(CUIXml& xml);
    void Update() override;

    void SetName(LPCSTR name);
    void SetDescription(LPCSTR desc);
    void SetHint(LPCSTR hint);
    void SetIcon(LPCSTR icon);
    void SetFunctor(LPCSTR func);
    void SetRepeatable(bool repeat);

    virtual void DrawHint();
    void Reset() override;

    pcstr GetDebugType() override { return "CUIAchievements"; }

protected:
    bool ParentHasMe();
};
