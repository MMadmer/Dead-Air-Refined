#include "pch.hpp"
#include "xrUIXmlParser.h"

#include "ui_base.h"

#include "xrCore/Platform/Thread.h"
#include "xrCommon/xr_unordered_map.h"

namespace
{
struct SharedLayouts
{
    struct Layout
    {
        std::shared_ptr<XmlTree> tree;
        xr_string file; // the one of the folders and forms of the screen it was found in
    };

    xr_unordered_map<xr_string, Layout> layouts;
    u32 configs{}; // FS.configs_mounted() they were read at
    [[maybe_unused]] const u32 thread = Platform::thread_id();
};

SharedLayouts& shared_layouts()
{
    static SharedLayouts instance;
    return instance;
}
} // namespace

bool CUIXml::Load(pcstr path_alias, pcstr path, pcstr path2, pcstr xml_filename, bool fatal /*= true*/)
{
    SharedLayouts& shared = shared_layouts();
    VERIFY(shared.thread == Platform::thread_id());
    if (const u32 configs = FS.configs_mounted(); shared.configs != configs)
    {
        shared.layouts.clear();
        shared.configs = configs;
    }

    xr_string key = UICore::is_widescreen() ? "wide" : "";
    for (const pcstr part : {path_alias, path, path2, xml_filename})
        (key += '|') += part;
    if (const auto it = shared.layouts.find(key); it != shared.layouts.end())
    {
        ReadFrom(it->second.tree, it->second.file.c_str());
        return true;
    }

    if (!LoadOnce(path_alias, path, path2, xml_filename, fatal))
        return false;
    shared.layouts.emplace(std::move(key), SharedLayouts::Layout{Tree(), m_xml_file_name});
    return true;
}

void CUIXml::ForgetLayouts() { shared_layouts().layouts.clear(); }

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
