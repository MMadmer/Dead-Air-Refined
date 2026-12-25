// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Who flies: a body in the air, its way there, where it sits and what it does besides going straight. It is told what to do
// and does it until it is told something else; one that sits rises first. Nothing of it is saved.
#pragma once

#include "flight_route.h"
#include "level_air.h"

#include "xrNav/FlightFigures.h"

#include <variant>
#include "xrNav/AirSpace.h"
#include "xrNav/FlightBody.h"
#include "xrEngine/Feel_Touch.h"

class CGameObject;

class SoundEvent;

class CFlight
{
public:
    struct Goal
    {
        Fvector place{};
        float end_speed{};
        float pace{}; // 0: as fast as it flies
    };

    struct Round
    {
        Fvector centre{};
        float radius{};
        bool clockwise{};
        float pace{};
    };

    Nav::FlightBody body;
    std::optional<Fvector> look; // under a rotor: what the body is turned to

    ~CFlight() { end(); }

    // It is where its body was placed, in the air or on something it stands on.
    void begin(const Nav::AirBody& size, bool flies);
    void end();

    // It keeps its course and slows down as far as it can; what sits stays where it is.
    void rest() { take(std::monostate()); }
    void go_to(const Goal& goal) { take(goal); }
    void circle(const Round& round) { take(round); }
    // It stays about a place: in it, or round it when it cannot stop.
    void hold(const Fvector& place);
    // It comes down to `seat` from the place in the air before it.
    void land_at(const Fvector& seat, const Fvector& air);
    // To one of the level's perches there; false: none is free.
    bool perch(const Fvector& about, float within);
    void attack(const Nav::Stoop::Plan& plan, const Nav::Stoop::Prey& prey);
    // Where the prey is now.
    void follow(const Nav::Stoop::Prey& prey) { m_prey = prey; }
    // Out of the line from a threat, then on with what it did.
    void dodge(const Fvector& threat);

    // Once a turn of its owner: its way is looked at, the others learn where it is.
    void turn(const CGameObject& object);
    // A frame. While the picture is drawn it may come from any thread, for one flyer from one at a time.
    void move(float time);

    Nav::FlightBody::Pose pose() const;
    bool in_air() const { return m_place == Place::Air; }
    bool sits() const { return m_place == Place::Seat; }
    // No way through the air leads to where it goes.
    bool leads_nowhere() const { return m_route.leads_nowhere(); }
    // It does what it was told last, not an attack that is over.
    bool attacks() const { return std::holds_alternative<Nav::Stoop>(m_task); }
    // Once: it has come to its prey.
    bool take_strike();

    // What its motions and its sounds go by.
    float speed() const { return body.now().speed; }
    float climb() const { return body.now().velocity().y; }
    float effort() const;
    // Its wings are still: it takes next to no effort.
    bool glides() const { return m_glides; }

private:
    struct Landing
    {
        Fvector seat;
        Fvector air;
    };
    using Task = std::variant<std::monostate, Goal, Round, Nav::Stoop, Landing>;

    enum class Place : u8
    {
        Air,
        Settles,
        Seat,
        Rises,
    };

    Nav::AirBody m_size{};
    CFlightRoute m_route;
    Task m_task;
    Place m_place{Place::Air};

    // between the seat and the air
    std::optional<Nav::Touch> m_touch;
    Fvector m_air{}; // where it rises to from its seat
    Fvector m_hpb{};
    Fvector m_hpb_there{};
    u32 m_perch{LevelAir::NoPerch};

    Nav::Stoop::Prey m_prey{};
    Fvector m_aside{};
    float m_dodges{}; // s
    bool m_glides{};

    void take(const Task& task);
    void leave_perch();
    void begin_touch(const Fvector& to, bool down);
    void touch(float time);
    std::optional<Fvector> goal() const;
    Nav::FlightOrder order(const Nav::FlightState& self);
    Nav::FlightOrder towards(const Nav::FlightState& self, const Goal& goal);
};

// The numbers a sound of flight goes by: `speed` and `climb` in metres a second, `load`, the effort, from 0 to 1.
class FlightNumbers
{
    u32 m_speed{u32(-1)}, m_climb{u32(-1)}, m_load{u32(-1)}; // SoundEvent::NONE

public:
    FlightNumbers() = default;
    explicit FlightNumbers(const SoundEvent& sound);
    void tell(SoundEvent& sound, const CFlight& flight) const;
};
