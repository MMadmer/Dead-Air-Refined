// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/object_item_abstract.h"

// A server class of a module's script over a class the game's own scripts have registered: [classes] of mod.ltx. `clsid` is that
// of the class below it, `script_clsid` the name a section calls it by. The script is loaded for the first object. Whatever is
// wrong with it, its objects are those of the class below, and the log says why, once.
class CObjectItemOver final : public CObjectItemAbstract
{
    enum class Is : u8
    {
        New,
        Untried, // found, and not compared with the class below yet
        Good,
        Unfit,
    };

    const CObjectItemAbstract& m_below;
    xr_string m_script; // <script>.<class>
    xr_string m_module;
    mutable luabind::object m_creator;
    mutable Is m_is{Is::New};
    mutable bool m_said{};

    void say(pcstr section, pcstr why) const;
    static int say_for_lua(lua_State* state);
    bool find() const;
    ObjectFactory::ServerObjectBaseClass* make(pcstr section) const;

public:
    CObjectItemOver(const CObjectItemAbstract& below, pcstr name, pcstr script, pcstr module);

    ObjectFactory::ClientObjectBaseClass* client_object() const override { return m_below.client_object(); }
    ObjectFactory::ServerObjectBaseClass* server_object(LPCSTR section) const override;
};
