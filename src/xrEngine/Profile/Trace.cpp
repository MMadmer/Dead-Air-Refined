// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Trace.h"
#include "Timeline.h"

#include <algorithm>
#include <ctime>

namespace xray::profile
{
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

bool save(const Capture& capture)
{
    if (capture.frames.empty())
        return false;
    string64 name;
    const time_t now = time(nullptr);
    std::strftime(name, sizeof(name), "trace_%Y%m%d_%H%M%S.json", std::localtime(&now));
    string_path path;
    FS.update_path(path, "$logs$", name);

    IWriter* file = FS.w_open(path);
    if (!file)
    {
        Msg("! Trace: cannot write %s", path);
        return false;
    }
    const xr_string text = trace_text(capture);
    file->w(text.data(), u32(text.size()));
    FS.w_close(file);

    size_t zones = 0;
    for (const Track& track : capture.threads)
        zones += track.bars.size();
    Msg("* Trace: %zu frames, %zu threads, %zu zones, the card's passes of %zu frames: %s", capture.frames.size(),
        capture.threads.size(), zones, capture.card.size(), path);
    return true;
}
} // namespace xray::profile
