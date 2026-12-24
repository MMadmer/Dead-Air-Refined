#pragma once

#include "ai/monsters/control_direction_base.h"
#include "ai/monsters/ai_monster_bones.h"
#include "ai_monster_space.h"

class CController;

class CControllerDirection : public CControlDirectionBase
{
    using inherited = CControlDirectionBase;

    CController* m_controller;

    bonesManipulation m_bones;
    u16 m_bone_spine;
    u16 m_bone_head;
    poses::LayerId m_spine_turn{};
    poses::LayerId m_head_turn{};

    MonsterSpace::SBoneRotation m_head_orient;

    Fvector m_head_look_point;

public:
    void reinit() override;
    void update_frame() override;
    void update_schedule() override;

    void head_look_point(const Fvector& look_point);
    Fvector& get_head_look_point() { return m_head_look_point; }
    const MonsterSpace::SBoneRotation& get_head_orientation() const { return m_head_orient; }
private:
    void assign_bones();
    void update_head_orientation();
};
