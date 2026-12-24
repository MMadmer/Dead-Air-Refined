// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What sections of the configuration say, each read once, by the first who asks. A definition is made of an ini and the
// name of a section and stays where it is for as long as the game runs: whoever is of the section keeps a pointer to it.
// Of the main thread, like the objects themselves.
#pragma once

#include "xrCommon/xr_hash_map.h"

template <typename Def>
class SectionDefs
{
public:
    const Def& operator[](const shared_str& section)
    {
        return m_defs.try_emplace(section, *pSettings, section).first->second;
    }

    // The settings were read again.
    void reread()
    {
        for (auto& [section, def] : m_defs)
        {
            if (pSettings->section_exist(section))
                def = Def(*pSettings, section);
        }
    }

private:
    xr_node_hash_map<shared_str, Def> m_defs;
};

// How every table in use reads its sections again.
inline xr_vector<void (*)()>& section_rereads()
{
    static xr_vector<void (*)()> rereads;
    return rereads;
}

// The definitions the game goes by.
template <typename Def>
SectionDefs<Def>& section_defs()
{
    static SectionDefs<Def>& table = []() -> SectionDefs<Def>& {
        static SectionDefs<Def> defs;
        section_rereads().push_back([] { defs.reread(); });
        return defs;
    }();
    return table;
}

template <typename Def>
const Def& def_of(const shared_str& section)
{
    return section_defs<Def>()[section];
}

// The settings were read again.
inline void reread_section_defs()
{
    // A definition may be the first to ask for one of another kind.
    for (size_t i = 0; i < section_rereads().size(); ++i)
        section_rereads()[i]();
}
