// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a crowd knows of the world beside what every effect does: the ground and the ways over it, places to take, lanes to
// go along, and the bodies of those who are no part of it. The effects ask for whole pages, on many threads; the game
// changes things between two ticks only.
#pragma once

#include "Lanes.h"
#include "Places.h"
#include "Ways.h"

#include "xrEffects/Program/World.h"

#include <memory>

namespace crowd
{
class Service final : public effects::World
{
public:
    struct Body
    {
        Fvector place{}, velocity{};
        float radius = 0.4f;
    };

    explicit Service(const effects::World& around) : m_around(around) {}

    // The ground of the level that comes up.
    void stand_on(std::unique_ptr<const Nav::Floor> floor);
    // The level goes, with all that was in it.
    void leave();
    // Of this tick: they make room for nobody, and all of a crowd make room for them.
    std::vector<Body>& bodies() { return m_bodies; }
    // Somebody asked for them in the last one.
    // Whoever asked for them is told them for a while: a crowd far away goes on every few ticks only.
    void want_bodies() const { m_bodies_wanted.store(120, std::memory_order_relaxed); }
    bool wants_bodies() const { return m_bodies_wanted.load(std::memory_order_relaxed) != 0; }
    Places& places() { return m_places; }
    Lanes& lanes() { return m_lanes; }
    const Ways& ways() const { return m_ways; }

    // Before the effects go on, and after it.
    void begin_tick(float seconds);
    void end_tick();

    // Of the world of the effects.
    void cast(const effects::Question& question) const override { m_around.cast(question); }
    void feel_wind(const effects::Question& question) const override { m_around.feel_wind(question); }
    float exposure(const Fvector& point) const override { return m_around.exposure(point); }
    void feel_stir(const effects::Question& question) const override { m_around.feel_stir(question); }
    void ask_stirred(const effects::Question& question) const override { m_around.ask_stirred(question); }
    void feel_rain(const effects::Question& question) const override { m_around.feel_rain(question); }
    void find_solid(const Fmatrix& place, const std::array<u32, 3>& cells, const std::span<u32> bits) const override { m_around.find_solid(place, cells, bits); }

    void find_node(const effects::Question& question) const override;
    void lead(const effects::Question& question) const override;
    void feel_crowding(const effects::Question& question) const override;
    void go_along(const effects::Question& question) const override;
    void find_lane(const effects::Question& question) const override;
    void take_place(const effects::Question& question) const override;
    void hold_place(const effects::Question& question) const override;
    void leave_place(const effects::Question& question) const override;

private:
    const effects::World& m_around;
    std::unique_ptr<const Nav::Floor> m_floor;
    Ways m_ways;
    Places m_places;
    Lanes m_lanes;
    std::vector<Body> m_bodies;
    mutable std::atomic<u32> m_bodies_wanted{0}; // for so many ticks
};
} // namespace crowd
