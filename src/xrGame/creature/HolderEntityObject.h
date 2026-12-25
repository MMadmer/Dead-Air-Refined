#pragma once

#include "object/PhysicsShellHolder.h"
#include "base/parts/object_kind.h"
#include "object/seats/Seat.h"

class CEntityAlive;
class CSE_Abstract;
struct SHit;
struct SeatDef;

// A thing that stands where it was put and somebody sits on: a chair, a bench, a post to look from. What there is to say
// of its seats its section says.
class CHolderEntityObject final : public WithParts<CPhysicsShellHolder, Parts::Seats>, public SeatHost
{
    using inherited = CPhysicsShellHolder;

public:
    CHolderEntityObject();

    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void Hit(SHit* pHDS) override;

    // SeatHost
    void describe_seat(SeatDef& seat, u16 index) const override;
    void seat_taken(Seat& seat) override;
    void seat_left(Seat& seat, CEntityAlive& who) override;
};
