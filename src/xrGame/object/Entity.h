#pragma once

#include "object/PhysicsShellHolder.h"
#include "object/damage_manager.h"
#include "object/EntityCondition.h"
#include "base/alife_space.h"

class CSE_Abstract;
struct GameEvent;
struct SHit;

// refs
class CCameraBase;
class C3DSound;
class CMotionDef;
class IKinematics;
class CBoneInstance;
class CWeaponList;
class CPHMovementControl;

namespace combat
{
class IWeaponMount;
}

class CEntity : public CPhysicsShellHolder, public CDamageManager
{
    friend class CEntityCondition;

private:
    using inherited = CPhysicsShellHolder;
    CEntityConditionSimple* m_entity_condition;

protected:
    //время через которое мертвое тело убирется с уровня
    ALife::_TIME_ID m_dwBodyRemoveTime;

protected:
    virtual CEntityConditionSimple* create_entity_condition(CEntityConditionSimple* ec);

public:
    IC float GetfHealth() const { return m_entity_condition->GetHealth(); }
    IC float SetfHealth(float value)
    {
        m_entity_condition->SetHealth(value);
        return value;
    }
    float m_fMorale;
    // Team params
    int id_Team;
    int id_Squad;
    int id_Group;

    virtual void ChangeTeam(int team, int squad, int group);

    struct SEntityState
    {
        u32 bJump : 1;
        u32 bCrouch : 1;
        u32 bFall : 1;
        u32 bSprint : 1;
        float fVelocity;
        float fAVelocity;
    };

    float m_fFood;

    // General
    CEntity();
    virtual ~CEntity();
    IFactoryObject* _construct() override;
    CEntity* cast_entity() override { return this; }
public:
    // Core events
    void Load(LPCSTR section) override;
    void reinit() override;
    void reload(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;

    void shedule_Update(u32 dt) override;

    bool IsFocused() const;

    //	virtual float			g_Health			()const	{ return GetfHealth();}
    /*	virtual*/ IC float GetMaxHealth() const { return m_entity_condition->max_health(); }
    /*	virtual*/ IC void SetMaxHealth(float v) { m_entity_condition->max_health() = v; }
    /*virtual*/ IC BOOL g_Alive() const { return GetfHealth() > 0; }
    virtual BOOL g_State(SEntityState&) const { return FALSE; }
    bool AlreadyDie() const { return 0 != GetLevelDeathTime(); }
    ALife::_TIME_ID GetGameDeathTime() const { return m_game_death_time; }
    u32 GetLevelDeathTime() const { return m_level_death_time; }
    bool eyes_shut() const override;
    virtual float CalcCondition(float hit);

    // if false - hits go through and dont hit
    virtual bool in_solid_state() { return true; }
    int g_Team() const { return id_Team; }
    int g_Squad() const { return id_Squad; }
    int g_Group() const { return id_Group; }
    // Health calculations
    void Hit(SHit* pHDS) override;
    virtual void HitSignal(float P, Fvector& local_dir, IGameObject* who, s16 element) = 0;
    virtual void HitImpulse(float P, Fvector& vWorldDir, Fvector& vLocalDir) = 0;

    virtual void Die(IGameObject* who);
    void KillEntity(u16 whoID, bool bypass_actor_check = false);

    // Events
    void OnEvent(const GameEvent& event) override;

    virtual bool IsVisibleForHUD() { return !!g_Alive(); }
    // The hands that aim and fire a weapon it carries; none: the weapon fires along its own barrel.
    virtual combat::IWeaponMount* weapon_mount() { return nullptr; }
    // time of entity death
    u32 m_level_death_time;
    ALife::_TIME_ID m_game_death_time;

    void set_death_time();

private:
    ALife::_OBJECT_ID m_killer_id;

public:
    IC u16 killer_id() const { return m_killer_id; };

public:
    virtual void on_before_change_team();
    virtual void on_after_change_team();

private:
    bool m_registered_member;
};
