#pragma once

#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/uiabstract.h"

class CUIFrameWindow;
class CUIFrameLineWnd;
class CUIAnimatedStatic;
class CUIStatic;
class CUICharacterInfo;
class CUIScrollView;
class CUIXml;

class CUIActorInfoWnd final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    CUIActorInfoWnd();
    bool Init();

    void Show(bool status) override;
    CUIScrollView& DetailList() { return *UIDetailList; }
    CUIScrollView& MasterList() { return *UIMasterList; }
    void FillPointsDetail(const shared_str& idx);
    void Reset() override;

    pcstr GetDebugType() override { return "CUIActorInfoWnd"; }

protected:
    CUIFrameWindow* UIInfoFrame{};
    CUIFrameLineWnd* UIInfoHeader{};
    CUIFrameWindow* UICharIconFrame{};
    CUIFrameLineWnd* UICharIconHeader{};
    CUIAnimatedStatic* UIAnimatedIcon{};

    CUIWindow* UICharacterWindow{};
    CUICharacterInfo* UICharacterInfo{};

    CUIScrollView* UIMasterList{};
    CUIScrollView* UIDetailList{};

    void FillPointsInfo();
    void FillReputationDetails(CUIXml* xml, LPCSTR path);
    void FillMasterPart(CUIXml* xml, const shared_str& key_name);
};

class CUIActorStaticticHeader final : public CUIWindow, public CUISelectable
{
    CUIActorInfoWnd* m_actorInfoWnd;
protected:
    u32 m_stored_alpha;
public:
    CUIStatic* m_text1;
    CUIStatic* m_text2;
public:
    CUIActorStaticticHeader(CUIActorInfoWnd* w);
    void Init(CUIXml* xml, LPCSTR path, int idx_in_xml);
    bool OnMouseDown(int mouse_btn) override;
    void SetSelected(bool b) override;

    shared_str m_id;

public:
    pcstr GetDebugType() override { return "CUIActorStaticticHeader"; }
};

class CUIActorStaticticDetail final : public CUIWindow
{
public:
    CUIStatic* m_text0;
    CUIStatic* m_text1;
    CUIStatic* m_text2;
    CUIStatic* m_text3;

public:
    CUIActorStaticticDetail() : CUIWindow(CUIActorStaticticDetail::GetDebugType()) {}
    void Init(CUIXml* xml, LPCSTR path, int xml_idx);

    pcstr GetDebugType() override { return "CUIActorStaticticDetail"; }
};
