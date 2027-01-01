////////////////////////////////////////////////////////////////////////////
//	Module 		: UIHelper.cpp
//	Created 	: 17.01.2008
//	Author		: Evgeniy Sokolov
//	Description : UI Helper class implementation
////////////////////////////////////////////////////////////////////////////

#include "pch.hpp"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Model/ItemDetails.h"
#include "xrEngine/AddedActions.h"
#include "xrEngine/xr_input.h"

#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/ProgressBar/UIProgressShape.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "xrUICore/Windows/UIFrameWindow.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/Hint/UIHint.h"
#include "xrInterface/Views/Items/UIDragDropReferenceList.h"
#include "xrUICore/EditBox/UIEditBox.h"
#include "xrUICore/Static/UIShape.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrUICore/ListBox/UIListBox.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUIWindow* UIHelper::CreateNormalWindow(CUIXml& xml, LPCSTR ui_path, CUIWindow* parent, bool critical /*= true*/)
{
    // If it's not critical element, then don't crash if it doesn't exist
    if (!critical && !xml.NavigateToNode(ui_path, 0))
        return nullptr;

    auto ui = xr_new<CUIWindow>(ui_path);
    if (!CUIXmlInit::InitWindow(xml, ui_path, 0, ui, critical) && !critical)
    {
        xr_delete(ui);
    }
    if (ui && parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

CUIStatic* UIHelper::CreateStatic(CUIXml& xml, LPCSTR ui_path, CUIWindow* parent, bool critical)
{
    return CreateStatic(xml, ui_path, 0, parent, critical);
}

CUIStatic* UIHelper::CreateStatic(CUIXml& xml, LPCSTR ui_path, int index, CUIWindow* parent, bool critical)
{
    // If it's not critical element, then don't crash if it doesn't exist
    if (!critical && !xml.NavigateToNode(ui_path, index))
        return nullptr;

    string256 temp;
    xr_sprintf(temp, "%s (%d)", ui_path, index);
    auto ui = xr_new<CUIStatic>(temp);
    if (!CUIXmlInit::InitStatic(xml, ui_path, index, ui, critical) && !critical)
    {
        xr_delete(ui);
    }
    if (ui && parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

CUIScrollView* UIHelper::CreateScrollView(CUIXml& xml, LPCSTR ui_path, CUIWindow* parent, bool critical /*= true*/)
{
    // If it's not critical element, then don't crash if it doesn't exist
    if (!critical && !xml.NavigateToNode(ui_path, 0))
        return nullptr;

    auto ui = xr_new<CUIScrollView>();
    if (!CUIXmlInit::InitScrollView(xml, ui_path, 0, ui, critical) && !critical)
    {
        xr_delete(ui);
    }
    if (ui && parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

CUIEditBox* UIHelper::CreateEditBox(CUIXml& xml, LPCSTR ui_path, CUIWindow* parent, bool critical)
{
    // If it's not critical element, then don't crash if it doesn't exist
    if (!critical && !xml.NavigateToNode(ui_path, 0))
        return nullptr;

    auto ui = xr_new<CUIEditBox>();
    if (!CUIXmlInit::InitEditBox(xml, ui_path, 0, ui, critical) && !critical)
    {
        xr_delete(ui);
    }
    if (ui && parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

CUIProgressBar* UIHelper::CreateProgressBar(CUIXml& xml, LPCSTR ui_path, CUIWindow* parent, bool critical)
{
    // If it's not critical element, then don't crash if it doesn't exist
    if (!critical && !xml.NavigateToNode(ui_path, 0))
        return nullptr;

    auto ui = xr_new<CUIProgressBar>();
    if (!CUIXmlInit::InitProgressBar(xml, ui_path, 0, ui))
    {
        xr_delete(ui);
    }
    if (ui && parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

CUIProgressShape* UIHelper::CreateProgressShape(CUIXml& xml, LPCSTR ui_path, CUIWindow* parent, bool critical /*= true*/)
{
    // If it's not critical element, then don't crash if it doesn't exist
    if (!critical && !xml.NavigateToNode(ui_path, 0))
        return nullptr;

    auto ui = xr_new<CUIProgressShape>();
    if (!CUIXmlInit::InitProgressShape(xml, ui_path, 0, ui))
    {
        xr_delete(ui);
    }
    if (ui && parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

CUIFrameLineWnd* UIHelper::CreateFrameLine(CUIXml& xml, LPCSTR ui_path, CUIWindow* parent, bool critical)
{
    return CreateFrameLine(xml, ui_path, 0, parent, critical);
}

CUIFrameLineWnd* UIHelper::CreateFrameLine(CUIXml& xml, LPCSTR ui_path, int index, CUIWindow* parent, bool critical)
{
    // If it's not critical element, then don't crash if it doesn't exist
    if (!critical && !xml.NavigateToNode(ui_path, index))
        return nullptr;

    auto ui = xr_new<CUIFrameLineWnd>(ui_path);
    if (!CUIXmlInit::InitFrameLine(xml, ui_path, index, ui, critical) && !critical)
    {
        xr_delete(ui);
    }
    if (ui && parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

CUIFrameWindow* UIHelper::CreateFrameWindow(CUIXml& xml, LPCSTR ui_path, CUIWindow* parent, bool critical)
{
    // If it's not critical element, then don't crash if it doesn't exist
    if (!critical && !xml.NavigateToNode(ui_path, 0))
        return nullptr;

    auto ui = xr_new<CUIFrameWindow>(ui_path);
    if (!CUIXmlInit::InitFrameWindow(xml, ui_path, 0, ui, critical) && !critical)
    {
        xr_delete(ui);
    }
    if (ui && parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

CUI3tButton* UIHelper::Create3tButton(CUIXml& xml, LPCSTR ui_path, CUIWindow* parent, bool critical)
{
    return Create3tButton(xml, ui_path, 0, parent, critical);
}

CUI3tButton* UIHelper::Create3tButton(CUIXml& xml, LPCSTR ui_path, int index, CUIWindow* parent, bool critical /*= true*/)
{
    // If it's not critical element, then don't crash if it doesn't exist
    if (!critical && !xml.NavigateToNode(ui_path, index))
        return nullptr;

    auto ui = xr_new<CUI3tButton>();
    if (!CUIXmlInit::Init3tButton(xml, ui_path, index, ui, critical) && !critical)
    {
        xr_delete(ui);
    }
    if (ui && parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

CUICheckButton* UIHelper::CreateCheck(CUIXml& xml, LPCSTR ui_path, CUIWindow* parent, bool critical)
{
    // If it's not critical element, then don't crash if it doesn't exist
    if (!critical && !xml.NavigateToNode(ui_path, 0))
        return nullptr;

    auto ui = xr_new<CUICheckButton>();
    if (!CUIXmlInit::InitCheck(xml, ui_path, 0, ui, critical) && !critical)
    {
        xr_delete(ui);
    }
    if (ui && parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

CUIShape* UIHelper::CreateShape(CUIXml& xml, pcstr ui_path, CUIWindow* parent)
{
    auto ui = xr_new<CUIShape>();
    CUIXmlInit::InitWindow(xml, ui_path, 0, ui);
    UIShape::Read(xml, ui_path, 0, ui->style.Edit());
    if (parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

CUIShapeButton* UIHelper::CreateShapeButton(CUIXml& xml, pcstr ui_path, CUIWindow* parent)
{
    auto ui = xr_new<CUIShapeButton>();
    CUIXmlInit::InitButton(xml, ui_path, 0, ui);
    ui->InitLooks(xml, ui_path, 0);
    if (parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

CUIShapeScrollView* UIHelper::CreateShapeScrollView(CUIXml& xml, pcstr ui_path, CUIWindow* parent)
{
    auto ui = xr_new<CUIShapeScrollView>();
    CUIXmlInit::InitScrollView(xml, ui_path, 0, ui);
    ui->InitLooks(xml, ui_path, 0);
    if (parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

UIHint* UIHelper::CreateHint(CUIXml& xml, LPCSTR ui_path /*, CUIWindow* parent*/, bool critical)
{
    // If it's not critical element, then don't crash if it doesn't exist
    if (!critical && !xml.NavigateToNode(ui_path, 0))
        return nullptr;

    auto ui = xr_new<UIHint>();
    ui->SetAutoDelete(true);
    ui->init_from_xml(xml, ui_path);
    return ui;
}

CUIDragDropListEx* UIHelper::CreateDragDropListEx(CUIXml& xml, LPCSTR ui_path, CUIWindow* parent, bool critical)
{
    return CreateDragDropListEx(xml, ui_path, 0, parent, critical);
}

CUIDragDropListEx* UIHelper::CreateDragDropListEx(CUIXml& xml, LPCSTR ui_path, int index, CUIWindow* parent, bool critical /*= true*/)
{
    // If it's not critical element, then don't crash if it doesn't exist
    if (!critical && !xml.NavigateToNode(ui_path, index))
        return nullptr;

    auto ui = xr_new<CUIDragDropListEx>();
    if (!CUIXmlInit::InitDragDropListEx(xml, ui_path, index, ui) && !critical) // XXX: doesn't support 'critical' param, crashes if xml node is missing
    {
        xr_delete(ui);
    }
    if (ui && parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

CUIDragDropReferenceList* UIHelper::CreateDragDropReferenceList(CUIXml& xml, LPCSTR ui_path, CUIWindow* parent, bool critical)
{
    // If it's not critical element, then don't crash if it doesn't exist
    if (!critical && !xml.NavigateToNode(ui_path, 0))
        return nullptr;

    auto ui = xr_new<CUIDragDropReferenceList>();
    if (!CUIXmlInit::InitDragDropListEx(xml, ui_path, 0, ui) && !critical) // XXX: doesn't support 'critical' param, crashes if xml node is missing
    {
        xr_delete(ui);
    }
    if (ui && parent)
    {
        parent->AttachChild(ui);
        ui->SetAutoDelete(true);
    }
    return ui;
}

shared_str UIHelper::QuickSlotKey(const size_t slot, const pcstr format)
{
    if (const EGameActions action = QuickUseAction(slot); u32(action) >= AddedActions::FirstId)
        return pInput ? GetActionBinding(action) : "";
    string128 text;
    xr_sprintf(text, format, static_cast<int>(slot + 1));
    return StringTable().translate(text);
}

void UIHelper::TellTimeLeft(CUIStatic& window, const int left, const int whole)
{
    window.SetText(ui::time_left(left).c_str());
    SUIShapeSkin* const skin = window.GetShapeSkin();
    if (!skin || skin->looks[SUIShapeSkin::Normal].kind != SUIShapeStyle::Kind::Dial)
        return;
    const float share = whole > 0 ? std::min(float(left) / float(whole), 1.f) : 1.f;
    if (std::exchange(skin->looks[SUIShapeSkin::Normal].fraction, share) != share)
        window.Stale();
}
