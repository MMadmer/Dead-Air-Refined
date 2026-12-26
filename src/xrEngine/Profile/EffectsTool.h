// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The window of the effects: what plays and what it costs, the instances of one of them with their bounds in the world, and
// the numbers its particles have. Time can be slowed down for them, stopped and gone through step by step.
#pragma once

#include "xrEngine/editor_base.h"

#include "xrEffects/Play/Inspect.h"

class EffectStage;

namespace xray::profile
{
class EffectsTool final : public editor::ide_tool
{
public:
    pcstr tool_name() const override { return "Effects"; }
    bool holds_world() const override { return false; }
    void on_tool_frame() override;
    void on_tool_hidden() override;

private:
    void draw_controls(EffectStage& stage);
    void draw_list(const EffectStage& stage);
    void draw_one(const EffectStage& stage);
    void draw_bounds(const std::vector<effects::InstanceView>& instances) const;

    ImGuiTextFilter m_filter;
    std::string m_shown;      // the effect looked at
    effects::Handle m_handle; // and one of its instances
    char m_to_play[256]{};
    float m_pace{1};
    bool m_bounds{true};
};
} // namespace xray::profile
