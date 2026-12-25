// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "object/parts/object_parts.h"
#include "object/Interaction.h"
#include "alife/save_components.h"
#include "object/seats/SeatDef.h"
#include "Include/xrRender/animation_motion.h"
#include "xrEngine/xr_level_controller.h"

#include <span>
#include "object/limb_holds.h"
#include "object/seats/ControlPace.h"

namespace SaveBytes { class Reader; }
namespace SaveBytes { class Writer; }

class CCameraBase;
class CEntityAlive;
class CGameObject;
class IKinematicsAnimated;
class IGameObject;
class SeatHost;
struct ControlIntent;
struct SeatDrive;
struct SeatGun;
class TurretGun;

namespace Parts
{
class Chassis;
class Seats;
}

// One place of an object somebody sits in: where he is, what he sees and what his controls reach. Who may sit in it is
// anybody alive; it does not know which kind he is of.
class Seat
{
    friend class SeatOccupant;

    SeatDef m_def;
    Parts::Seats& m_seats;
    TurretGun* m_turret{};
    CEntityAlive* m_occupant{};
    xr_unique_ptr<CCameraBase> m_views[SeatDef::Views];
    u16 m_index;
    u16 m_bone, m_camera_bone;
    u16 m_anchor_bones[LimbHolds::Limbs];
    PacedControls m_controls;
    float m_controlled_at{};
    u8 m_view{};
    u8 m_pose{};

public:
    Seat(Parts::Seats& seats, u16 index, SeatDef&& def);
    ~Seat();

    [[nodiscard]] const SeatDef& def() const { return m_def; }
    [[nodiscard]] SeatDef& def() { return m_def; }
    [[nodiscard]] u16 index() const { return m_index; }
    [[nodiscard]] Parts::Seats& seats() const { return m_seats; }
    [[nodiscard]] CGameObject& object() const;
    [[nodiscard]] SeatHost& host() const;
    [[nodiscard]] CEntityAlive* occupant() const { return m_occupant; }

    // The weapon of its gunner, one of the object's (seats/Turrets.h); null: he has none, or the object itself is it.
    [[nodiscard]] TurretGun* turret() const { return m_turret; }
    [[nodiscard]] bool fires_object() const { return m_def.role == SeatRole::Gunner && !m_turret; }
    void arm(TurretGun& turret) { m_turret = &turret; }

    // The controls are turned to a side: below zero to the left.
    void steer(float side);
    // How a body with this model sits now; an invalid one: its model has no such motion.
    [[nodiscard]] MotionID pose(IKinematicsAnimated& model) const;

    // Where the body in the seat is now; false: the seat has no place and he stays where he stands.
    bool place(Fmatrix& there) const;
    // Where his feet, and his hands unless they are taken, are kept.
    [[nodiscard]] LimbHolds holds(bool hands) const;
    // The point the views are made around.
    [[nodiscard]] Fvector eyes() const;

    // The view that is up, and whether it is his own one.
    [[nodiscard]] CCameraBase& camera() const { return *m_views[m_view]; }
    [[nodiscard]] bool through_own_eyes() const { return m_view == SeatDef::First; }
    void show(u8 view);
    void show_next();
    // The view looks ahead again.
    void look_ahead();
    // The view turns the way whoever looks from it wants.
    void turn(const ControlIntent& intent);
    // The view of this frame, once the object is where it is in it.
    void look(float fov);

    // The hands of another one come to the controls.
    void release_controls();
    // What the one who sits wants of the seat in this turn.
    void control(const ControlIntent& intent);
    // Whether a key does this here instead of what it does on foot: an action of EKeyContext::Vehicle.
    [[nodiscard]] bool answers(EGameActions action) const;
};

// What the player looks at an object with when he wants to get in or out.
struct SeatLook
{
    Fvector eyes;
    Fvector direction;
    Fvector middle; // of his body
};

// What an object does for those who sit on it. An object whose class has nothing to say is served as it is written here;
// a class that has - a car with its engine and doors, a turret with its gun - is the host of its own seats. For scripts it
// is "holder".
class SeatHost
{
    Parts::Seats& m_seats;

protected:
    [[nodiscard]] Parts::Seats& seats() const { return m_seats; }
    // The first one in a seat of the role.
    [[nodiscard]] CEntityAlive* occupant(SeatRole role) const;

private:
    // What the one in the seat drives, or null.
    [[nodiscard]] Parts::Chassis* driven_from(const Seat& seat) const;
    // The weapon a script speaks to, or null.
    [[nodiscard]] TurretGun* commanded() const;

public:
    explicit SeatHost(Parts::Seats& seats);
    virtual ~SeatHost() = default;

    // What the class and the model say of a seat, before the section does.
    virtual void describe_seat(SeatDef& /*seat*/, u16 /*index*/) const {}
    // The object is a weapon and its first gunner fires it, the class doing for him what a turret does for the others.
    [[nodiscard]] virtual bool is_weapon() const { return false; }
    // It moves by what whoever sits in the driver's seat wants: it has a chassis (vehicles/Chassis.h) with an engine.
    [[nodiscard]] virtual bool drives() const;
    // What a driver who is no player goes by; false: it does not go by roads, or not now.
    [[nodiscard]] virtual bool drive_of(SeatDrive& drive) const;
    // There is something left to sit on.
    [[nodiscard]] virtual bool holds_together() const;
    // So far from his eyes the player gets hold of the object from the outside, in metres.
    [[nodiscard]] virtual float reach() const { return Interaction::arm_reach; }
    // The player's hand on the object, from the outside: whether the way to a seat is open.
    virtual bool opens(const SeatLook& /*look*/) { return true; }
    // The same from the inside; the point he gets out at, if the object has one for him.
    virtual bool lets_out(const Seat& /*seat*/, const SeatLook& /*look*/, xr_vector<Fvector>& /*exits*/) { return true; }
    // The hand of anybody else, from either side: the way to the seat opens. False: it is not open yet.
    virtual bool opens_way(const Seat& /*seat*/) { return true; }
    // Where one stands to get in and out, after the places the section names.
    virtual void places_by(const Seat& /*seat*/, xr_vector<Fvector>& /*places*/) {}

    // Here a driver gets hold of the chassis, leaves it and drives it, and a gunner his weapon: a class that says more says
    // this too.
    virtual void seat_taken(Seat& seat);
    // The seat is empty already.
    virtual void seat_left(Seat& seat, CEntityAlive& who);
    virtual void operate(Seat& seat, const ControlIntent& intent);
    // Before the first view is made in a frame, for one that does not turn with the look alone.
    virtual void lead_view(Seat& /*seat*/, CCameraBase& /*view*/) {}
    // The weapon of the seat; false: there is none.
    virtual bool gun(const Seat& seat, SeatGun& gun) const;
    // Its mount lets it be turned to a point.
    [[nodiscard]] virtual bool gun_reaches(const Seat& seat, const Fvector& point) const;
    [[nodiscard]] virtual Fvector velocity_at(const Fvector& point) const;

    // The object goes to another level with the player who sits on it, and the base save names it as his.
    [[nodiscard]] virtual bool goes_with_player() const { return false; }

    // For scripts.
    [[nodiscard]] bool engaged() const;
    void lock_enter(bool locked);
    void lock_exit(bool locked);
    // To the first weapon of the object, by the numbers of TurretGun::Order.
    virtual void Action(u16 id, u32 flags);
    virtual void SetParam(int id, Fvector2 value);
    virtual void SetParam(int id, Fvector value);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

namespace Parts
{
// The places of an object somebody can sit in. `seats` lists the sections that describe them; an object without the list
// has one, described by its own section.
class Seats final : public ObjectPart, public SaveComponents::State
{
    // Somebody who sits here, a save says or he did when he left the level, until he is on it.
    struct Awaited
    {
        u16 seat;
        u16 who;
    };

    xr_unique_ptr<SeatHost> m_plain_host;
    SeatHost* m_host{};
    xr_vector<xr_unique_ptr<Seat>> m_seats;
    xr_vector<Awaited> m_awaited;

    void sit_down(IGameObject* who);
    void arm_gunners(std::span<const shared_str> sections);
    template <typename Suits>
    Seat* first_of(const Suits& suits) const;

public:
    static constexpr pcstr part_name = "seats";

    explicit Seats(CGameObject& object);
    ~Seats() override;

    // The class of the object is its host.
    void serve(SeatHost& host) { m_host = &host; }
    [[nodiscard]] SeatHost& host() const { return *m_host; }
    [[nodiscard]] CGameObject& owner() const { return object(); }

    [[nodiscard]] std::span<const xr_unique_ptr<Seat>> all() const { return m_seats; }
    // nullptr past the last one.
    [[nodiscard]] Seat* seat(u16 index) const { return index < m_seats.size() ? m_seats[index].get() : nullptr; }
    [[nodiscard]] bool taken() const;
    // An empty one, the driver's before the others; nullptr: all are taken.
    [[nodiscard]] Seat* first_free() const;
    // Where a save that calls the object his puts him: the seat it says is his, else an empty one that is nobody's in it.
    [[nodiscard]] Seat* place_for(u16 who) const;
    // The empty seat the look is nearest to; nullptr: all are taken.
    [[nodiscard]] Seat* nearest_free(const SeatLook& look) const;
    // The empty one after the seat, round the object.
    [[nodiscard]] Seat* next_free(const Seat& seat) const;

    // Everybody gets out, wherever that is.
    void clear();
    // Who sat there has left the level, and the seat is his when he is back beside it.
    void await(const Seat& seat, u16 who);

    void load(pcstr section) override;
    void spawned() override;
    void leaving() override;
    void think(u32 dt) override;

    void save_state(SaveComponents::Writer& record) const override;
    void load_state(SaveComponents::Reader& record, u16 version) override;
};
} // namespace Parts
