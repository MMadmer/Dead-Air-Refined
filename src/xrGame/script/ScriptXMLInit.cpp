#include "pch_script.h"

#include "script/ScriptXMLInit.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/SpinBox/UISpinNum.h"
#include "xrUICore/SpinBox/UISpinText.h"
#include "xrUICore/ComboBox/UIComboBox.h"
#include "xrUICore/TabControl/UITabControl.h"
#include "xrUICore/Windows/UIFrameWindow.h"
#include "xrUICore/Hint/UIHint.h"
#include "xrInterface/Views/Menu/UIKeyBinding.h"
#include "xrInterface/Views/Menu/UIEditKeyBind.h"
#include "xrUICore/EditBox/UIEditBox.h"
#include "xrUICore/Static/UIAnimatedStatic.h"
#include "xrInterface/Views/Talk/UISleepStatic.h"
#include "xrUICore/TrackBar/UITrackBar.h"
#include "xrInterface/Views/Menu/UIMMShniaga.h"
#include "xrInterface/Views/Menu/UISaveRow.h"
#include "xrInterface/Views/Menu/UISaveShot.h"
#include "xrInterface/Views/Menu/UIOptionRow.h"
#include "xrInterface/Views/Menu/UIOptionsView.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrInterface/Views/Inventory/UIThingCell.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/ListWnd/UIListWnd.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/ListBox/UIListBox.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/XML/UIXmlInitBase.h"

void _attach_child(CUIWindow* _child, CUIWindow* _parent)
{
    if (!_parent)
        return;

    _child->SetAutoDelete(true);
    CUIScrollView* _parent_scroll = smart_cast<CUIScrollView*>(_parent);
    if (_parent_scroll)
        _parent_scroll->AddWindow(_child, true);
    else
        _parent->AttachChild(_child);
}

void CScriptXmlInit::ParseFile(LPCSTR xml_file) { m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, xml_file); }

void CScriptXmlInit::ParseShTexInfo(pcstr xml_file)
{
    CUITextureMaster::ParseShTexInfo(xml_file);
}

void CScriptXmlInit::InitWindow(LPCSTR path, int index, CUIWindow* pWnd)
{
    CUIXmlInit::InitWindow(m_xml, path, index, pWnd);
}

UIHint* CScriptXmlInit::InitHint(pcstr path, CUIWindow* parent)
{
    UIHint* pWnd = xr_new<UIHint>();
    pWnd->init_from_xml(m_xml, path);
    _attach_child(pWnd, parent);
	return pWnd;
}

CUIFrameWindow* CScriptXmlInit::InitFrame(LPCSTR path, CUIWindow* parent)
{
    CUIFrameWindow* pWnd = xr_new<CUIFrameWindow>(path);
    CUIXmlInit::InitFrameWindow(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIFrameLineWnd* CScriptXmlInit::InitFrameLine(LPCSTR path, CUIWindow* parent)
{
    CUIFrameLineWnd* pWnd = xr_new<CUIFrameLineWnd>(path);
    CUIXmlInit::InitFrameLine(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIEditBox* CScriptXmlInit::InitEditBox(LPCSTR path, CUIWindow* parent)
{
    CUIEditBox* pWnd = xr_new<CUIEditBox>();
    CUIXmlInit::InitEditBox(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIStatic* CScriptXmlInit::InitStatic(LPCSTR path, CUIWindow* parent)
{
    CUIStatic* pWnd = xr_new<CUIStatic>(path);
    CUIXmlInit::InitStatic(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIStatic* CScriptXmlInit::InitTextWnd(LPCSTR path, CUIWindow* parent)
{
    auto* pWnd = xr_new<CUIStatic>(path);
    CUIXmlInit::InitStatic(m_xml, path, 0, pWnd, true, true);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIStatic* CScriptXmlInit::InitAnimStatic(LPCSTR path, CUIWindow* parent)
{
    CUIAnimatedStatic* pWnd = xr_new<CUIAnimatedStatic>();
    CUIXmlInit::InitAnimatedStatic(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIStatic* CScriptXmlInit::InitSleepStatic(LPCSTR path, CUIWindow* parent)
{
    CUISleepStatic* pWnd = xr_new<CUISleepStatic>();
    CUIXmlInit::InitSleepStatic(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIScrollView* CScriptXmlInit::InitScrollView(LPCSTR path, CUIWindow* parent)
{
    CUIScrollView* pWnd = xr_new<CUIScrollView>();
    CUIXmlInit::InitScrollView(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIListWnd* CScriptXmlInit::InitListWnd(pcstr path, CUIWindow* parent)
{
    CUIListWnd* pWnd = xr_new<CUIListWnd>();
    CUIXmlInit::InitListWnd(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIListBox* CScriptXmlInit::InitListBox(LPCSTR path, CUIWindow* parent)
{
    CUIListBox* pWnd = xr_new<CUIListBox>();
    CUIXmlInit::InitListBox(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUICheckButton* CScriptXmlInit::InitCheck(LPCSTR path, CUIWindow* parent)
{
    CUICheckButton* pWnd = xr_new<CUICheckButton>();
    CUIXmlInit::InitCheck(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUISpinNum* CScriptXmlInit::InitSpinNum(LPCSTR path, CUIWindow* parent)
{
    CUISpinNum* pWnd = xr_new<CUISpinNum>();
    CUIXmlInit::InitSpin(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUISpinFlt* CScriptXmlInit::InitSpinFlt(LPCSTR path, CUIWindow* parent)
{
    CUISpinFlt* pWnd = xr_new<CUISpinFlt>();
    CUIXmlInit::InitSpin(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUISpinText* CScriptXmlInit::InitSpinText(LPCSTR path, CUIWindow* parent)
{
    CUISpinText* pWnd = xr_new<CUISpinText>();
    CUIXmlInit::InitSpin(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIComboBox* CScriptXmlInit::InitComboBox(LPCSTR path, CUIWindow* parent)
{
    CUIComboBox* pWnd = xr_new<CUIComboBox>();
    CUIXmlInit::InitComboBox(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUI3tButton* CScriptXmlInit::Init3tButton(LPCSTR path, CUIWindow* parent)
{
    CUI3tButton* pWnd = xr_new<CUI3tButton>();
    CUIXmlInit::Init3tButton(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUITabControl* CScriptXmlInit::InitTab(LPCSTR path, CUIWindow* parent)
{
    CUITabControl* pWnd = xr_new<CUITabControl>();
    CUIXmlInit::InitTabControl(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIMMShniaga* CScriptXmlInit::InitMMShniaga(LPCSTR path, CUIWindow* parent)
{
    CUIMMShniaga* pWnd = xr_new<CUIMMShniaga>();
    pWnd->InitShniaga(m_xml, path);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIWindow* CScriptXmlInit::InitKeyBinding(LPCSTR path, CUIWindow* parent)
{
    CUIKeyBinding* pWnd = xr_new<CUIKeyBinding>();
    pWnd->InitFromXml(m_xml, path);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUITrackBar* CScriptXmlInit::InitTrackBar(LPCSTR path, CUIWindow* parent)
{
    CUITrackBar* pWnd = xr_new<CUITrackBar>();
    CUIXmlInit::InitTrackBar(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIProgressBar* CScriptXmlInit::InitProgressBar(LPCSTR path, CUIWindow* parent)
{
    CUIProgressBar* pWnd = xr_new<CUIProgressBar>();
    CUIXmlInit::InitProgressBar(m_xml, path, 0, pWnd);
    _attach_child(pWnd, parent);
    return pWnd;
}

CUIWindow* CScriptXmlInit::InitPdaPage(const pcstr name, CUIWindow* const parent)
{
    CUIWindow* const page = pda::make_page(name);
    if (page)
        _attach_child(page, parent);
    return page;
}

void CScriptXmlInit::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CScriptXmlInit>("CScriptXmlInit")
            .def(constructor<>())
            .def("ParseFile", &CScriptXmlInit::ParseFile)
            .def("ParseShTexInfo", &CScriptXmlInit::ParseShTexInfo)
            .def("InitWindow", &CScriptXmlInit::InitWindow)
            .def("InitHint", &CScriptXmlInit::InitHint)
            .def("InitFrame", &CScriptXmlInit::InitFrame)
            .def("InitFrameLine", &CScriptXmlInit::InitFrameLine)
            .def("InitEditBox", &CScriptXmlInit::InitEditBox)
            .def("InitStatic", &CScriptXmlInit::InitStatic)
            .def("InitTextWnd", &CScriptXmlInit::InitTextWnd)
            .def("InitLabel", &CScriptXmlInit::InitStatic)
            .def("InitAnimStatic", &CScriptXmlInit::InitAnimStatic)
            .def("InitSleepStatic", &CScriptXmlInit::InitSleepStatic)
            .def("InitButton", +[](CScriptXmlInit* self, pcstr path, CUIWindow* parent)
            {
                CUIButton* pWnd = xr_new<CUIButton>();
                CUIXmlInit::InitButton(self->m_xml, path, 0, pWnd);
                pWnd->SetAutoDelete(true);
                _attach_child(pWnd, parent);
                return pWnd;
            })
            .def("Init3tButton", &CScriptXmlInit::Init3tButton)
            .def("InitCheck", &CScriptXmlInit::InitCheck)
            .def("InitSpinNum", &CScriptXmlInit::InitSpinNum)
            .def("InitSpinFlt", &CScriptXmlInit::InitSpinFlt)
            .def("InitSpinText", &CScriptXmlInit::InitSpinText)
            .def("InitComboBox", &CScriptXmlInit::InitComboBox)
            .def("InitTab", &CScriptXmlInit::InitTab)
            .def("InitTrackBar", &CScriptXmlInit::InitTrackBar)
            .def("InitCDkey", &CScriptXmlInit::InitEditBox)
            .def("InitMPPlayerName", &CScriptXmlInit::InitEditBox)
            .def("InitKeyBinding", &CScriptXmlInit::InitKeyBinding)
            // One key cell of an action, as the key list puts two in each of its rows: the node gives
            // its place and text colour, and it saves into the key_binding options group like theirs.
            // nil for an action the engine does not know.
            .def("InitKeyBind", +[](CScriptXmlInit* self, pcstr path, CUIWindow* parent, pcstr action, bool primary) -> CUIStatic*
            {
                if (!action || !ActionNameToPtr(action, true))
                    return nullptr;
                CUIEditKeyBind* pWnd = xr_new<CUIEditKeyBind>(primary);
                CUIXmlInit::InitStatic(self->m_xml, path, 0, pWnd);
                pWnd->InitKeyBind(pWnd->GetWndPos(), pWnd->GetWndSize());
                pWnd->AssignProps(action, "key_binding");
                _attach_child(pWnd, parent);
                return pWnd;
            })
            .def("NodeExist", +[](CScriptXmlInit* self, pcstr path) { return self->m_xml.NavigateToNode(path, 0) != nullptr; })
            // The same for the action's button of the gamepad, shown as its sign.
            .def("InitPadBind", +[](CScriptXmlInit* self, pcstr path, CUIWindow* parent, pcstr action) -> CUIStatic*
            {
                if (!action || !ActionNameToPtr(action, true) || !path)
                    return nullptr;
                CUIEditKeyBind* pWnd = xr_new<CUIEditKeyBind>(false, true);
                CUIXmlInit::InitStatic(self->m_xml, path, 0, pWnd);
                pWnd->InitKeyBind(pWnd->GetWndPos(), pWnd->GetWndSize());
                pWnd->AssignProps(action, "key_binding");
                _attach_child(pWnd, parent);
                return pWnd;
            })
            .def("InitMMShniaga", &CScriptXmlInit::InitMMShniaga)
            // What a list says of a save, and its picture alone.
            .def("InitSaveRow", +[](CScriptXmlInit* self, pcstr path, CUIWindow* parent)
            {
                auto* row = xr_new<CUISaveRow>();
                row->InitFromXml(self->m_xml, path);
                _attach_child(row, parent);
                return row;
            })
            .def("InitSaveShot", +[](CScriptXmlInit* self, pcstr path, CUIWindow* parent)
            {
                auto* shot = xr_new<CUISaveShot>();
                shot->InitFromXml(self->m_xml, path);
                _attach_child(shot, parent);
                return shot;
            })
            // A row of the options and its name.
            .def("InitOptionRow", +[](CScriptXmlInit* self, pcstr path, pcstr caption, CUIWindow* parent)
            {
                auto* row = xr_new<CUIOptionRow>();
                CUIXmlInit::InitStatic(self->m_xml, path, 0, row);
                auto* name = xr_new<CUIStatic>("Caption");
                CUIXmlInit::InitStatic(self->m_xml, caption, 0, name);
                _attach_child(name, row);
                row->SetCaption(name);
                _attach_child(row, parent);
                return row;
            })
            // The pane beside the rows of the options.
            .def("InitOptionsView", +[](CScriptXmlInit* self, pcstr path, CUIWindow* parent)
            {
                CUIOptionsView* pWnd = xr_new<CUIOptionsView>();
                CUIXmlInit::InitWindow(self->m_xml, path, 0, pWnd);
                _attach_child(pWnd, parent);
                return pWnd;
            })
            // The picture of an item, and what it shows; false: the section has none.
            .def("InitItemIcon", +[](CScriptXmlInit* self, pcstr path, CUIWindow* parent) -> CUIStatic*
            {
                auto* icon = xr_new<CUIItemIcon>("Item");
                CUIXmlInit::InitStatic(self->m_xml, path, 0, icon);
                _attach_child(icon, parent);
                return icon;
            })
            .def("ShowItem", +[](CScriptXmlInit*, CUIStatic* window, pcstr section) -> bool
            {
                auto* icon = smart_cast<CUIItemIcon*>(window);
                const auto view = icon ? ui::items().of_section(section) : std::nullopt;
                if (view)
                    icon->Show(*view);
                return view.has_value();
            })
            // The picture of a thing with its wear, its number and what it adds.
            .def("InitThingCell", +[](CScriptXmlInit* self, pcstr path, CUIWindow* parent)
            {
                auto* cell = xr_new<CUIThingCell>();
                cell->Init(self->m_xml, path);
                _attach_child(cell, parent);
                return cell;
            })
            // The strip a window says in what its buttons do (CUIScriptWnd::AddInput).
            .def("InitHintStrip", +[](CScriptXmlInit* self, pcstr path, CUIDialogWnd* window) { window->InitHintStrip(self->m_xml, path); })
            .def("InitHintStrip", +[](CScriptXmlInit* self, pcstr path, CUIDialogWnd* window, CUIWindow* form)
                { window->InitHintStrip(self->m_xml, path, form); })
            .def("InitScrollView", &CScriptXmlInit::InitScrollView)
            .def("InitList", &CScriptXmlInit::InitListWnd)
            .def("InitListBox", &CScriptXmlInit::InitListBox)
            .def("InitAutoStaticGroup", +[](CScriptXmlInit* self, pcstr path, CUIWindow* pWnd)
            {
                CUIXmlInit::InitAutoStaticGroup(self->m_xml, path, 0, pWnd);
            })
            .def("InitProgressBar", &CScriptXmlInit::InitProgressBar)
            .def("InitPdaPage", &CScriptXmlInit::InitPdaPage)
    ];
}
