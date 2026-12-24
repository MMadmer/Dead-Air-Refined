// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace xray::profile
{
class History;
struct Capture;

// Records the next frames and writes them down: what `dar_trace` does.
class Tracer
{
public:
    static constexpr u32 MaxFrames = 120;

    void ask(u32 frames);
    // At the start of every frame, after the history knows of it.
    void frame(const History& history);

private:
    u32 m_frames{}, m_left{};
};

// Writes a capture among the logs and says where. False when the file cannot be written.
bool save(const Capture& capture);
} // namespace xray::profile
