#pragma once
#include "creature/ai/monsters/burer/burer_state.h"
#include "item/Grenade.h"
#include "xrEngine/ObjectRef.h"
#include "creature/ai/monsters/ai_monster_defs.h"

class CBaseMonster;
class CPhysicsShellHolder;

class TelekinesisPart;

class CStateBurerAttackTele : public CBurerState
{
    using inherited = CBurerState;

    static constexpr u32 MAX_TIME_CHECK_FAILURE = 6000;

private:
    // Nothing for a creature without it: it never comes to this state.
    TelekinesisPart* const m_tele;

    xr_vector<ObjectRef<CPhysicsShellHolder>> tele_objects;
    ObjectRef<CPhysicsShellHolder> selected_object;
    xr_vector<IGameObject*> m_nearest;

    u32 time_started{};

    enum
    {
        ACTION_TELE_STARTED,
        ACTION_TELE_CONTINUE,
        ACTION_TELE_FIRE,
        ACTION_WAIT_FIRE_END,
        ACTION_COMPLETED,
    } m_action;

public:
    explicit CStateBurerAttackTele(CBaseMonster* monster);

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    bool check_start_conditions() override;
    bool check_completion() override;

private:
    void FindObjects();

    void HandleGrenades();

    void ExecuteTeleContinue();
    void ExecuteTeleFire();

    bool IsActiveObjects();

    bool CheckTeleStart();
    void SelectObjects();

    // internal for FindObjects
    void FindFreeObjects(xr_vector<IGameObject*>& tpObjects, const Fvector& pos);
    void OnGrenadeDestroyed(CGrenade* const grenade);

    void FireAllToEnemy();
    void deactivate();

private:
    TTime m_last_grenade_scan{};
    TTime m_anim_end_tick{};
    TTime m_end_tick{};
    float m_initial_health{};
};
