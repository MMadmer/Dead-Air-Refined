#pragma once

#include "IPHCapture.h"
#include "PHUpdateObject.h"
#include "Solver/SolverBody.h"
#include "Solver/SolverJoint.h"

class CBoneInstance;
class CPHCharacter;
class CPHElement;
class IPhysicsShellHolder;
struct NearestToPointCallback;

// A character drags a thing: pulls it to its hand and then holds it there by a joint until that is torn.
class CPHCapture : public CPHUpdateObject, public IPHCapture
{
public:
    CPHCapture(CPHCharacter* a_character, IPhysicsShellHolder* a_taget_object, NearestToPointCallback* cb /*=0*/);
    CPHCapture(CPHCharacter* a_character, IPhysicsShellHolder* a_taget_object, u16 a_taget_elemrnt);
    ~CPHCapture() override;

    bool Failed() override { return e_state == cstFree; }
    void Release() override;
    void RemoveConnection(IPhysicsShellHolder* O) override;

private:
    CPHCharacter* m_character;
    CPHElement* m_taget_element{};
    IPhysicsShellHolder* m_taget_object;
    Solver::BodyId m_hand{Solver::BodyId::none}; // goes with the bone and has no form
    Solver::JointId m_joint{Solver::JointId::none};
    Fvector m_reach{}; // of the hand from where the character stands, as it follows the bone
    float m_strain{}; // N, what the hand has held of late
    float m_pull_force{};
    float m_capture_force{};
    float m_capture_distance{};
    float m_pull_distance{};
    u32 m_capture_time{};
    u32 m_time_start{};
    CBoneInstance* m_capture_bone{}; // none: the player's own hands
    bool b_disabled{};

    enum
    {
        cstPulling,
        cstCaptured,
        cstReleased,
        cstFree,
        cstFailed
    } e_state{cstFree};

    void PullingUpdate();
    void CapturedUpdate();
    void ReleasedUpdate();
    void Init();

    void Deactivate();
    // Of the hand from where the character stands.
    Fvector HandReach() const;
    // The hand in the world.
    Fvector HandPosition() const;
    void Hold(const Fvector& at, const Fvector& way);
    bool InCharacter() const;

    void PhDataUpdate(float step) override;
    void PhTune(float step) override;
    void NetRelcase(CPhysicsShell* s) override;
};
