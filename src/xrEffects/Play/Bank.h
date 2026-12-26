// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Every effect there is, by its name. "fire\torch" is the file fire/torch.effect, or the effect `torch` of fire.effect;
// what has no file of its own is written anew from the old definitions. An effect is made when it is asked for the first
// time, in the background, and kept.
#pragma once

#include "xrEffects/Classic/Definitions.h"
#include "xrEffects/Compile/Library.h"
#include "xrEffects/Effect/Effect.h"

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace effects
{
enum class Making : u8
{
    Asked,
    Ready,
    Absent, // there is none of this name, or it is broken
};

class Bank : private Noncopyable
{
    struct Entry
    {
        std::string name;
        bool local = false; // its particles move with it: the old definitions do not say, who plays them does
        std::atomic<bool> begun = false;
        std::atomic<Making> state = Making::Asked;
        std::shared_ptr<const Effect> effect;
    };

    Shelf m_shelf;
    classic::Definitions m_old;
    std::shared_mutex m_old_lock;
    std::unordered_map<std::string, std::string> m_written; // the texts of those that somebody else wrote
    std::function<void(const std::string&)> m_say;
    std::mutex m_lock;
    std::unordered_map<std::string, std::unique_ptr<Entry>> m_entries;
    std::atomic<u32> m_jobs = 0;
    std::atomic<u32> m_made = 0;
    std::atomic<u64> m_microseconds = 0;

    Entry& entry(std::string_view name, bool local);
    void make(Entry& entry);
    std::shared_ptr<Effect> effect_of(const Entry& entry);
    void tell(const std::vector<Problem>& problems) const;

public:
    // `reader` gives the files of the folder of effects; `say` hears a line for all that is wrong, on any thread.
    Bank(Reader reader, classic::Definitions old, std::function<void(const std::string&)> say);
    ~Bank();

    // Any thread. The first time it is asked for, the making begins.
    Making prepare(std::string_view name, bool local = false);
    // Null when it is absent; waits for one that is being made.
    std::shared_ptr<const Effect> find(std::string_view name, bool local = false);

    // An effect of a text made by who asks for it, `effect any { ... }`; what is known by the name already stays as it is.
    void write(std::string name, std::string text);

    // How long an old definition plays, none above zero when it goes on until it is stopped; nothing for an effect of a file.
    std::optional<float> limit(std::string_view name);
    // Whether it goes on until it is stopped.
    bool is_endless(std::string_view name);
    // Of the old groups.
    void leave_out(std::vector<std::string> names);

    // What was made is made anew out of the files as they are now. The pairs of the old and the new, for who plays them;
    // one that is broken now is not among them. On the thread that finds them.
    std::vector<std::pair<std::shared_ptr<const Effect>, std::shared_ptr<const Effect>>> reread();

    std::vector<std::string> old_names() const { return m_old.names(); }
    std::vector<std::pair<std::string, std::string>> old_materials() const { return m_old.materials(); }
    u32 made() const { return m_made; }
    float milliseconds() const { return float(m_microseconds) * 0.001f; }
};
} // namespace effects
