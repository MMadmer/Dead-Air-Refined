//////////////////////////////////////////////////////////////////////
// ShootingObject.cpp:  интерфейс для семейства стреляющих объектов
//						(оружие и осколочные гранаты)
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"

#include "object/ShootingObject.h"

#include "object/ParticlesObject.h"

#include "object/game_cl_base.h"
#include "object/Level.h"
#include "level/Level_Bullet_Manager.h"
#include "base/Cartridge.h"
#include "item/weapon_data.h"
#include "xrEngine/Accessibility.h"

CShootingObject::CShootingObject()
{
    m_core = combat::WeaponCore(RandomStream(Random.next(), reinterpret_cast<uintptr_t>(this) >> 4));

    reinit();
}
CShootingObject::~CShootingObject() = default;
void CShootingObject::reinit() { m_pFlameParticles = nullptr; }
void CShootingObject::Load(const GunDef& def)
{
    m_gun_def = &def;
    m_stats = def.stats;
    m_muzzle = def.muzzle;
}

void CShootingObject::Light_Create()
{
    // lights
    light_render = GEnv.Render->light_create();
    light_render->set_shadow(true);
}

void CShootingObject::Light_Destroy() { light_render.destroy(); }

void CShootingObject::Light_Start()
{
    if (!light_render)
        Light_Create();

    if (Device.dwFrame != light_frame)
    {
        light_frame = Device.dwFrame;
        const MuzzleFlash& flash = m_muzzle.flash;
        light_time = flash.time;

        light_build_color.set(Random.randFs(flash.color_spread, flash.color.x),
            Random.randFs(flash.color_spread, flash.color.y), Random.randFs(flash.color_spread, flash.color.z), 1);
        // A spread wider than the range would give a negative radius to the light and to the spatial tree.
        light_build_range = std::max(0.f, Random.randFs(flash.range_spread, flash.range));
    }
}

void CShootingObject::Light_Render(const Fvector& P)
{
    ScopeLock lock{ &render_lock };
    const float light_scale = light_time / m_muzzle.flash.time;
    const float light_share = light_scale * g_accessibility.flash();
    R_ASSERT(light_render);

    light_render->set_position(P);
    light_render->set_color(
        light_build_color.r * light_share, light_build_color.g * light_share, light_build_color.b * light_share);
    light_render->set_range(light_build_range * light_scale);

    if (!light_render->get_active())
    {
        light_render->set_active(true);
    }
}

//////////////////////////////////////////////////////////////////////////
// Particles
//////////////////////////////////////////////////////////////////////////

void CShootingObject::StartParticles(
    CParticlesObject*& pParticles, LPCSTR particles_name, const Fvector& pos, const Fvector& vel, bool auto_remove_flag)
{
    if (!particles_name)
        return;

    if (pParticles)
    {
        UpdateParticles(pParticles, pos, vel);
        return;
    }

    pParticles = CParticlesObject::Create(particles_name, (BOOL)auto_remove_flag);

    UpdateParticles(pParticles, pos, vel);
    const bool in_hud_mode = IsHudModeNow();
    // XXX: Particle positions in Shoc configs were made for disabled hud mode

    pParticles->Play(in_hud_mode);
}
void CShootingObject::StopParticles(CParticlesObject*& pParticles)
{
    if (!pParticles)
        return;

    pParticles->Stop();
    CParticlesObject::Destroy(pParticles);
}

void CShootingObject::UpdateParticles(CParticlesObject*& pParticles, const Fvector& pos, const Fvector& vel)
{
    if (!pParticles)
        return;

    Fmatrix particles_pos;
    particles_pos.set(get_ParticlesXFORM());
    particles_pos.c.set(pos);

    pParticles->SetXFORM(particles_pos);

    if (!pParticles->IsAutoRemove() && !pParticles->IsLooped() && !pParticles->PSI_alive())
    {
        pParticles->Stop();
        CParticlesObject::Destroy(pParticles);
    }
}

extern float g_hud_mirror;

void CShootingObject::OnShellDrop(const Fvector& play_pos, const Fvector& parent_vel)
{
    if (!m_gun_def->shell_particles)
        return;
    if (Device.vCameraPosition.distance_to_sqr(play_pos) > _sqr(g_weapon_in_hands->drawn_cases_within))
        return;

    CParticlesObject* pShellParticles = CParticlesObject::Create(m_gun_def->shell_particles.c_str(), TRUE);

    const bool in_hud_mode = IsHudModeNow();
    // XXX: Particle positions in Shoc configs were made for disabled hud mode

    Fmatrix particles_pos;
    particles_pos.set(get_ParticlesXFORM());
    particles_pos.c.set(play_pos);
    // the shells of a mirrored hud weapon fly out of its port on the other side
    if (in_hud_mode && g_hud_mirror < 0.f)
        particles_pos.i.invert();

    pShellParticles->UpdateParent(particles_pos, parent_vel);
    pShellParticles->Play(in_hud_mode);
}

//партиклы дыма
void CShootingObject::StartSmokeParticles(const Fvector& play_pos, const Fvector& parent_vel)
{
    CParticlesObject* pSmokeParticles = nullptr;
    StartParticles(pSmokeParticles, m_muzzle.smoke.c_str(), play_pos, parent_vel, true);
}

void CShootingObject::StartFlameParticles()
{
    if (0 == m_muzzle.flame.size())
        return;

    //если партиклы циклические
    if (m_pFlameParticles && m_pFlameParticles->IsLooped() && m_pFlameParticles->IsPlaying())
    {
        UpdateFlameParticles();
        return;
    }

    StopFlameParticles();
    m_pFlameParticles = CParticlesObject::Create(m_muzzle.flame.c_str(), FALSE);
    UpdateFlameParticles();

    const bool in_hud_mode = IsHudModeNow();
    // XXX: Particle positions in Shoc configs were made for disabled hud mode
    m_pFlameParticles->Play(in_hud_mode);
}
void CShootingObject::StopFlameParticles()
{
    if (0 == m_muzzle.flame.size())
        return;
    if (!m_pFlameParticles)
        return;

    m_pFlameParticles->SetAutoRemove(true);
    m_pFlameParticles->Stop();
    m_pFlameParticles = nullptr;
}

void CShootingObject::UpdateFlameParticles()
{
    if (0 == m_muzzle.flame.size())
        return;
    if (!m_pFlameParticles)
        return;

    Fmatrix pos;
    pos.set(get_ParticlesXFORM());
    pos.c.set(get_CurrentFirePoint());

    VERIFY(_valid(pos));

    m_pFlameParticles->SetXFORM(pos);

    if (!m_pFlameParticles->IsLooped() && !m_pFlameParticles->IsPlaying() && !m_pFlameParticles->PSI_alive())
    {
        m_pFlameParticles->Stop();
        CParticlesObject::Destroy(m_pFlameParticles);
    }
}

//подсветка от выстрела
void CShootingObject::UpdateLight()
{
    if (light_render && light_time > 0)
    {
        light_time -= Device.fTimeDelta;
        if (light_time <= 0)
            StopLight();
    }
}

void CShootingObject::StopLight()
{
    if (light_render)
    {
        light_render->set_active(false);
    }
}

void CShootingObject::RenderLight()
{
    if (light_render && light_time > 0)
    {
        Light_Render(get_CurrentFirePoint());
    }
}

void CShootingObject::FireBullets(
    const combat::Line& line, const float dispersion, const CCartridge& cartridge, const Shot& shot)
{
    const float late = m_core.late();
    const bool rested = m_core.rested(Device.fTimeGlobal - late, m_stats.time_to_aim);
    const bool aimed = m_stats.aimed_shot && rested && ParentIsActor();

    const Fvector ahead = Fvector().normalize(line.direction);
    const float power = m_stats.hit_power[ParentIsActor() ? g_SingleGameDifficulty : egdMaster];
    const SVolley volley{
        .position = line.position,
        .cartridge = cartridge,
        .speed = combat::speed_along(ahead, shot.carried, m_stats.bullet_speed * m_silencing.bullet_speed),
        .power = power * m_silencing.hit_power,
        .impulse = m_stats.hit_impulse * m_silencing.hit_impulse,
        .max_dist = m_stats.distance,
        .parent_id = shot.shooter,
        .weapon_id = shot.weapon,
        .air_resistance = m_stats.air_resistance,
        .aimed = !aimed ? 0 : m_stats.time_to_aim > 0.f ? 1 : shot.pellets,
        .number = shot.number,
        .late = late,
    };
    m_last_bullet.position = line.position;
    Level().BulletManager().AddBullets(volley, shot.pellets,
        [&](u32) { return m_last_bullet.direction = m_core.scattered(ahead, dispersion); });
}

void CShootingObject::FireStart() { m_core.pull(); }
void CShootingObject::FireEnd() { m_core.release(); }
void CShootingObject::StartShotParticles()
{
    CParticlesObject* pSmokeParticles = nullptr;
    StartParticles(pSmokeParticles, m_gun_def->shot_particles.c_str(), m_last_bullet.position, m_last_bullet.direction, true);
}
