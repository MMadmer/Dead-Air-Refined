// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The tuning window: the console's variables with their ranges, and the sections of the game's configuration. What is
// changed takes effect at once wherever it is read each time it is used, and can be taken away as text.
#pragma once

#include "xrEngine/editor_base.h"

class IConsole_Command;

namespace xray::profile
{
class TuningTool final : public editor::ide_tool
{
public:
    pcstr tool_name() const override { return "Tuning"; }
    bool holds_world() const override { return false; }
    void on_tool_frame() override;

private:
    struct Variable
    {
        pcstr name;
        xr_string before;
    };

    struct Line
    {
        shared_str section, key, before, now;
    };

    void draw_variables();
    void draw_variable(IConsole_Command& variable);
    void execute(IConsole_Command& variable, pcstr value);
    [[nodiscard]] Variable* changed(pcstr name);

    void draw_config();
    void draw_section();
    void set_line(const shared_str& key, const shared_str& before, pcstr value);
    [[nodiscard]] Line* changed(const shared_str& section, const shared_str& key);
    [[nodiscard]] xr_string patch() const;

    ImGuiTextFilter m_variable_filter;
    bool m_only_changed{};
    size_t m_commands{}; // how many the console had when the list was made
    xr_vector<pcstr> m_variables;
    xr_vector<Variable> m_changed_variables;

    ImGuiTextFilter m_section_filter;
    bool m_sections_listed{};
    xr_vector<shared_str> m_sections;
    shared_str m_section;
    xr_vector<Line> m_changed_lines;
};
} // namespace xray::profile
