#pragma once
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/controlled_entity.h"
#include "ai/monsters/ai_monster_bones.h"
#include "ai/monsters/anim_triple.h"

#define FAKE_DEATH_TYPES_COUNT 4

class CZombie : public CBaseMonster, public CControlledEntity<CZombie>
{
    using inherited = CBaseMonster;
    using CControlled = CControlledEntity<CZombie>;

    bonesManipulation Bones;

public:
    CZombie();
    ~CZombie() override;

    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void reinit() override;
    void reload(LPCSTR section) override;

    void Hit(SHit* pHDS) override;

    bool ability_pitch_correction() override { return false; }
    void shedule_Update(u32 dt) override;

    static void BoneCallback(CBoneInstance* B);
    void vfAssignBones();

    bool use_center_to_aim() const override { return true; }
    pcstr get_monster_class_name() override { return "zombie"; }
    CBoneInstance* bone_spine;
    CBoneInstance* bone_head;

    SAnimationTripleData anim_triple_death[FAKE_DEATH_TYPES_COUNT];
    u8 active_triple_idx;

    u32 time_dead_start;
    u32 last_hit_frame;
    u32 time_resurrect;

    u8 fake_death_count;
    float health_death_threshold;
    u8 fake_death_left;

    bool fake_death_fall_down(); // return true if everything is ok
    void fake_death_stand_up();

#ifdef _DEBUG
    void debug_on_key(int key) override;
#endif

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
