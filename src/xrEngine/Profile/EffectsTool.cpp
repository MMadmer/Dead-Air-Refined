// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "EffectsTool.h"

#include "xrEngine/EffectStage.h"
#include "xrEngine/IGame_Persistent.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <array>
#include <format>

namespace xray::profile
{
namespace
{
constexpr ImGuiTableFlags TableFlags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable;

struct EffectsLook
{
    Fvector2 window;
    float ahead, fastest, list_share;
    std::array<u32, 4> chosen_colour, resting_colour, other_colour;

    void Read(const Tuning::Section& in)
    {
        in(window, "window");
        in(ahead, "ahead");
        in(fastest, "fastest", EPS);
        in(list_share, "list_share", 0.f, 1.f);
        in(chosen_colour, "chosen_colour", 0, 255);
        in(resting_colour, "resting_colour", 0, 255);
        in(other_colour, "other_colour", 0, 255);
    }
};
const Tuning::Table<EffectsLook> g_effects_look{"engine_effects_tool"};

void columns(const std::initializer_list<pcstr> names)
{
    bool is_first = true;
    ImGui::TableSetupScrollFreeze(0, 1);
    for (const pcstr name : names)
        ImGui::TableSetupColumn(name, std::exchange(is_first, false) ? ImGuiTableColumnFlags_WidthStretch : ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableHeadersRow();
}

void numbers(const std::initializer_list<u32> all)
{
    for (const u32 number : all)
    {
        ImGui::TableNextColumn();
        ImGui::Text("%u", number);
    }
}

void values(const std::array<float, 4>& all, const u32 width)
{
    ImGui::TableNextColumn();
    for (u32 i = 0; i < width; ++i)
    {
        if (i)
            ImGui::SameLine();
        ImGui::Text("%.3f", all[i]);
    }
}
} // namespace

void EffectsTool::on_tool_hidden()
{
    if (g_pGamePersistent)
        g_pGamePersistent->Effects().SetPace(1);
    m_pace = 1;
}

void EffectsTool::on_tool_frame()
{
    if (!is_open() || !g_pGamePersistent)
        return;
    EffectStage& stage = g_pGamePersistent->Effects();
    ImGui::SetNextWindowSize({g_effects_look->window.x, g_effects_look->window.y}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin(tool_name(), &get_open_state(), get_default_window_flags()))
    {
        draw_controls(stage);
        draw_list(stage);
        if (!m_shown.empty())
            draw_one(stage);
    }
    ImGui::End();
    if (!is_open())
        on_tool_hidden();
}

void EffectsTool::draw_controls(EffectStage& stage)
{
    const effects::PlayerCount& count = stage.player().count();
    ImGui::Text("%u effects, %u instances (%u went on, %u rest), %u particles, %u refused", count.effects, count.instances, count.ticked,
        count.asleep, count.particles, count.refused);
    ImGui::Text("%.3f ms to play, %.3f ms to write down for the picture, pressure on the budget %.0f%%", count.milliseconds,
        stage.show().milliseconds(), stage.player().pressure() * 100.f);

    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.f);
    if (ImGui::SliderFloat("Pace", &m_pace, 0.f, g_effects_look->fastest, "%.2f"))
        stage.SetPace(m_pace);
    ImGui::SameLine();
    if (ImGui::Button("Step"))
        stage.Step();
    ImGui::SameLine();
    if (ImGui::Button("Read the files again"))
        stage.Reread();
    ImGui::SameLine();
    ImGui::Checkbox("Bounds", &m_bounds);

    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 20.f);
    const bool entered = ImGui::InputText("##effect", m_to_play, std::size(m_to_play), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if ((ImGui::Button("Play ahead of the camera") || entered) && *m_to_play)
    {
        const Fvector at = Fvector().mad(Device.vCameraPosition, Device.vCameraDirection, g_effects_look->ahead);
        m_handle = stage.player().play(m_to_play, {.place = {.position = at}});
        m_shown = m_handle ? m_to_play : "";
    }
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 20.f);
    m_filter.Draw("Filter");
}

void EffectsTool::draw_list(const EffectStage& stage)
{
    const ImVec2 size(0.f, m_shown.empty() ? 0.f : ImGui::GetContentRegionAvail().y * g_effects_look->list_share);
    if (!ImGui::BeginTable("playing", 7, TableFlags, size))
        return;
    columns({"Effect", "Instances", "In sight", "At rest", "Particles", "On the card", "ms"});
    for (const effects::Standing& one : effects::Inspector(stage.player()).standings())
    {
        const std::string name(one.name);
        if (!m_filter.PassFilter(name.c_str()))
            continue;
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (ImGui::Selectable(name.c_str(), name == m_shown, ImGuiSelectableFlags_SpanAllColumns))
        {
            m_shown = name == m_shown ? std::string() : name;
            m_handle = {};
        }
        numbers({one.instances, one.visible, one.asleep, one.particles, one.on_card});
        ImGui::TableNextColumn();
        ImGui::Text("%.4f", one.milliseconds);
    }
    ImGui::EndTable();
}

void EffectsTool::draw_one(const EffectStage& stage)
{
    const effects::Inspector inspector(stage.player());
    const std::vector<effects::InstanceView> instances = inspector.instances(m_shown);
    if (m_bounds)
        draw_bounds(instances);
    if (instances.empty())
    {
        ImGui::Text("%s does not play.", m_shown.c_str());
        return;
    }
    auto shown = std::ranges::find(instances, m_handle, &effects::InstanceView::handle);
    if (shown == instances.end())
        shown = instances.begin();
    m_handle = shown->handle;

    if (ImGui::BeginCombo("Instance", std::format("{} at {:.1f} m", m_handle.index, shown->distance).c_str()))
    {
        for (const effects::InstanceView& one : instances)
            if (ImGui::Selectable(std::format("{} at {:.1f} m{}{}", one.handle.index, one.distance, one.is_visible ? "" : ", out of sight",
                                      one.asleep ? ", at rest" : "").c_str(), one.handle == m_handle))
                m_handle = one.handle;
        ImGui::EndCombo();
    }
    for (u32 number = 0; number < shown->emitters.size(); ++number)
    {
        const effects::EmitterView& emitter = shown->emitters[number];
        const std::string title = std::format("{}: {} of {} at most, {} born{}###{}", emitter.name, emitter.living, emitter.most, emitter.born,
            emitter.on_card ? ", on the video card" : "", number);
        if (!ImGui::CollapsingHeader(title.c_str()) || emitter.on_card)
            continue;
        // A crowd, by how often its pages go on.
        if (std::ranges::any_of(emitter.levels, [](const u32 count) { return count != 0; }))
        {
            std::string text = "Levels:";
            for (const u32 count : emitter.levels)
                text += std::format(" {}", count);
            ImGui::TextUnformatted(text.c_str());
        }
        const auto attributes = inspector.attributes(m_handle, number);
        const float height = ImGui::GetTextLineHeightWithSpacing() * float(attributes.size() + 2);
        if (attributes.empty() || !ImGui::BeginTable("attributes", 4, TableFlags, {0.f, height}))
            continue;
        columns({"Attribute", "Least", "Mean", "Greatest"});
        for (const effects::AttributeView& one : attributes)
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(one.name.data(), one.name.data() + one.name.size());
            values(one.least, one.type.width);
            values(one.mean, one.type.width);
            values(one.greatest, one.type.width);
        }
        ImGui::EndTable();
    }
}

void EffectsTool::draw_bounds(const std::vector<effects::InstanceView>& instances) const
{
    ImDrawList* const draw = ImGui::GetBackgroundDrawList();
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    for (const effects::InstanceView& one : instances)
    {
        std::array<ImVec2, 8> corners;
        u32 ahead = 0;
        for (u32 i = 0; i < corners.size(); ++i)
        {
            const Fvector at{i & 1 ? one.bounds.greatest.x : one.bounds.least.x, i & 2 ? one.bounds.greatest.y : one.bounds.least.y,
                i & 4 ? one.bounds.greatest.z : one.bounds.least.z};
            Fvector4 place;
            Device.mFullTransform.transform(place, at);
            if (place.w <= VIEWPORT_NEAR)
                continue;
            ahead |= 1u << i;
            corners[i] = {(place.x / place.w * 0.5f + 0.5f) * screen.x, (0.5f - place.y / place.w * 0.5f) * screen.y};
        }
        const EffectsLook& look = *g_effects_look;
        const auto& [r, g, b, a] = one.handle == m_handle ? look.chosen_colour : one.asleep ? look.resting_colour : look.other_colour;
        const ImU32 colour = IM_COL32(r, g, b, a);
        for (u32 i = 0; i < corners.size(); ++i)
            for (const u32 axis : {1u, 2u, 4u})
                if (const u32 other = i | axis; other != i && (ahead >> i & 1) && (ahead >> other & 1))
                    draw->AddLine(corners[i], corners[other], colour);
    }
}
} // namespace xray::profile
