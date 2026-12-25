// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/creature_part.h"
#include "creature/ai/monsters/control_com_defs.h"

// The creature hides from its enemy: from afar it cannot be seen at all, nearer it wears the look of who is hidden, and
// close by it is itself, as it is with no enemy.
class Veil final : public CreaturePart
{
public:
    // The numbers are the ones scripts know.
    enum class State : int
    {
        Unset = -1,
        Unseen = 0,
        Veiled = 1,
        Seen = 2,
    };

private:
    enum class Order : u8
    {
        None,
        Hide,
        Show,
    };

    shared_str m_own_look;
    shared_str m_veiled_look;
    shared_str m_particles;

    float m_seen_radius{}; // m
    float m_veiled_radius{};
    u32 m_shortest_state{}; // ms

    State m_state{State::Unset};
    State m_forced{State::Unset};
    u32 m_changed_at{};

    Order m_order{Order::None};
    bool m_worn{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reload() override;
    void reinit() override;

    void begin_frame() override;
    void update() override;
    void on_death() override;

    bool may_start(ControlCom::EControlType move) override;
    bool seen() const override { return state() == State::Seen; }
    bool drawn() const override { return m_state != State::Unseen; }

    State state() const { return m_forced != State::Unset ? m_forced : m_state; }
    void set(State state);
    // Holds the state whatever the enemy does; Unset lets it go.
    void force(State state);

    // A script hides the look of it or shows it, and only a script changes that from then on.
    void order_to_hide();
    void order_to_show();
    // It is gone from sight at once, look and all.
    void vanish(bool gone);

private:
    void hide();
    void show();
    void put_on();
    void take_off();
    void changed(float moment);
};
