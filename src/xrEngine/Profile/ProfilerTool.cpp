// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "ProfilerTool.h"
#include "Trace.h"

#include "xrCommon/xr_fnv.h"
#include "xrCore/Cpu.h"
#include "xrCore/Tuning.h"

#include <algorithm>

namespace xray::profile
{
namespace
{
struct ProfilerLook
{
    Fvector2 window;
    u32 frames_shown, frames_saved, refreshed_every;
    float slow;
    float frames_height, highest, lowest_bar;
    float long_from, late_from;
    std::array<float, 2> lines;
    std::array<u32, 4> good_colour, late_colour, long_colour, line_colour, frame_colour;
    float names;

    void Read(const Tuning::Section& in)
    {
        in(window, "window");
        in(frames_shown, "frames_shown", 1);
        in(frames_saved, "frames_saved", 1);
        in(refreshed_every, "refreshed_every", 1);
        in(slow, "slow");
        in(frames_height, "frames_height", 1.f);
        in(highest, "highest", EPS);
        in(lowest_bar, "lowest_bar", 0.f, 1.f);
        in(long_from, "long_from");
        in(late_from, "late_from");
        in(lines, "lines");
        in(good_colour, "good_colour", 0, 255);
        in(late_colour, "late_colour", 0, 255);
        in(long_colour, "long_colour", 0, 255);
        in(line_colour, "line_colour", 0, 255);
        in(frame_colour, "frame_colour", 0, 255);
        in(names, "names", 1.f);
    }
};
const Tuning::Table<ProfilerLook> g_profiler_look{"engine_profiler"};

ImU32 drawn_in(const std::array<u32, 4>& colour) { return IM_COL32(colour[0], colour[1], colour[2], colour[3]); }

double ms_of(const u64 ticks) { return double(ticks) * 1000.0 / double(CPU::qpc_freq); }
double ms_between(const u64 from, const u64 to) { return double(s64(to - from)) * 1000.0 / double(CPU::qpc_freq); }

ImU32 colour_of(const pcstr name)
{
    const u32 hash = xr_fnv32(name);
    return ImColor::HSV(float(hash % 360) / 360.f, 0.45f, 0.55f + float((hash >> 16) % 16) / 80.f);
}

// The bars of one thread or of the card, drawn row under row. A bar thinner than a pixel is drawn once a pixel.
class Rows
{
public:
    Rows(ImDrawList* draw, const ImVec2 origin, const float width, const float row, const double from, const double span)
        : m_draw(draw), m_origin(origin), m_width(width), m_row(row), m_from(from), m_scale(double(width) / span)
    {
    }

    // True for the bar under the mouse.
    bool bar(const pcstr name, const double from, const double to, const u32 depth)
    {
        const float x0 = std::clamp(float((from - m_from) * m_scale), 0.f, m_width);
        const float x1 = std::clamp(float((to - m_from) * m_scale), 0.f, m_width);
        if (to < m_from || x0 >= m_width || depth >= std::size(m_drawn))
            return false;
        const float end = std::max(x1, x0 + 1.f);
        if (end <= m_drawn[depth])
            return false;
        m_drawn[depth] = end;

        const float y = m_origin.y + float(depth) * m_row;
        const ImVec2 low(m_origin.x + x0, y), high(m_origin.x + end, y + m_row - 1.f);
        m_draw->AddRectFilled(low, high, colour_of(name));
        if (end - x0 > m_row * 1.5f)
        {
            const ImVec4 clip(low.x, low.y, high.x - 2.f, high.y);
            m_draw->AddText(nullptr, 0.f, {low.x + 3.f, low.y}, IM_COL32_WHITE, name, nullptr, 0.f, &clip);
        }
        return ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(low, high);
    }

private:
    ImDrawList* m_draw;
    ImVec2 m_origin;
    float m_width, m_row;
    double m_from, m_scale;
    float m_drawn[64]{};
};
} // namespace

ProfilerTool::ProfilerTool() : m_slow_ms(g_profiler_look->slow) {}

ProfilerTool::~ProfilerTool() { record(false); }

void ProfilerTool::on_tool_hidden() { record(false); }

void ProfilerTool::record(const bool on)
{
    if (m_recording == on)
        return;
    m_recording = on;
    Prof::record(on);
}

void ProfilerTool::on_tool_frame()
{
    record(is_open() && !m_stopped);
    if (!is_open())
        return;
    if (m_recording)
        follow();

    ImGui::SetNextWindowSize({g_profiler_look->window.x, g_profiler_look->window.y}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin(tool_name(), &get_open_state(), get_default_window_flags()))
    {
        draw_menu();
        draw_frames();
        if (ImGui::BeginTabBar("views"))
        {
            if (ImGui::BeginTabItem("Threads"))
            {
                draw_threads();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Totals"))
            {
                draw_sums();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}

void ProfilerTool::follow()
{
    m_frames = Engine.History.frames();
    if (const size_t shown = g_profiler_look->frames_shown; m_frames.size() > shown)
        m_frames.erase(m_frames.begin(), m_frames.end() - shown);
    if (m_frames.empty())
        return;

    if (m_until_open && !--m_until_open)
    {
        open(m_slow);
        return;
    }
    const Frame& last = m_frames.back();
    if (m_wait_for_slow && !m_until_open && last.number != m_seen && ms_between(last.from, last.to) > m_slow_ms)
    {
        m_slow = last.number;
        m_until_open = History::CardDelay;
    }
    m_seen = last.number;

    if (last.number % g_profiler_look->refreshed_every == 0 && m_frames.size() > History::CardDelay)
        show(m_frames[m_frames.size() - 1 - History::CardDelay].number);
}

void ProfilerTool::open(const u32 number)
{
    m_stopped = true;
    m_wait_for_slow = false;
    m_until_open = 0;
    record(false);
    show(number);
}

void ProfilerTool::show(const u32 number)
{
    const auto frame = std::find_if(m_frames.rbegin(), m_frames.rend(), [number](const Frame& it) { return it.number == number; });
    if (frame == m_frames.rend())
        return;
    // Its neighbours are at hand in the view.
    const size_t index = size_t(m_frames.rend() - frame) - 1;
    const size_t first = index ? index - 1 : 0, end = std::min(index + 2, m_frames.size());
    m_shown = *frame;
    m_capture = capture(Engine.History, {m_frames.data() + first, end - first});
    m_sums = sums(m_capture.threads, m_shown.from, m_shown.to);
    m_view = {0.0, std::max(ms_between(m_shown.from, m_shown.to), 0.1)};
}

void ProfilerTool::draw_menu()
{
    if (!ImGui::BeginMenuBar())
        return;
    if (ImGui::MenuItem(m_stopped ? "Record" : "Stop"))
    {
        if (m_stopped)
            m_stopped = false;
        else if (!m_frames.empty())
            open(m_frames.back().number);
    }
    if (ImGui::MenuItem("Whole Frame", nullptr, false, m_shown.to != 0))
        m_view = {0.0, std::max(ms_between(m_shown.from, m_shown.to), 0.1)};
    if (ImGui::MenuItem("Save Trace", nullptr, false, m_stopped && !m_frames.empty()))
    {
        const auto shown = std::find_if(m_frames.begin(), m_frames.end(), [this](const Frame& it) { return it.from == m_shown.from; });
        const size_t index = shown != m_frames.end() ? size_t(shown - m_frames.begin()) : m_frames.size() - 1;
        const size_t saved = g_profiler_look->frames_saved;
        const size_t first = index > saved / 2 ? index - saved / 2 : 0;
        save(capture(Engine.History, {m_frames.data() + first, std::min(saved, m_frames.size() - first)}));
    }
    ImGui::SetItemTooltip("Writes the frames around this one among the logs, for chrome://tracing or Perfetto");
    ImGui::Separator();
    ImGui::Checkbox("Stop at a Frame Above", &m_wait_for_slow);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.f);
    ImGui::DragFloat("##slow", &m_slow_ms, 0.5f, 1.f, 1000.f, "%.1f ms", ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndMenuBar();
}

void ProfilerTool::draw_frames()
{
    const ProfilerLook& look = *g_profiler_look;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = std::max(ImGui::GetContentRegionAvail().x, 1.f);
    ImGui::InvisibleButton("frames", {width, look.frames_height});
    const bool hovered = ImGui::IsItemHovered(), clicked = ImGui::IsItemClicked();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(origin, {origin.x + width, origin.y + look.frames_height}, ImGui::GetColorU32(ImGuiCol_FrameBg));

    const float bar = width / float(look.frames_shown), mouse = ImGui::GetMousePos().x;
    const float start = origin.x + width - bar * float(m_frames.size());
    for (size_t i = 0; i < m_frames.size(); ++i)
    {
        const Frame& frame = m_frames[i];
        const float ms = float(ms_between(frame.from, frame.to));
        const float height = std::clamp(ms / look.highest, look.lowest_bar, 1.f) * look.frames_height;
        const float x = start + bar * float(i);
        const bool shown = frame.from == m_shown.from, under = hovered && mouse >= x && mouse < x + bar;
        const ImU32 colour = shown || under ? IM_COL32(255, 255, 255, 255) :
            drawn_in(ms > look.long_from ? look.long_colour : ms > look.late_from ? look.late_colour : look.good_colour);
        draw->AddRectFilled({x, origin.y + look.frames_height - height}, {x + std::max(bar - 0.5f, 1.f), origin.y + look.frames_height}, colour);
        if (!under)
            continue;
        ImGui::SetTooltip("Frame %u: %.2f ms", frame.number, ms);
        if (clicked)
            open(frame.number);
    }
    for (const float ms : look.lines)
    {
        const float y = origin.y + look.frames_height * (1.f - ms / look.highest);
        draw->AddLine({origin.x, y}, {origin.x + width, y}, drawn_in(look.line_colour));
    }

    if (m_shown.to)
        ImGui::Text("Frame %u: %.2f ms", m_shown.number, ms_between(m_shown.from, m_shown.to));
    else
        ImGui::TextUnformatted("No frame yet");
}

void ProfilerTool::draw_threads()
{
    if (m_capture.threads.empty())
    {
        ImGui::TextWrapped("Nothing is known of what the threads did in this frame: it is older than what is kept, or nothing was "
            "recorded then.");
        return;
    }
    if (!ImGui::BeginChild("threads", {}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollWithMouse))
    {
        ImGui::EndChild();
        return;
    }

    const float row = ImGui::GetTextLineHeight() + 2.f;
    const float names = ImGui::GetFontSize() * g_profiler_look->names;
    const float width = std::max(ImGui::GetContentRegionAvail().x - names, 64.f);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float left = origin.x + names;
    ImDrawList* draw = ImGui::GetWindowDrawList();

    // The wheel brings nearer what is under the mouse.
    const ImGuiIO& io = ImGui::GetIO();
    if (io.MouseWheel != 0.f && ImGui::IsWindowHovered())
    {
        const double at = std::clamp(double(io.MousePos.x - left) / double(width), 0.0, 1.0);
        const double span = std::clamp(m_view.span * std::pow(0.8, double(io.MouseWheel)), 0.002, 5000.0);
        m_view.from += (m_view.span - span) * at;
        m_view.span = span;
    }

    const auto at = [this](const u64 ticks) { return ms_between(m_shown.from, ticks); };
    float y = origin.y;
    struct Under
    {
        pcstr name;
        double from, to;
    } under{};
    const auto lane = [&](const pcstr name, const u32 depth, const auto& fill) {
        const float height = row * float(std::max(depth, 1u)) + 4.f;
        if (ImGui::IsRectVisible({origin.x, y}, {left + width, y + height}))
        {
            const ImVec4 clip(origin.x, y, left - 4.f, y + height);
            draw->AddText(nullptr, 0.f, {origin.x, y}, ImGui::GetColorU32(ImGuiCol_Text), name, nullptr, 0.f, &clip);
            Rows rows(draw, {left, y}, width, row, m_view.from, m_view.span);
            fill(rows);
        }
        y += height;
        draw->AddLine({origin.x, y - 2.f}, {left + width, y - 2.f}, ImGui::GetColorU32(ImGuiCol_Separator));
    };

    u32 card_depth = 0;
    for (const Capture::Drawn& drawn : m_capture.card)
    {
        for (const Pass& pass : drawn.passes)
            card_depth = std::max(card_depth, pass.depth + 1);
    }
    if (card_depth)
    {
        lane("The card", card_depth, [&](Rows& rows) {
            for (const Capture::Drawn& drawn : m_capture.card)
            {
                const double start = at(drawn.from);
                for (const Pass& pass : drawn.passes)
                {
                    if (rows.bar(pass.name, start + pass.from, start + pass.to, pass.depth))
                        under = {pass.name, start + pass.from, start + pass.to};
                }
            }
        });
    }
    for (const Track& track : m_capture.threads)
    {
        lane(track.thread.empty() ? "A thread" : track.thread.c_str(), track.depth, [&](Rows& rows) {
            for (const Bar& bar : track.bars)
            {
                if (rows.bar(bar.name, at(bar.from), at(bar.to), bar.depth))
                    under = {bar.name, at(bar.from), at(bar.to)};
            }
        });
    }

    for (const Frame& frame : m_capture.frames)
    {
        const double x = (at(frame.from) - m_view.from) / m_view.span;
        if (x >= 0.0 && x <= 1.0)
            draw->AddLine({left + float(x) * width, origin.y}, {left + float(x) * width, y}, drawn_in(g_profiler_look->frame_colour));
    }

    // A drag moves the view. The button lies over the whole of it: a drag of the bare window would move that.
    ImGui::InvisibleButton("view", {names + width, std::max(y - origin.y, ImGui::GetContentRegionAvail().y)});
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.f))
    {
        m_view.from -= double(io.MouseDelta.x) * m_view.span / double(width);
        ImGui::SetScrollY(ImGui::GetScrollY() - io.MouseDelta.y);
    }

    if (under.name)
    {
        ImGui::SetTooltip("%s\n%.3f ms, from %.3f ms on", under.name, under.to - under.from, under.from);
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            const double span = std::max(under.to - under.from, 0.002);
            m_view = {under.from - span * 0.05, span * 1.1};
        }
    }
    ImGui::EndChild();
}

void ProfilerTool::draw_sums()
{
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 20.f);
    m_filter.Draw("Filter");
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_Sortable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
        ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable;
    if (!ImGui::BeginTable("sums", 5, flags))
        return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
    constexpr ImGuiTableColumnFlags number = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_PreferSortDescending;
    ImGui::TableSetupColumn("Times", number);
    ImGui::TableSetupColumn("Whole, ms", number);
    ImGui::TableSetupColumn("Own, ms", number | ImGuiTableColumnFlags_DefaultSort);
    ImGui::TableSetupColumn("Longest, ms", number);
    ImGui::TableHeadersRow();

    if (const ImGuiTableSortSpecs* order = ImGui::TableGetSortSpecs(); order && order->SpecsCount)
    {
        const ImGuiTableColumnSortSpecs& by = order->Specs[0];
        const auto less = [&by](const Sum& a, const Sum& b) {
            switch (by.ColumnIndex)
            {
            case 0: return xr_strcmp(a.name, b.name) < 0;
            case 1: return a.count < b.count;
            case 2: return a.whole < b.whole;
            case 3: return a.own < b.own;
            default: return a.longest < b.longest;
            }
        };
        std::stable_sort(m_sums.begin(), m_sums.end(), [&](const Sum& a, const Sum& b) {
            return by.SortDirection == ImGuiSortDirection_Descending ? less(b, a) : less(a, b);
        });
    }
    for (const Sum& sum : m_sums)
    {
        if (!m_filter.PassFilter(sum.name))
            continue;
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(sum.name);
        ImGui::TableNextColumn();
        ImGui::Text("%u", sum.count);
        for (const u64 ticks : {sum.whole, sum.own, sum.longest})
        {
            ImGui::TableNextColumn();
            ImGui::Text("%.3f", ms_of(ticks));
        }
    }
    ImGui::EndTable();
}
} // namespace xray::profile
