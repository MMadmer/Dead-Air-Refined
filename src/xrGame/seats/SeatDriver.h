// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "drive_route.h"
#include "seats/DriveCourse.h"
#include "xrEngine/Feel_Touch.h"

class CGameObject;

class CCustomMonster;
class CPatrolPath;
class CPhysicsShellHolder;
class Seat;
struct ControlIntent;
struct SeatDrive;

// Somebody without a hand on the keys who drives: where he was told to go, and what his hands and feet do for it in a
// frame. Nothing of it is saved: who told him tells him again.
class SeatDriver
{
public:
    enum class State : u8
    {
        Rests, // he was told nothing
        Drives,
        IsThere, // and holds the brake
        NoWay, // it cannot be driven there; he goes on when it can
        CannotDrive, // he sits in no driver's seat, or what he sits in does not go
    };

    explicit SeatDriver(CCustomMonster& body) : m_body(body) {}
    SeatDriver(const SeatDriver&) = delete;
    SeatDriver& operator=(const SeatDriver&) = delete;

    // The last word holds. No faster than so many metres a second.
    void go_to(const Fvector& place, const std::optional<Fvector>& ahead_there, float fastest);
    // To the first point of a patrol path, wherever a script moves it; the second one is what he looks at there. False: the
    // level has no such path.
    bool go_to_point(pcstr path, float fastest);
    // By the points of a patrol path from the nearest one on; false: the level has no such path.
    bool go_along(pcstr path, float fastest);
    // In the tracks of another one, so many metres behind him.
    void go_after(const CGameObject& leader, float gap, float fastest);
    void stop();

    [[nodiscard]] State state() const { return m_state; }
    // The point of the patrol path he was at last; DriveCourse::NoPlace: none yet.
    [[nodiscard]] u32 point() const { return m_errand == Errand::Path ? m_course.passed() : DriveCourse::NoPlace; }

    void drive(const Seat& seat, ControlIntent& intent);

private:
    enum class Errand : u8
    {
        None,
        Place,
        Point,
        Path,
        Follow,
    };

    CCustomMonster& m_body;
    xr_unique_ptr<CDriveRoute> m_route; // of what he drives
    const CGameObject* m_driven{};
    DriveCourse m_course;
    float m_fastest{};
    u32 m_missed{}; // places he found no way to, one after another
    Errand m_errand{Errand::None};
    State m_state{State::Rests};

    const CPatrolPath* m_path{};
    u32 m_last{}, m_before_last{}; // points of the path in the course

    u16 m_leader{u16(-1)};
    float m_gap{};
    Fvector m_track{}; // the last place of his tracks in the course

    void begin(Errand errand, const Fvector& place, u32 id, float fastest);
    // Where the point is now is in the course.
    void look_at_point();
    // The places of the path that come next are in the course.
    void look_along_path();
    // The tracks of the leader are; nullptr: he is gone, and they end where he was.
    CPhysicsShellHolder* look_after_leader();
    // The place he goes to is behind him, or he passes it over for having no way there. The last one is where he stays.
    void turn_to_next();
    void pass_over();
    [[nodiscard]] float pace_after(CPhysicsShellHolder& leader, const SeatDrive& drive) const;
};
