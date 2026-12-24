//////////////////////////////////////////////////////////////////////
// ShootingObject.h: интерфейс для семейства стреляющих объектов
//					 (оружие и осколочные гранаты)
//					 обеспечивает набор хитов, звуков рикошетп
//////////////////////////////////////////////////////////////////////

#pragma once

#include "alife_space.h"
#include "xrEngine/Render.h"
#include "combat/WeaponCore.h"
#include "weapon_def.h"

class CCartridge;
class CParticlesObject;
class IRender_Sector;

extern const Fvector zero_vel;

#define WEAPON_MATERIAL_NAME "objects" DELIMITER "bullet"

class CShootingObject
{
    Lock render_lock{};
protected:
    CShootingObject();
    virtual ~CShootingObject();

    void reinit();
    void reload(LPCSTR section){};
    void Load(const GunDef& def);

private:
    // The way of the last bullet that left.
    combat::Line m_last_bullet;

    //////////////////////////////////////////////////////////////////////////
    // Fire Params
    //////////////////////////////////////////////////////////////////////////
protected:
    // Whose shot it is and how it leaves.
    struct Shot
    {
        u16 shooter{};
        u16 weapon{};
        int number{};
        u32 pellets{1};
        Fvector carried{}; // how the muzzle moves
    };
    void FireBullets(const combat::Line& line, float dispersion, const CCartridge& cartridge, const Shot& shot);
    virtual void FireStart();
    virtual void FireEnd();

public:
    bool IsWorking() const { return m_core.firing(); }
    const combat::WeaponStats& Stats() const { return m_stats; }
    const SilencerDef& Silencing() const { return m_silencing; }
    virtual BOOL ParentIsActor() { return FALSE; }
protected:
    combat::WeaponCore m_core;

    const GunDef* m_gun_def{};
    // Of the section, with what upgrades changed.
    combat::WeaponStats m_stats;
    // What the silencer on the muzzle does to a shot, if there is one.
    SilencerDef m_silencing;
    // The look of a shot now.
    MuzzleLook m_muzzle;

protected:
    Fcolor light_build_color;
    float light_build_range{};
    ref_light light_render;
    u32 light_frame{};
    float light_time{-1.f};

protected:
    void Light_Create();
    void Light_Destroy();

    void Light_Start();
    void Light_Render(const Fvector& P);

    virtual void RenderLight();
    virtual void UpdateLight();
    virtual void StopLight();
    virtual bool IsHudModeNow() = 0;
    //////////////////////////////////////////////////////////////////////////
    // партикловая система
    //////////////////////////////////////////////////////////////////////////
protected:
    //функции родительского объекта
    virtual const Fvector& get_CurrentFirePoint() = 0;
    virtual const Fmatrix& get_ParticlesXFORM() = 0;
    virtual void ForceUpdateFireParticles(){};

    ////////////////////////////////////////////////
    //общие функции для работы с партиклами оружия
    void StartParticles(CParticlesObject*& pParticles, LPCSTR particles_name, const Fvector& pos,
        const Fvector& vel = zero_vel, bool auto_remove_flag = false);
    void StopParticles(CParticlesObject*& pParticles);
    void UpdateParticles(CParticlesObject*& pParticles, const Fvector& pos, const Fvector& vel = zero_vel);

    ////////////////////////////////////////////////
    //спецефические функции для партиклов
    //партиклы огня
    void StartFlameParticles();
    void StopFlameParticles();
    void UpdateFlameParticles();

    //партиклы дыма
    void StartSmokeParticles(const Fvector& play_pos, const Fvector& parent_vel);

    //партиклы полосы от пули
    void StartShotParticles();

    //партиклы гильз
    void OnShellDrop(const Fvector& play_pos, const Fvector& parent_vel);

protected:
    //объект партиклов огня
    CParticlesObject* m_pFlameParticles;
};
