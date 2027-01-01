// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "TuningTool.h"

#include "xrEngine/Start/GameConfig.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_ioc_cmd.h"

#include "xrCore/Text/CodePage.h"
#include "xrCore/Tuning.h"
#include "xrXms/xms_catalog.h"
#include "xrCore/os_clipboard.h"

#include <algorithm>

namespace xray::profile
{
namespace
{
struct TuningLook
{
    Fvector2 window;
    u32 sections_shown;
    float slider_reach, drag_share, sections_width;

    void Read(const Tuning::Section& in)
    {
        in(window, "window");
        in(sections_shown, "sections_shown", 1);
        in(slider_reach, "slider_reach");
        in(drag_share, "drag_share");
        in(sections_width, "sections_width", 1.f);
    }
};
const Tuning::Table<TuningLook> g_tuning_look{"engine_tuning_tool"};

xr_string status_of(IConsole_Command& variable)
{
    IConsole_Command::TStatus status{};
    variable.GetStatus(status);
    return status;
}

template <int Count, typename Vector>
bool drag_vector(const Vector& value, xr_string& text)
{
    float parts[Count];
    std::copy_n(&value.x, Count, parts);
    if (!ImGui::DragScalarN("##value", ImGuiDataType_Float, parts, Count, g_tuning_look->drag_share, nullptr, nullptr, "%.4f"))
        return false;
    text.clear();
    string64 part;
    for (int i = 0; i < Count; ++i)
    {
        xr_sprintf(part, i ? ",%f" : "%f", parts[i]);
        text += part;
    }
    return true;
}

// The widget of the variable's kind. True when the player set another value, which is `text`.
bool edit(IConsole_Command& variable, xr_string& text)
{
    string64 number;
    if (const auto* mask = dynamic_cast<CCC_Mask*>(&variable))
    {
        bool on = mask->GetValue();
        if (!ImGui::Checkbox("##value", &on))
            return false;
        text = on ? "on" : "off";
        return true;
    }
    if (const auto* toggle = dynamic_cast<CCC_ToggleMask*>(&variable))
    {
        bool on = toggle->GetValue();
        text.clear(); // the command itself turns it over
        return ImGui::Checkbox("##value", &on);
    }
    if (auto* token = dynamic_cast<CCC_Token*>(&variable))
    {
        bool picked = false;
        const xr_string now = status_of(variable);
        if (ImGui::BeginCombo("##value", now.c_str()))
        {
            for (const xr_token* it = token->GetToken(); it && it->name; ++it)
            {
                if (ImGui::Selectable(it->name, now == it->name) && now != it->name)
                {
                    text = it->name;
                    picked = true;
                }
            }
            ImGui::EndCombo();
        }
        return picked;
    }
    if (const auto* real = dynamic_cast<CCC_Float*>(&variable))
    {
        float value = real->GetValue(), low, high;
        real->GetBounds(low, high);
        const bool set = high - low <= g_tuning_look->slider_reach ?
            ImGui::SliderFloat("##value", &value, low, high, "%.4f", ImGuiSliderFlags_AlwaysClamp) :
            ImGui::DragFloat("##value", &value, std::max(std::abs(value), 1.f) * g_tuning_look->drag_share, low, high, "%.3f", ImGuiSliderFlags_AlwaysClamp);
        if (set)
        {
            xr_sprintf(number, "%.6f", value);
            text = number;
        }
        return set;
    }
    if (const auto* integer = dynamic_cast<CCC_Integer*>(&variable))
    {
        int value = integer->GetValue(), low, high;
        integer->GetBounds(low, high);
        const bool set = double(high) - double(low) <= g_tuning_look->slider_reach ?
            ImGui::SliderInt("##value", &value, low, high, "%d", ImGuiSliderFlags_AlwaysClamp) :
            ImGui::DragInt("##value", &value, 1.f, low, high, "%d", ImGuiSliderFlags_AlwaysClamp);
        if (set)
        {
            xr_sprintf(number, "%d", value);
            text = number;
        }
        return set;
    }
    if (const auto* vector = dynamic_cast<CCC_Vector3*>(&variable))
        return drag_vector<3>(vector->GetValue(), text);
    if (const auto* vector = dynamic_cast<CCC_Vector4*>(&variable))
        return drag_vector<4>(vector->GetValue(), text);

    IConsole_Command::TStatus status{};
    variable.GetStatus(status);
    if (!ImGui::InputText("##value", status, sizeof(status), ImGuiInputTextFlags_EnterReturnsTrue))
        return false;
    text = status;
    return !text.empty();
}
} // namespace

void TuningTool::on_tool_frame()
{
    if (!is_open())
        return;
    ImGui::SetNextWindowSize({g_tuning_look->window.x, g_tuning_look->window.y}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin(tool_name(), &get_open_state(), get_default_window_flags()) && ImGui::BeginTabBar("pages"))
    {
        if (ImGui::BeginTabItem("Console Variables"))
        {
            draw_variables();
            ImGui::EndTabItem();
        }
        // What is changed here is no longer the game that was installed: only for who asked for the debug mode.
        if (g_dar_debug_menu && ImGui::BeginTabItem("Configuration"))
        {
            draw_config();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

TuningTool::Variable* TuningTool::changed(const pcstr name)
{
    const auto it = std::find_if(m_changed_variables.begin(), m_changed_variables.end(),
        [name](const Variable& variable) { return xr_strcmp(variable.name, name) == 0; });
    return it != m_changed_variables.end() ? &*it : nullptr;
}

void TuningTool::execute(IConsole_Command& variable, const pcstr value)
{
    if (!changed(variable.Name()))
        m_changed_variables.push_back({variable.Name(), status_of(variable)});
    const XMS::Protect::OriginScope scope(XMS::Protect::Origin::Player);
    xr_string command = variable.Name();
    if (*value)
        command.append(" ").append(value);
    Console->Execute(command.c_str());
}

void TuningTool::draw_variables()
{
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18.f);
    const bool filtered = m_variable_filter.Draw("Filter");
    ImGui::SameLine();
    const bool toggled = ImGui::Checkbox("Changed Only", &m_only_changed);
    ImGui::SameLine();
    ImGui::BeginDisabled(m_changed_variables.empty());
    if (ImGui::Button("Copy as Commands"))
    {
        xr_string text;
        for (const Variable& variable : m_changed_variables)
        {
            if (IConsole_Command* command = Console->GetCommand(variable.name))
                text.append(variable.name).append(" ").append(status_of(*command)).append("\r\n");
        }
        os_clipboard::copy_to_clipboard(text.c_str());
    }
    ImGui::EndDisabled();

    // A command without a state does something rather than holds something.
    if (filtered || toggled || m_commands != Console->Commands.size())
    {
        m_commands = Console->Commands.size();
        m_variables.clear();
        for (const auto& [name, command] : Console->Commands)
        {
            if (m_variable_filter.PassFilter(name) && (!m_only_changed || changed(name)) && !status_of(*command).empty())
                m_variables.push_back(name);
        }
    }

    if (!ImGui::BeginTable("variables", 3, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
        return;
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.45f);
    ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.55f);
    ImGui::TableSetupColumn("Reset", ImGuiTableColumnFlags_WidthFixed);
    ImGuiListClipper rows;
    rows.Begin(int(m_variables.size()));
    while (rows.Step())
    {
        for (int row = rows.DisplayStart; row < rows.DisplayEnd; ++row)
        {
            ImGui::TableNextRow();
            if (IConsole_Command* variable = Console->GetCommand(m_variables[row]))
                draw_variable(*variable);
        }
    }
    ImGui::EndTable();
}

void TuningTool::draw_variable(IConsole_Command& variable)
{
    ImGui::PushID(variable.Name());
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(variable.Name());
    if (ImGui::IsItemHovered())
    {
        IConsole_Command::TInfo info{};
        variable.Info(info);
        ImGui::SetTooltip("%s", info);
    }

    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-1.f);
    if (xr_string text; edit(variable, text))
        execute(variable, text.c_str());

    ImGui::TableNextColumn();
    if (const Variable* was = changed(variable.Name()); was && status_of(variable) != was->before)
    {
        if (ImGui::SmallButton("Reset"))
            execute(variable, dynamic_cast<CCC_ToggleMask*>(&variable) ? "" : was->before.c_str());
        ImGui::SetItemTooltip("%s", was->before.c_str());
    }
    ImGui::PopID();
}

TuningTool::Line* TuningTool::changed(const shared_str& section, const shared_str& key)
{
    const auto it = std::find_if(m_changed_lines.begin(), m_changed_lines.end(),
        [&](const Line& line) { return line.section == section && line.key == key; });
    return it != m_changed_lines.end() ? &*it : nullptr;
}

void TuningTool::set_line(const shared_str& key, const shared_str& before, const pcstr value)
{
    Line* line = changed(m_section, key);
    if (!line)
        line = &m_changed_lines.emplace_back(m_section, key, before);
    line->now = *value ? value : nullptr;
    TuneGameConfig(m_section.c_str(), key.c_str(), value);
}

xr_string TuningTool::patch() const
{
    xr_string text;
    xr_vector<const Line*> lines;
    for (const Line& line : m_changed_lines)
    {
        if (line.now != line.before)
            lines.push_back(&line);
    }
    std::stable_sort(lines.begin(), lines.end(),
        [](const Line* a, const Line* b) { return xr_strcmp(a->section, b->section) < 0; });
    const Line* above{};
    for (const Line* line : lines)
    {
        if (!above || above->section != line->section)
            text.append(above ? "\r\n[" : "[").append(line->section.c_str()).append("]\r\n");
        above = line;
        text.append(line->key.c_str()).append(" = ").append(line->now ? line->now.c_str() : "").append("\r\n");
    }
    return text;
}

void TuningTool::draw_config()
{
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18.f);
    const bool filtered = m_section_filter.Draw("Sections");
    ImGui::SameLine();
    ImGui::BeginDisabled(m_changed_lines.empty());
    if (ImGui::Button("Copy as Patch"))
        os_clipboard::copy_to_clipboard(patch().c_str());
    ImGui::SetItemTooltip("The changed lines as a module's patch file (.ltxp)");
    ImGui::EndDisabled();
    ImGui::TextDisabled("Enter sets a line. An object that has already read it keeps what it read.");

    if (filtered || !m_sections_listed)
    {
        m_sections_listed = true;
        m_sections.clear();
        for (const CInifile::Sect* section : pSettings->sections())
        {
            if (m_section_filter.PassFilter(section->Name.c_str()))
                m_sections.push_back(section->Name);
            if (m_sections.size() == g_tuning_look->sections_shown)
                break;
        }
    }

    if (ImGui::BeginChild("sections", {ImGui::GetFontSize() * g_tuning_look->sections_width, 0.f}, ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX))
    {
        for (const shared_str& section : m_sections)
        {
            if (ImGui::Selectable(section.c_str(), section == m_section))
                m_section = section;
        }
        if (m_sections.size() == g_tuning_look->sections_shown)
            ImGui::TextDisabled("The first %u", g_tuning_look->sections_shown);
    }
    ImGui::EndChild();
    ImGui::SameLine();
    if (ImGui::BeginChild("lines") && m_section && pSettings->section_exist(m_section))
        draw_section();
    ImGui::EndChild();
}

void TuningTool::draw_section()
{
    ImGui::TextUnformatted(m_section.c_str());
    if (!ImGui::BeginTable("lines", 3, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
        return;
    ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_WidthStretch, 0.4f);
    ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.6f);
    ImGui::TableSetupColumn("Reset", ImGuiTableColumnFlags_WidthFixed);

    const CInifile::Items& lines = pSettings->r_section(m_section).Data;
    ImGuiListClipper rows;
    rows.Begin(int(lines.size()));
    while (rows.Step())
    {
        for (int row = rows.DisplayStart; row < rows.DisplayEnd; ++row)
        {
            const shared_str key = lines[row].first, value = lines[row].second;
            const pcstr text = value ? value.c_str() : "";
            ImGui::PushID(key.c_str());
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(key.c_str());

            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-1.f);
            const xr_string shown = PageToUtf8(text, CodePage::Cyrillic); // as the configs are
            if (char buffer[1024]; shown.size() < sizeof(buffer))
            {
                xr_strcpy(buffer, shown.c_str());
                if (ImGui::InputText("##value", buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue))
                    set_line(key, value, Utf8ToPage(buffer, CodePage::Cyrillic).c_str());
            }
            else
                ImGui::TextUnformatted(shown.c_str());

            ImGui::TableNextColumn();
            if (const Line* line = changed(m_section, key); line && line->now != line->before)
            {
                if (ImGui::SmallButton("Reset"))
                    set_line(key, value, line->before ? line->before.c_str() : "");
                ImGui::SetItemTooltip("%s", line->before ? line->before.c_str() : "");
            }
            ImGui::PopID();
        }
    }
    ImGui::EndTable();
}
} // namespace xray::profile
