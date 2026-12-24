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
    // `path` is where it is kept between two runs, `folder` that of the sounds that are read before the game names them;
    // without the one nothing is kept, without the other nothing is read ahead.
    void open(pcstr path, pcstr folder);
    // `file` is the whole path of a sound; false when there is no such sound or it cannot be played.
    bool describe(pcstr file, SoundHeader& header, std::optional<SoundFindings>* findings = nullptr);
    // What has been found in a sound that is described already.
    void learn(pcstr file, const SoundFindings& findings);
    // The next few of the sounds nobody has named yet are read, and what is new is written, both in the background; `now`
    // in seconds. What was learnt last waits a little for more.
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

        [[nodiscard]] bool same_file(const Entry& other) const
        {
            return name == other.name && checksum == other.checksum && size == other.size && time == other.time;
        }
    };

    static constexpr u32 MAGIC = 0x43534247; // GBSC
    static constexpr u32 VERSION = 3;
    static constexpr double QUIET = 10., LONGEST_WAIT = 60.; // seconds
    static constexpr u32 READ_AT_ONCE = 32;

    xr_flat_hash_map<u64, Entry> m_entries;
    mutable Lock m_lock;
    xr_string m_path;
    u32 m_unsaved{}, m_seen_unsaved{};
    double m_new_since{}, m_save_at{};
    SoundJob m_saving;

    // Of the job that reads ahead, and of update() while there is none.
    xr_string m_folder;
    xr_vector<pcstr> m_files;
    size_t m_next_file{};
    u32 m_files_added{};
    SoundJob m_reading;

    // Whether there is an entry of the very file; `entry`, told by its name, checksum, size and time, becomes that one.
    [[nodiscard]] bool known(Entry& entry) const;
    // Opens the file and keeps what its header says.
    bool read(pcstr path, Entry& entry);
    void read_ahead();
    void save_in_time(double now);
    void save();
};
