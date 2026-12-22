#pragma once

#include "ai/monsters/basemonster/base_monster.h"

class CAI_PseudoDog : public CBaseMonster
{
    using inherited = CBaseMonster;

public:
    float m_anger_hunger_threshold;
    float m_anger_loud_threshold;

    TTime m_time_became_angry;

    TTime time_growling; // время нахождения в состоянии пугания

    enum
    {
        eAdditionalSounds = MonsterSound::eMonsterSoundCustom,
        ePsyAttack = eAdditionalSounds | 0,
    };

public:
    CAI_PseudoDog();
    ~CAI_PseudoDog() override;

    IFactoryObject* _construct() override;

    void Load(LPCSTR section) override;

    void reinit() override;
    void reload(LPCSTR section) override;

    bool ability_can_drag() override { return true; }
    bool ability_psi_attack() override { return true; }
    void CheckSpecParams(u32 spec_params) override;
    // virtual void	play_effect_sound	();

    void HitEntityInJump(const CEntity* pEntity) override;

    virtual IStateManagerBase* create_state_manager();
    pcstr get_monster_class_name() override { return "pseudodog"; }

private:
#ifdef _DEBUG
    void debug_on_key(int key) override;
#endif

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
