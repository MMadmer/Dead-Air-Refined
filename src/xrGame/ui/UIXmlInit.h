#pragma once
#include "xrUICore/XML/UIXmlInitBase.h"

class CUIDragDropListEx;
class CUIXml;
class UIHintWindow;

class CUIDragDropList;
class CUISleepStatic;

class CUIXmlInit : public CUIXmlInitBase
{
public:
    static bool InitDragDropListEx(CUIXml& xml_doc, LPCSTR path, int index, CUIDragDropListEx* pWnd);
    static bool InitSleepStatic(CUIXml& xml_doc, LPCSTR path, int index, CUISleepStatic* pWnd);
    static bool InitHintWindow(CUIXml& xml_doc, LPCSTR path, int index, UIHintWindow* pWnd);
};
