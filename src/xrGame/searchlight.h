#pragma once

#include "script_object.h"
#include "light_fixture.h"
#include "mounted_turn.h"
#include "xrEngine/Feel_Touch.h"

class CSE_Abstract;
class CScriptEntityAction;

class CProjector : public CScriptObject
{
    using inherited = CScriptObject;

    LightFixture m_light;

    struct SBoneRot
    {
        float velocity{};
        u16 id{u16(-1)};
    } bone_x, bone_y;

    struct
    {
        float yaw;
        float pitch;
    } _start, _current, _target;

public:
    bool net_Spawn(CSE_Abstract* DC) override;
    void UpdateCL() override; // Called each frame, so no need for dt

    bool UsedAI_Locations() override;

    bool bfAssignWatch(CScriptEntityAction* tpEntityAction) override;
    bool bfAssignObject(CScriptEntityAction* tpEntityAction) override;

    Fvector GetCurrentDirection();

private:
    // Rotation routines
    MountedTurn m_turn;
    void Aim();

    void SetTarget(const Fvector& target_pos);
};
