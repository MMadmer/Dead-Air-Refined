// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundFindings.h"
#include "SoundJob.h"

#include "xrCommon/xr_hash_map.h"
#include "xrCommon/xr_string.h"
#include "xrCore/Threading/Lock.hpp"

#include <cmath>
#include <optional>

// What there is to know of a sound without its samples.
struct SoundHeader
{
    u32 rate{}, channels{}, frames{};
    // What the game keeps in the comment of the file; the defaults when it holds nothing of the kind.
    float min_distance{ 1.f }, max_distance{ 300.f }, base_volume{ 1.f }, max_ai_distance{ 300.f };
    u32 game_type{};
    u32 stated{};
    // What the recording said of itself before a description was written over it. Not a number: nothing.
    float recorded_min{ NAN }, recorded_max{ NAN }, recorded_volume{ NAN };
};

// The headers of every sound the game has met and what was found in those that have played, kept between its runs: a
// sound is opened when it plays, not when it is named, and looked at once. An entry is good for the very file it was
// read of - its checksum, size and time.
class SoundCatalog final : Noncopyable
{
public:
    // Without a path nothing is kept on the disk.
    void open(pcstr path);
    // `file` is the whole path of a sound; false when there is no such sound or it cannot be played.
    bool describe(pcstr file, SoundHeader& header, std::optional<SoundFindings>* findings = nullptr);
    // What has been found in a sound that is described already.
    void learn(pcstr file, const SoundFindings& findings);
    // Writes what is new, in the background; `now` in seconds. What was learnt last waits a little for more.
    void update(double now);
    void close();

    [[nodiscard]] size_t size() const { return m_entries.size(); }

private:
    struct Entry
    {
        u64 name{};
        u32 checksum{}, size{}, time{};
        SoundHeader header;
        SoundFindings findings;
        u32 examined{}; // whether there are any
    };

    static constexpr u32 MAGIC = 0x43534247; // GBSC
    static constexpr u32 VERSION = 3;
    static constexpr double QUIET = 10.;

    xr_flat_hash_map<u64, Entry> m_entries;
    mutable Lock m_lock;
    xr_string m_path;
    u32 m_unsaved{}, m_seen_unsaved{};
    double m_save_at{};
    SoundJob m_saving;

    void save();
};
