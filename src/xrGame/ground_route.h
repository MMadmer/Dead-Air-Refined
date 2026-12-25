// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The way of a creature over the ground: the nodes of the level it goes over and the line it walks by. It is asked for on
// the game thread, found beside the picture - a long one a slice in each frame - and taken when the frame's work has ended;
// until then the creature walks by the one it has.
#pragma once

#include "detail_path_builder.h"

#include "xrNav/Space.h"

#include <optional>
#include "detail_path_manager_space.h"
#include "xrEngine/Feel_Touch.h"

class CMovementManager;

class CGroundRoute final : public Nav::Agent
{
public:
    struct Question
    {
        u32 from{u32(-1)};
        u32 to{u32(-1)};
        bool goes_on{}; // the line goes on past its end
        std::optional<Fvector> end; // inside the last node; without it, where the creature's line was to end before
    };

    CGroundRoute(CMovementManager& movement, const Nav::Patience& patience);

    // Another way. `at_once`: it is found and taken here and now, unless it is a long one, which is found as any other.
    void seek(const Question& question, bool at_once);
    // The line past the link the creature has gone over, on the nodes it has.
    void go_on(bool at_once);

    // The goal is out of reach or the ground is another one.
    void drop();
    void drop_line();
    void forget_unreachable();

    // For who finds the way (CMovementManager::find_way), on its thread.
    const Question& question() const { return m_question; }
    // Goes on with the search for the nodes and draws the line over them. More: this frame's part of the work is done.
    Nav::Outcome search();
    const DetailPathManager::SDetailPathShape& line() { return m_builder.shape(); }
    bool line_goes_on() { return m_builder.wish().m_state_patrol_path; }
    // What was found is worse than what the creature has.
    void keep_old() { m_kept = true; }

private:
    CMovementManager& m_movement;
    Question m_question;
    bool m_whole{}; // else the line alone is asked for

    const std::unique_ptr<Nav::Search> m_search;
    bool m_searching{}; // it is not done
    u32 m_visits{}; // the search may still see in this frame

    // what is found
    xr_vector<u32> m_nodes;
    CDetailPathBuilder m_builder;
    u32 m_line_end{}; // the node the line leads to: the last one, or where a link begins
    bool m_found{}; // by the last search
    bool m_drawn{};
    bool m_kept{};
    u32 m_goal_changes{}; // of the creature's goal, when the way was asked for

    // The ends of the last search that found nothing.
    u32 m_unreachable_from{u32(-1)};
    u32 m_unreachable_to{u32(-1)};

    void start(bool at_once);
    // The creature's drive finds it: the ground says where its way ends and nothing more.
    bool own_way() const;
    Nav::Outcome find(bool begins);
    Nav::Outcome find_nodes();
    void draw(std::span<const u32> nodes, u32 begin);

    Nav::Outcome solve(bool begins) override;
    void answer(Nav::Outcome outcome) override;
};
