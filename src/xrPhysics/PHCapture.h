#pragma once

#include "PHUpdateObject.h"

#include "PHIsland.h"
#include <ode/common.h>
#include "IPHCapture.h"
class IPhysicsShellHolder;
class CPHCharacter;
class CPHCharacterBase;
class CPhysicsElement;
struct NearestToPointCallback;
class CPHCapture : public CPHUpdateObject, public IPHCapture
{
public:
    CPHCapture(CPHCharacter* a_character, IPhysicsShellHolder* a_taget_object, NearestToPointCallback* cb /*=0*/);
    CPHCapture(CPHCharacter* a_character, IPhysicsShellHolder* a_taget_object, u16 a_taget_elemrnt);
    ~CPHCapture() override;

    bool Failed() override { return e_state == cstFree; }
    void Release() override;
    void RemoveConnection(IPhysicsShellHolder* O) override;

protected:
    CPHCharacterBase* m_character;
    CPhysicsElement* m_taget_element;
    IPhysicsShellHolder* m_taget_object;
    dJointID m_joint;
    dJointID m_ajoint;
    dJointFeedback m_joint_feedback;
    Fvector m_capture_pos;
    float m_back_force;
    float m_pull_force;
    float m_capture_force;
    float m_capture_distance;
    float m_pull_distance;
    u32 m_capture_time;
    u32 m_time_start;
    CBoneInstance* m_capture_bone;
    dBodyID m_body;
    CPHIsland m_island;
    bool b_collide;
    bool b_disabled;
    bool b_character_feedback;

private:
    enum
    {
        cstPulling,
        cstCaptured,
        cstReleased,
        cstFree,
        cstFailed
    } e_state;

    void PullingUpdate();
    void CapturedUpdate();
    void ReleasedUpdate();
    void ReleaseInCallBack();
    void Init();

    void Deactivate();
    void CreateBody();
    bool Invalid();
    static void object_contactCallbackFun(bool& do_collide, SPHContact& contact);
    static bool MeetsCapturer(IPhysicsShellHolder* capturer, IPhysicsShellHolder* target);

    ///////////CPHObject/////////////////////////////
    void PhDataUpdate(dReal step) override;
    void PhTune(dReal step) override;
    void NetRelcase(CPhysicsShell* s) override;
};
