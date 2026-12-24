#pragma once

#include "IElevatorState.h"
class CPHCharacterBase;
struct SGameMtl;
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
    CPHCharacterBase* m_character;
    Fvector m_start_position; // for depart state
    u32 m_start_time;

public:
    CElevatorState();
    ~CElevatorState() override { TakeLadder(nullptr); }
    void PhTune(float step);
    void SetCharacter(CPHCharacterBase* character);
    void SetElevator(IClimableObject* climable);
    void EvaluateState();
    bool GetControlDir(Fvector& dir);
    void GetJumpDir(const Fvector& accel, Fvector& dir);
    void GetLeaderNormal(Fvector& dir);
    bool Active() { return m_ladder && m_state != clbNone; }
    bool NearDown() { return m_state == clbNearDown; }
    bool NearState() { return m_state == clbNearUp || m_state == clbNearDown; }
    bool ClimbingState() const { return m_state == clbClimbingUp || m_state == clbClimbingDown; }
    void Depart();
    float ClimbDirection();
    void Deactivate();
    bool UpdateMaterial(u16& materil_idx);
    IC Estate State() override { return m_state; }
private:
    friend class IClimableObject;
    void TakeLadder(IClimableObject* ladder);
    void NewState();

    void PhDataUpdate(float step);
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
