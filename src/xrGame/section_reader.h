// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xrCore.h"

#include <optional>
#include "xrEngine/Feel_Touch.h"

// Reads a section by its lower-case name, the one the configuration knows it by.
class SectionReader
{
public:
    SectionReader(const CInifile& ini, const shared_str& section) : m_ini(ini)
    {
        if (section.size())
        {
            xr_strcpy(m_section, section.c_str());
            xr_strlwr(m_section);
        }
    }

    pcstr section() const { return m_section; }
    bool has(pcstr key) const { return m_ini.line_exist(m_section, key); }

    template <typename T>
    void operator()(T& value, pcstr key) const
    {
        m_ini.read_if_exists(value, m_section, key);
    }

    template <typename T>
    void operator()(std::optional<T>& value, pcstr key) const
    {
        if (has(key))
            value = m_ini.read<T>(m_section, key);
    }

    // Of an absent key as of an empty one: empty.
    pcstr text(pcstr key) const
    {
        const pcstr value = m_ini.read_if_exists<pcstr>(m_section, key, "");
        return value ? value : "";
    }

    void operator()(shared_str& value, pcstr key) const
    {
        if (has(key))
            value = text(key);
    }

    // Red, green and blue; the fourth stays as it was.
    void operator()(Fcolor& value, pcstr key) const
    {
        if (has(key))
            scan(text(key), value.r, ',', value.g, ',', value.b);
    }

    // Turns the angles of `orientation`, in degrees, into the place of a thing.
    void operator()(Fmatrix& value, pcstr position, pcstr orientation) const
    {
        const Fvector angles = m_ini.r_fvector3(m_section, orientation).mul(PI / 180.f);
        value.setHPB(angles.x, angles.y, angles.z);
        value.translate_over(m_ini.r_fvector3(m_section, position));
    }

private:
    const CInifile& m_ini;
    string256 m_section{};
};
