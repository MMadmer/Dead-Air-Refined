#pragma once

#include "GameObject.h"
#include "PhysicsShellHolder.h"
#include "PhysicsSkeletonObject.h"
#include "PHSkeleton.h"
#include "animation_script_callback.h"
#include "xrServer_Objects_ALife.h"
#include "xrCommon/xr_deque.h"

class CSE_ALifeObjectPhysic;
class CPhysicsElement;
class moving_bones_snd_player;

class CSE_ALifeObjectPhysic;
struct SPHNetState;
using mask_num_items = CSE_ALifeObjectPhysic::mask_num_items;

class CPhysicObject : public CPhysicsShellHolder, public CPHSkeleton
{
protected:
    using inherited = CPhysicsShellHolder;

private:
    EPOType m_type;
    float m_mass;
    ICollisionHitCallback* m_collision_hit_callback;
    CBlend* m_anim_blend;
    moving_bones_snd_player* bones_snd_player;
    anim_script_callback m_anim_script_callback;

private:
    // Creating
    void CreateBody(CSE_ALifeObjectPhysic* po);
    void CreateSkeleton(CSE_ALifeObjectPhysic* po);
    void AddElement(CPhysicsElement* root_e, int id);
    void create_collision_model();

public:
    void run_anim_forward();
    void run_anim_back();
    void stop_anim();
    void play_bones_sound();
    void stop_bones_sound();
    float anim_time_get();
    void anim_time_set(float time);
    void set_door_ignore_dynamics();
    void unset_door_ignore_dynamics();
    bool get_door_vectors(Fvector& closed, Fvector& open) const;

public:
    CPhysicObject();
    ~CPhysicObject() override;

    bool net_Spawn(CSE_Abstract* DC) override;
    virtual void CreatePhysicsShell(CSE_Abstract* e);
    void net_Destroy() override;
    void Load(LPCSTR section) override;
    void shedule_Update(u32 dt) override; //
    void UpdateCL() override;
    void net_Save(NET_Packet& P) override;
    bool net_SaveRelevant() override;
    bool UsedAI_Locations() override;
    ICollisionHitCallback* get_collision_hit_callback() override;
    void set_collision_hit_callback(ICollisionHitCallback* cc) override;
    bool is_ai_obstacle() const override;

    void net_Export(NET_Packet& P) override;

protected:
    void SpawnInitPhysics(CSE_Abstract* D) override;
    virtual void RunStartupAnim(CSE_Abstract* D);
    CPhysicsShellHolder* PPhysicsShellHolder() override { return PhysicsShellHolder(); }
    CPHSkeleton* PHSkeleton() override { return this; }
    void InitServerObject(CSE_Abstract* po) override;
    virtual void PHObjectPositionUpdate();

    void net_Export_PH_Params(NET_Packet& P, SPHNetState& State, mask_num_items& num_items);

    enum EIIFlags
    {
        Fdrop = (1 << 0),
        FCanTake = (1 << 1),
        FCanTrade = (1 << 2),
        Fbelt = (1 << 3),
        Fruck = (1 << 4),
        FRuckDefault = (1 << 5),
        FUsingCondition = (1 << 6),
        FAllowSprint = (1 << 7),
        Fuseful_for_NPC = (1 << 8),
        FIsQuestItem = (1 << 11),
    };
    Flags16 m_flags;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
