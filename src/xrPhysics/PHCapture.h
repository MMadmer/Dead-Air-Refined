#pragma once

#include "IPHCapture.h"
#include "PHUpdateObject.h"
#include "Solver/SolverBody.h"
#include "Solver/SolverJoint.h"

class CBoneInstance;
class CPHCharacter;
class CPHCharacterBase;
class CPHElement;
class IPhysicsShellHolder;
struct NearestToPointCallback;
struct SPHContact;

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
    CPHCharacterBase* m_character;
    CPHElement* m_taget_element{};
    IPhysicsShellHolder* m_taget_object;
    Solver::BodyId m_hand{Solver::BodyId::none}; // goes with the bone and has no form
    Solver::JointId m_joint{Solver::JointId::none};
    float m_pull_force{};
    float m_capture_force{};
    float m_capture_distance{};
    float m_pull_distance{};
    u32 m_capture_time{};
    u32 m_time_start{};
    CBoneInstance* m_capture_bone{};
    bool b_collide{};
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
    void ReleaseInCallBack();
    void Init();

    void Deactivate();
    // The bone of the hand in the world.
    Fvector HandPosition() const;
    void Hold(const Fvector& at, const Fvector& way);
    static void object_contactCallbackFun(bool& do_collide, SPHContact& contact);
    static bool MeetsCapturer(IPhysicsShellHolder* capturer, IPhysicsShellHolder* target);

    void PhDataUpdate(float step) override;
    void PhTune(float step) override;
    void NetRelcase(CPhysicsShell* s) override;
};
