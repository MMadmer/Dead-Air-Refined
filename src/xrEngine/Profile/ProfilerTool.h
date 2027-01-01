// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The profiler's window: the times of the last frames, and for one of them what every thread and the card did in it.
#pragma once

#include "Timeline.h"

#include "xrEngine/editor_base.h"

namespace xray::profile
{
class ProfilerTool final : public editor::ide_tool
{
public:
    ProfilerTool();
    ~ProfilerTool() override;

    pcstr tool_name() const override { return "Profiler"; }
    bool holds_world() const override { return false; }
    void on_tool_frame() override;
    void on_tool_hidden() override;

private:
    struct View
    {
        double from, span; // ms, from the start of the frame shown
    };

    void record(bool on);
    void follow();
    // Stops the recording and shows a frame.
    void open(u32 number);
    void show(u32 number);

    void draw_menu();
    void draw_frames();
    void draw_threads();
    void draw_sums();

    bool m_recording{};
    bool m_stopped{};

    bool m_wait_for_slow{};
    float m_slow_ms;
    u32 m_slow{};       // the slow frame met
    u32 m_until_open{}; // frames until the card's passes of it are known
    u32 m_seen{};       // the newest frame looked at

    xr_vector<Frame> m_frames;
    Frame m_shown{};
    Capture m_capture;
    xr_vector<Sum> m_sums;
    View m_view{};
    ImGuiTextFilter m_filter;
};
} // namespace xray::profile
