// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// [classes] of mod.ltx: server classes of modules' scripts over those the game's scripts have registered. They have names and no
// numbers, so `clsid` stays what it is, and an object keeps the class id of the engine's class.

#include "StdAfx.h"
#include "base/object_factory.h"

#include "base/object_item_script.h"
#include "object/object_item_over.h"

namespace
{
bool is_name_of(const CObjectItemAbstract& item, const xr_string& name)
{
    string16 id;
    CLSID2TEXT(item.clsid(), id);
    return !xr_stricmp(item.script_clsid().c_str(), name.c_str()) || !xr_stricmp(_TrimRight(id), name.c_str());
}
} // namespace

void CObjectFactory::register_module_classes()
{
    // Every state of Lua has its factory; what is said of the modules is said for the first.
    static bool s_said = false;
    const bool says = !std::exchange(s_said, true);
    bool in_report = false;
    xr_vector<std::pair<xr_string, xr_string>> owners; // name -> module

    for (const XMS::Module& module : XMS::Modules())
    {
        if (module.disabled)
            continue;
        for (const XMS::ModuleClass& row : module.classes)
        {
            const CObjectItemAbstract* const below = item(TEXT2CLSID(row.below.c_str()));
            const auto first = std::ranges::find(owners, row.name, &std::pair<xr_string, xr_string>::first);
            const bool of_game =
                std::ranges::any_of(m_clsids, [&](const CObjectItemAbstract* own) { return is_name_of(*own, row.name); });

            pcstr why = nullptr;
            if (of_game)
                why = "the game has a class of that name";
            else if (first != owners.end())
                why = "a module earlier in the load order has it";
            else if (!below)
                why = "the game has no such class to put it over";
            else if (!smart_cast<const CObjectItemScript*>(below))
                why = "the class is the engine's alone, none of the game's scripts stands over it";

            if (!why)
            {
                m_over.push_back(xr_new<CObjectItemOver>(*below, row.name.c_str(), row.script.c_str(), module.id.c_str()));
                owners.emplace_back(row.name, module.id);
                continue;
            }
            if (!says)
                continue;
            Msg("! XMS: module [%s] class [%s] over [%s] refused - %s", module.id.c_str(), row.name.c_str(), row.below.c_str(),
                why);
            if (of_game || first != owners.end())
            {
                XMS::AddConflict(XMS::ConflictKind::Name, ("server class " + row.name).c_str(), module.id.c_str(),
                    of_game ? "game" : first->second.c_str());
                in_report = true;
            }
        }
    }
    if (in_report)
        XMS::WriteReport();
}

const CObjectItemAbstract& CObjectFactory::over(const CObjectItemAbstract& below, const pcstr section) const
{
    const pcstr value = pSettings->r_string(section, server_class_key);
    const pcstr name = value ? value : "";
    const auto own = std::ranges::find_if(
        m_over, [name](const CObjectItemAbstract* item) { return !xr_strcmp(item->script_clsid().c_str(), name); });
    if (own != m_over.end() && (*own)->clsid() == below.clsid())
        return **own;

    static xr_vector<shared_str> s_said;
    if (const shared_str told(section); std::ranges::find(s_said, told) == s_said.end())
    {
        s_said.push_back(told);
        Msg("! [%s] server_class: %s [%s], the object is made without it", section,
            own == m_over.end() ? "no module has a class" : "its class is not the one below", name);
    }
    return below;
}
