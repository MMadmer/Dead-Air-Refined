// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/world/ControlIntent.h"
#include "xrEngine/game_object_space.h"
#include "xrCore/xrCore.h"

#include <span>
#include "xrEngine/Feel_Touch.h"

class CEntityAlive;
class CGameObject;
class Seat;

// How somebody sits down or gets up.
enum class SeatManner : u8
{
    Asked, // past the locks and where there is room
    Forced, // a lock and a wall notwithstanding: a script says so, a save is restored, the seat or a life is at its end
};

enum class SeatAnswer : u8
{
    Done,
    Refused, // taken, locked, out of order, or he cannot
    NoRoom, // nowhere to get out
};

// The seat a creature or the player is in. The one way into a seat and out of it, for all of them.
class SeatOccupant
{
    CEntityAlive& m_body;
    Seat* m_seat{};
    ControlIntent m_order;
    bool m_leaves{};

    // Whether he sits on something that sits, in the end, on himself.
    [[nodiscard]] bool carries(const CGameObject& object) const;
    void vacate();
    void hold_on() const;
    void tell(GameObject::ECallbackType callback, const CGameObject& object) const;
    bool find_exit(const Seat& seat, std::span<const Fvector> asked, Fvector& feet) const;
    // Room for him beside the object, no wall between it and `from`: at one of the points in the world named for it, at
    // one of the seat's own, at the last one, or anywhere round it.
    bool find_room(
        const Seat& seat, const Fvector& from, xr_vector<Fvector>& named, const Fvector* last, Fvector& feet) const;

public:
    explicit SeatOccupant(CEntityAlive& body) : m_body(body) {}
    SeatOccupant(const SeatOccupant&) = delete;
    SeatOccupant& operator=(const SeatOccupant&) = delete;

    [[nodiscard]] Seat* seat() const { return m_seat; }
    [[nodiscard]] explicit operator bool() const { return m_seat; }
    // He stands on the ground: in no seat, or in one without a place for his body, as behind a gun on its mount.
    [[nodiscard]] bool on_feet() const;
    // Where he stands to get into a seat: where one who sits in it would get out. False: there is no room.
    bool find_place_by(const Seat& seat, Fvector& feet) const;

    // From another seat of the same object he goes over to this one without getting out.
    SeatAnswer take(Seat& seat, SeatManner manner);
    // `exits`: the points in the world he would get out at, before those the seat names.
    SeatAnswer leave(SeatManner manner, std::span<const Fvector> exits = {});
    // He is no more on the level.
    void drop();

    // He is where the seat is in this frame.
    void follow();
    // What he wants of the seat in this turn.
    void control(const ControlIntent& intent) const;

    // Somebody without a hand on the keys does what he was told, until he is told otherwise or gets up.
    void order(const ControlIntent& intent) { m_order = intent; }
    // The order for this turn: what is pressed in it is pressed once.
    [[nodiscard]] ControlIntent take_order();
};
