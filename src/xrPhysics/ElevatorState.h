#pragma once

#include "IElevatorState.h"
#include <optional>
class CPHCharacter;
class IClimableObject;

class CElevatorState : public IElevatorState
{
private:
    Estate m_state;

    IClimableObject* m_ladder{};
    // Among those who have the same ladder.
    CElevatorState** m_place{};
    CElevatorState* m_next{};
    CPHCharacter* m_character;
    Fvector m_start_position{}; // for depart state
    u32 m_start_time{};

    struct Over
    {
        Fvector ahead{};
        float rise{}, way{};
        float height{}; // of the climber, at most
        float time{}; // on the way
    } m_over;
    float m_over_asked{}; // seconds since it was looked for from the end of the ladder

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
    bool ClimbingState() const { return Holds(m_state); }
    bool GettingOver() const { return m_state == clbGettingOver; }
    float Headroom() const override;
    bool LeadsOver() const override;
    void LetGo() override;
    void Depart();
    float ClimbDirection();
    void Deactivate();
    // The character has been put somewhere: a body that rests there never looks how far its ladder is.
    void IsPut();
    bool UpdateMaterial(u16& materil_idx) const;
    IC Estate State() override { return m_state; }
private:
    friend class IClimableObject;
    void TakeLadder(IClimableObject* ladder);
    static bool Holds(Estate state)
    {
        return state == clbClimbingUp || state == clbClimbingDown || state == clbGettingOver;
    }
    bool LooksAlong(const Fvector& dir) const;
    // Over the end of the ladder, `below` under it.
    std::optional<Over> FindWayOver(float below) const;
    bool GetsOver();
    void SwitchState(Estate new_state);
    bool StateSwitchInertion(Estate new_state) const;
    void UpdateStNone();
    void UpdateStNearUp(float step);
    void UpdateStNearDown();
    void UpdateStClimbingUp();
    void UpdateStClimbingDown();
    void UpdateStGettingOver(float step);
    void UpdateClimbingCommon(const Fvector& d_to_ax, float to_ax, float control_a);
    void UpdateDepart();
};
