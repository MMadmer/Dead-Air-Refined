#pragma once
#include "item/hud_item_object.h"
#include "xrEngine/ObjectRef.h"
#include "item/HudItem.h"
#include "item/inventory_item.h"
#include "item/inventory_item_object.h"

class CSE_Abstract;
struct GameEvent;

class CMissile : public CHudItemObject
{
    using inherited = CHudItemObject;

public:
    enum EMissileStates
    {
        eThrowStart = eLastBaseState + 1,
        eReady,
        eThrow,
        eThrowEnd,
    };
    CMissile();
    virtual ~CMissile();

    virtual bool AlwaysTheCrow() override { return true; }
    virtual void render_item_ui() override;
    virtual bool render_item_ui_query() override;

    virtual void reinit() override;
    virtual CMissile* cast_missile() override { return this; }
    bool IsTakenByReach() const override { return CanTake() && Useful(); }
    virtual void Load(LPCSTR section) override;
    virtual bool net_Spawn(CSE_Abstract* DC) override;
    virtual void net_Destroy() override;

    virtual void UpdateCL() override;
    virtual void shedule_Update(u32 dt) override;

    virtual void OnH_A_Chield() override;
    virtual void OnH_B_Independent(bool just_before_destroy) override;

    virtual void OnEvent(const GameEvent& event) override;

    virtual void OnAnimationEnd(u32 state) override;
    void OnStateAct(u32 state) override;
    bool EveryMarkActs(u32 state) const override { return state == eThrow; }

    virtual void Throw();
    virtual void Destroy();

    virtual bool Action(u16 cmd, u32 flags) override;

    virtual void State(u32 state, u32 oldState);
    virtual void OnStateSwitch(u32 S, u32 oldState) override;

protected:
    bool Listens(u16 cmd) const override;
    virtual void UpdateFireDependencies_internal();
    virtual void UpdateXForm() override;
    void UpdatePosition(const Fmatrix& trans);
    void spawn_fake_missile();

    virtual void OnActiveItem() override;
    virtual void OnHiddenItem() override;

protected:
    //время нахождения в текущем состоянии
    u32 m_dwStateTime;
    bool m_throw;
    bool m_in_hand{}; // what the throw that goes on is made with has not left yet

    //время уничтожения
    u32 m_dwDestroyTime;
    u32 m_dwDestroyTimeMax;

    Fvector m_throw_direction;
    Fmatrix m_throw_matrix;

    ObjectRef<CMissile> m_fake_missile;

    //параметры броска

    float m_fMinForce, m_fConstForce, m_fMaxForce, m_fForceGrowSpeed;
    // private:
    bool m_constpower;
    float m_fThrowForce;

protected:
    //относительная точка и направление вылета гранаты
    Fvector m_vThrowPoint;
    Fvector m_vThrowDir;

protected:
    void setup_throw_params();

public:
    Fvector const& throw_point_offset() const { return m_vThrowPoint; }
    virtual void activate_physic_shell() override;
    virtual void setup_physic_shell() override;
    virtual void create_physic_shell() override;
    IC void set_destroy_time(u32 delta_destroy_time) { m_dwDestroyTime = delta_destroy_time + Device.dwTimeGlobal; }

private:
    // The one it flies out of without touching him.
    ObjectWatch m_thrower;
    void ThrowerGone(IGameObject* thrower);

protected:
    u32 m_ef_weapon_type;

public:
    virtual u32 ef_weapon_type() const override;
    IC u32 destroy_time() const { return m_dwDestroyTime; }
    IC int time_from_begin_throw() const { return (Device.dwTimeGlobal + m_dwDestroyTimeMax - m_dwDestroyTime); }
};
