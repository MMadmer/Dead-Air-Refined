#include "pch.hpp"
#include "xrUIXmlParser.h"

#include "ui_base.h"

shared_str CUIXml::correct_file_name(pcstr path, pcstr fn)
{
    if (0 == xr_strcmp(path, UI_PATH))
    {
        return UICore::get_xml_name(UI_PATH_WITH_DELIMITER, fn);
    }
    if (0 == xr_strcmp(path, UI_PATH_DEFAULT))
    {
        return UICore::get_xml_name(UI_PATH_DEFAULT_WITH_DELIMITER, fn);
    }

    return fn;
}

CUIXml::CUIXml()
{}

CUIXml::~CUIXml()
{}
