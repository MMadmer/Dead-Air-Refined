// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The loading of a level as steps that name what they need (docs/dead-air/ENGINE_ARCHITECTURE.md, "Loading a level").
// The main line holds what belongs to the thread of the frame - the scripts, the game's objects, the shaders - one step
// after another in the order of the table; the steps beside it are jobs.
#pragma once

#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"

#include <array>
#include <condition_variable>
#include <functional>
#include <mutex>

namespace xray::load
{
enum class Lane : u8
{
    Main,
    // A job, as soon as what it needs is done. It waits for nobody on the thread of the frame.
    Beside,
    // Something the work of a step of the main line brings about on its way: done when reach() names it.
    Mark,
};

struct Step
{
    // It lives as long as the program.
    pcstr name{};
    // The steps that are done before this one begins, by their names. One of the main line comes after all before it too.
    std::array<pcstr, 5> needs{};
    Lane lane{Lane::Main};
    // A step of the main line may have none: it waits for what it needs.
    std::function<void()> work{};
    // What the loading screen says from the moment the main line comes to the step.
    pcstr title{};
    // The program goes once round its loop after the step: windows and devices are heard.
    bool rest{};
};

class Graph
{
public:
    // The loading screen, on the main line's thread. `draw` comes between the steps and while the main line waits.
    struct Screen
    {
        std::function<void(pcstr title)> title;
        std::function<void()> draw;
    };

    Graph() = default;
    ~Graph() { drop(); }
    Graph(const Graph&) = delete;
    Graph& operator=(const Graph&) = delete;

    // A new table, empty. A `serial` one has no jobs: whenever the main line has to wait it does the steps beside it itself,
    // in the order of the table.
    void begin(Screen screen, bool serial = false);
    void add(Step step);
    // Right after the step called `place`, wherever that one has come to stand by now.
    void add_after(pcstr place, Step step);

    // Answers why the table cannot be run, or nothing: the steps beside the main line begin.
    [[nodiscard]] xr_string start();
    // From start() until the last step is over.
    [[nodiscard]] bool active() const { return m_active; }
    // The main line as far as the next rest. The last step of the line comes after every other step, beside it too.
    void advance();
    // The main line to its end.
    void run();

    // From the work of a step of the main line. A mark that is there already and one no table has are passed over.
    void reach(pcstr mark);
    [[nodiscard]] bool reached(pcstr mark) const;
    // What has not begun is passed over, all but the last step of the main line.
    void give_up();
    // The steps under way are waited for, the others forgotten. From the main line's thread, inside a step too.
    void drop();

    // What the load took: its sums, the longer steps, and the steps that made it as long as it was. Until the next begin().
    [[nodiscard]] xr_vector<xr_string> report() const;

private:
    enum class Stage : u8
    {
        Waiting,
        UnderWay,
        Done,
    };

    struct Entry
    {
        Step step;
        xr_vector<u16> needs;
        Stage stage{Stage::Waiting};
        bool passed{};
        // Of a mark: the step of the main line that reached it.
        u16 by{};
        // When the main line came to it, when its work began and when it was over.
        u64 come{}, from{}, till{};
    };

    static constexpr u16 NONE = u16(-1);

    xr_vector<Entry> m_entries;
    xr_vector<u16> m_line; // the main line
    size_t m_at{}; // the step the main line stands at
    Screen m_screen;
    // Of m_entries' stages and times and of what follows.
    mutable std::mutex m_lock;
    std::condition_variable m_changed;
    u32 m_under_way{}; // beside the main line
    u32 m_table{}; // told apart by whoever comes back from a step that dropped the table
    bool m_given_up{};
    bool m_serial{};
    bool m_active{};
    u64 m_began{};

    [[nodiscard]] u16 named(pcstr name) const;
    [[nodiscard]] xr_vector<u16> follows(u16 index) const;
    [[nodiscard]] xr_string circle() const;
    [[nodiscard]] bool ready(u16 index) const;
    [[nodiscard]] u16 take_next();
    [[nodiscard]] xr_vector<u16> take_ready();
    void send(const xr_vector<u16>& steps);
    void perform(u16 index);
    void await(u16 index);
};
} // namespace xray::load
