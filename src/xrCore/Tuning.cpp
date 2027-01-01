// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Tuning.h"

namespace Tuning
{
struct Report
{
    xr_string troubles;
    xr_map<xr_string, xr_set<xr_string>> asked; // the keys by their sections

    void Say(const pcstr what, const pcstr section, const pcstr key)
    {
        string1024 line;
        xr_sprintf(line, "\n[%s] %s %s", section, key, what);
        troubles += line;
    }
};

struct Tables
{
    // (A function's, for the tables of other files are made before or after this one's globals.)
    static TableBase*& First()
    {
        static TableBase* first{};
        return first;
    }

    static void Link(TableBase& table)
    {
        table.m_next = First();
        First() = &table;
    }

    static void Each(const auto& action)
    {
        for (TableBase* table = First(); table; table = table->m_next)
            action(*table, table->m_section);
    }

    static void Read(const CInifile& settings, Report& report)
    {
        Each([&](TableBase& table, const pcstr section) { table.Read(Section(settings, report, section)); });
    }
};

TableBase::TableBase(const pcstr section) : m_section(section) { Tables::Link(*this); }

bool Section::Has(const pcstr key) const
{
    m_report.asked[m_name.c_str()].insert(key);
    if (m_settings.line_exist(m_name.c_str(), key))
        return true;
    m_report.Say("is not there", m_name.c_str(), key);
    return false;
}

void Section::Mistaken(const pcstr key) const { m_report.Say("is not what it may be", m_name.c_str(), key); }

void Section::Parts(const pcstr line, xr_vector<xr_string>& parts)
{
    string512 part;
    for (int i = 0, count = _GetItemCount(line); i < count; ++i)
        if (_GetItem(line, i, part)[0])
            parts.emplace_back(part);
}

void Section::each(const std::function<void(pcstr name, pcstr value)>& line) const
{
    if (!exists())
        return m_report.Say("is not there", m_name.c_str(), "");
    for (const auto& [key, value] : m_settings.r_section(m_name).Data)
        if (key.size() && Has(key.c_str()))
            line(key.c_str(), value.size() ? value.c_str() : "");
}

void Section::each_beside(const pcstr beginning, const std::function<void(const Section&)>& section) const
{
    for (const CInifile::Sect* one : m_settings.sections())
        if (0 == strncmp(one->Name.c_str(), beginning, xr_strlen(beginning)))
            section(beside(one->Name.c_str()));
}

void Compose(CInifile& settings)
{
    FS_FileSet files;
    FS.file_list(files, "$game_config$", FS_ListFiles, "engine" DELIMITER "*.ltx");
    string_path folder;
    FS.update_path(folder, "$game_config$", "");
    for (const FS_File& file : files)
    {
        if (IReader* text = FS.r_open("$game_config$", file.name.c_str()))
        {
            settings.xms_load_overlay(text, file.name.c_str(), folder);
            FS.r_close(text);
        }
    }
}

xr_string ReadAll(const CInifile& settings)
{
    Report report;
    Tables::Read(settings, report);
    return std::move(report.troubles);
}

xr_string Read(const CInifile& settings, const pcstr section, const std::function<void(const Section&)>& read)
{
    Report report;
    read(Section(settings, report, section));
    return std::move(report.troubles);
}

xr_set<xr_string> Sections(const CInifile& settings)
{
    Report report;
    Tables::Read(settings, report);
    xr_set<xr_string> names;
    for (const auto& [section, keys] : report.asked)
        names.insert(section);
    return names;
}

xr_string Unread(const CInifile& settings)
{
    Report report;
    Tables::Read(settings, report);
    report.troubles.clear();
    for (const auto& [section, keys] : report.asked)
        if (settings.section_exist(section.c_str()))
            for (const auto& [key, value] : settings.r_section(section.c_str()).Data)
                if (key.size() && !keys.contains(key.c_str()))
                    report.Say("is read by nobody", section.c_str(), key.c_str());
    return std::move(report.troubles);
}

void ForgetAll()
{
    Tables::Each([](TableBase& table, pcstr) { table.Forget(); });
}
} // namespace Tuning
