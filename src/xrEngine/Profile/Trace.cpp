// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Trace.h"
#include "Timeline.h"

#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/Platform/System.h"

#include <algorithm>
#include <ctime>
#include <memory>

namespace xray::profile
{
namespace
{
void write_trace(const Capture& capture, const pcstr path)
{
    const Prof::Zone zone("trace: written");
    IWriter* file = FS.w_open(path);
    if (!file)
    {
        Msg("! Trace: cannot write %s", path);
        return;
    }
    const xr_string text = trace_text(capture);
    file->w(text.data(), u32(text.size()));
    FS.w_close(file);

    size_t zones = 0;
    for (const Track& track : capture.threads)
        zones += track.bars.size();
    Msg("* Trace: %zu frames, %zu threads, %zu zones, the card's passes of %zu frames: %s", capture.frames.size(),
        capture.threads.size(), zones, capture.card.size(), path);
}
} // namespace

void Tracer::ask(const u32 frames)
{
    if (m_left)
    {
        Msg("! Trace: the one asked for before is not written yet");
        return;
    }
    m_frames = std::clamp(frames, 1u, MaxFrames);
    m_left = m_frames + 1 + History::CardDelay; // the frame that asks has begun already
    Prof::record(true);
}

void Tracer::frame(const History& history)
{
    if (!m_left || --m_left)
        return;
    Prof::record(false);
    const xr_vector<Frame> frames = history.frames();
    const size_t past = std::min<size_t>(m_frames + History::CardDelay, frames.size());
    const std::span<const Frame> asked(frames.data() + frames.size() - past, std::min<size_t>(m_frames, past));
    save(capture(history, asked));
}

void save(Capture&& capture)
{
    if (capture.frames.empty())
        return;
    string64 name;
    const std::tm now = Platform::local_time(time(nullptr));
    std::strftime(name, sizeof(name), "trace_%Y%m%d_%H%M%S.json", &now);
    string_path path;
    FS.update_path(path, "$logs$", name);

    // The text of a hundred frames is megabytes: neither it nor the disk is waited for by a frame.
    TaskScheduler->AddJob(JobPriority::Normal, "trace",
        [capture = std::make_shared<const Capture>(std::move(capture)), path = xr_string(path)] {
        write_trace(*capture, path.c_str());
    });
}
} // namespace xray::profile
