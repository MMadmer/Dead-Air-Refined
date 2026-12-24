#pragma once

#include "IElevatorState.h"
class CPHCharacter;
class IClimableObject;

class CElevatorState : public IElevatorState
{
private:
    Estate m_state;

    struct SEnertionState
    {
        float dist;
        u32 time;
    };

    static SEnertionState m_etable[::clbNoState][::clbNoState];

    IClimableObject* m_ladder{};
    // Among those who have the same ladder.
    CElevatorState** m_place{};
    CElevatorState* m_next{};
    CPHCharacter* m_character;
    Fvector m_start_position{}; // for depart state
    u32 m_start_time{};

public:
    CElevatorState();
    ~CElevatorState() override { TakeLadder(nullptr); }
    void PhTune(float step);
    void SetCharacter(CPHCharacter* character);
    void SetElevator(IClimableObject* climable);
    bool GetControlDir(Fvector& dir);
    void GetJumpDir(const Fvector& accel, Fvector& dir);
    void GetLeaderNormal(Fvector& dir) const;
    bool Active() const { return m_ladder && m_state != clbNone; }
    bool NearState() const { return m_state == clbNearUp || m_state == clbNearDown; }
    bool ClimbingState() const { return m_state == clbClimbingUp || m_state == clbClimbingDown; }
    void Depart();
    float ClimbDirection();
    void Deactivate();
    bool UpdateMaterial(u16& materil_idx) const;
    IC Estate State() override { return m_state; }
private:
    friend class IClimableObject;
    void TakeLadder(IClimableObject* ladder);
    bool LooksAlong(const Fvector& dir) const;
    void SwitchState(Estate new_state);
    bool StateSwitchInertion(Estate new_state);
    void UpdateStNone();
    void UpdateStNearUp();
    void UpdateStNearDown();
    void UpdateStClimbingUp();
    void UpdateStClimbingDown();
    void UpdateClimbingCommon(const Fvector& d_to_ax, float to_ax, const Fvector& control_accel, float ca);
    void UpdateDepart();
};
