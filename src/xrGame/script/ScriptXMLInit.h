#pragma once

#include "xrUICore/XML//xrUIXmlParser.h"

class CUIWindow;
class CUIFrameWindow;
class CUIStatic;
class CUICheckButton;
class CUISpinNum;
class CUISpinText;
class CUISpinFlt;
class CUIComboBox;
class CUIButton;
class CUI3tButton;
class CUICheckButton;
class CUITabControl;
class CUIFrameLineWnd;
class CUIEditBox;
class CUIAnimatedStatic;
class CUISleepStatic;
class CUITrackBar;
class CUIMMShniaga;
class CUIScrollView;
class CUIListWnd;
class CUIListBox;
class CUIProgressBar;
class UIHint;

class CScriptXmlInit
{
public:
    void ParseFile(LPCSTR xml_file);
    void ParseShTexInfo(pcstr xml_file);
    void InitWindow(LPCSTR path, int index, CUIWindow* pWnd);
    UIHint* InitHint(pcstr path, CUIWindow* parent);
    CUIFrameWindow* InitFrame(LPCSTR path, CUIWindow* parent);
    CUIFrameLineWnd* InitFrameLine(LPCSTR path, CUIWindow* parent);
    CUIEditBox* InitEditBox(LPCSTR path, CUIWindow* parent);
    CUIStatic* InitStatic(LPCSTR path, CUIWindow* parent);
    CUIStatic* InitAnimStatic(LPCSTR path, CUIWindow* parent);
    CUIStatic* InitSleepStatic(LPCSTR path, CUIWindow* parent);
    CUIStatic* InitTextWnd(LPCSTR path, CUIWindow* parent);
    CUICheckButton* InitCheck(LPCSTR path, CUIWindow* parent);
    CUISpinNum* InitSpinNum(LPCSTR path, CUIWindow* parent);
    CUISpinFlt* InitSpinFlt(LPCSTR path, CUIWindow* parent);
    CUISpinText* InitSpinText(LPCSTR path, CUIWindow* parent);
    CUIComboBox* InitComboBox(LPCSTR path, CUIWindow* parent);
    CUI3tButton* Init3tButton(LPCSTR path, CUIWindow* parent);

    CUITabControl* InitTab(LPCSTR path, CUIWindow* parent);
    CUITrackBar* InitTrackBar(LPCSTR path, CUIWindow* parent);
    CUIMMShniaga* InitMMShniaga(LPCSTR path, CUIWindow* parent);
    CUIWindow* InitKeyBinding(LPCSTR path, CUIWindow* parent);
    CUIScrollView* InitScrollView(LPCSTR path, CUIWindow* parent);
    CUIListWnd* InitListWnd(pcstr path, CUIWindow* parent);
    CUIListBox* InitListBox(LPCSTR path, CUIWindow* parent);
    CUIProgressBar* InitProgressBar(LPCSTR path, CUIWindow* parent);
    // A page of the PDA with the layout of its own: pda_relations, pda_contacts, pda_encyclopedia.
    CUIWindow* InitPdaPage(pcstr name, CUIWindow* parent);

	CUIXml&	GetXml() { return m_xml; }

protected:
    CUIXml m_xml;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};
