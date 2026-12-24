// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ledger of what holds up the thread it runs on: a model read, a pipeline compiled, an object spawned. Such a piece
// of work is a scope with a kind and a name. A frame in play that takes much longer than the others is told in one line,
// with what the game thread did and waited for in it.
#pragma once

#include "Prof.h"

namespace Hitches
{
enum class Work : u8
{
    Model,
    Motions,
    Texture,
    Sound,
    Particles,
    Pipeline,
    Script,
    Spawn,
    Destroy,
    Save,
    File, // counted only where nothing else says what the file is read for
    Count
};

enum class For : u8
{
    Tasks,
    Loads, // what a loader's thread reads
    Graphics, // the card or the thread that feeds it
    Count
};

// A time on the calling thread. Of nested ones each counts without those within it.
class Span
{
public:
    Span(const Span&) = delete;
    Span& operator=(const Span&) = delete;

protected:
    Span() = default;
    void begin();
    // Its own nanoseconds; `whole` gets those with what lay within.
    s64 end(s64& whole);

    s64 m_start{};

private:
    Span* m_outer{};
    s64 m_inner{};
};

class Scope final : Span
{
public:
    // The name is copied at the end of the scope and must live until then.
    Scope(Work work, pcstr name);
    ~Scope();

private:
    pcstr m_name;
    Work m_work;
    bool m_counts;
    Prof::Zone m_zone;
};

class Wait final : Span
{
public:
    explicit Wait(For what);
    ~Wait();

private:
    For m_what;
    Prof::Zone m_zone;
};

// A frame in play is told when it takes longer than this and twice as long as the frames before it. 0: none is told.
extern int slower_than_ms;

// Around what a frame does, on the thread that makes the frames.
void frame_begins(u32 frame);
// How long that thread has waited in this frame, in nanoseconds.
s64 waited(For what);
// The line about the frame if it was one to tell of, valid until the next.
pcstr frame_ends(bool in_play);

// Into the log: the sums of every kind of work, the longest pieces still held and the last frames told.
void report();
void reset();
} // namespace Hitches
