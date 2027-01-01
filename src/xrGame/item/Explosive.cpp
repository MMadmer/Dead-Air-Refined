// Explosive.cpp: интерфейс для взврывающихся объектов
//
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "item/da_gamepad_feedback.h"

#include "item/Explosive.h"

#include "xrPhysics/PhysicsShell.h"

#include "object/ParticlesObject.h"

//для вызова статических функций поражения осколками

#include "item/ActorEffector.h"
#include "object/Level.h"
#include "level/Level_Bullet_Manager.h"
#include "base/xrMessages.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include "xrPhysics/MathUtils.h"

#include "xrPhysics/IActivationShape.h"
#include "xrPhysics/IPHWorld.h"
#include "xrEngine/Environment.h"
#include "xrEngine/Accessibility.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrCDB/xr_collide_defs.h"
#include "level/da_water_impact.h"
#include "level/da_ice_game.h"
#include "level/small_animals.h"
#include "object/da_snow_deformers.h"
#include "object/soft_ground.h"
#include "object/debris.h"
#include "xrEngine/da_particle_suppress.h"

#include "Include/xrRender/Kinematics.h"
#include "base/ammo_def.h"
#include "item/CameraEffector.h"
#include "item/item_events.h"
#include "base/combat/Blast.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "base/Hit.h"
#include "object/IPlayer.h"
#include "object/PhysicsShellHolder.h"
#include "object/ShootingObject.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/Water.h"
#include "xrEngine/env/Wind.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/EffectStage.h"
#include "base/alife_space.h"
#include "object/entity_alive.h"
#include "xrCore/Tuning.h"

namespace
{
struct ExplosionRules
{
    float raised, size_in_things;
    float wind;
    float shakes_within;

    void Read(const Tuning::Section& in)
    {
        in(raised, "raised");
        in(size_in_things, "size_in_things", 0.f);
        in(wind, "wind");
        in(shakes_within, "shakes_within", 0.01f);
    }
};
const Tuning::Table<ExplosionRules> g_explosion{"engine_explosion"};

struct ExplosionWater
{
    float looks_from, looks_within;
    float least_ring;

    void Read(const Tuning::Section& in)
    {
        in(looks_from, "looks_from");
        in(looks_within, "looks_within", 0.f);
        in(least_ring, "least_ring");
    }
};
const Tuning::Table<ExplosionWater> g_explosion_water{"engine_explosion_water"};
} // namespace

CExplosive::CExplosive()
{
    m_fBlastHit = 0.f;
    m_fBlastRadius = 0.f;
    m_iFragsNum = 0;
    m_fFragsRadius = 0.f;
    m_fFragHit = 0.f;
    m_fUpThrowFactor = 0.f;

    m_eSoundExplode = ESoundTypes(SOUND_TYPE_WEAPON_SHOOTING);

    m_eHitTypeBlast = ALife::eHitTypeExplosion;
    m_eHitTypeFrag = ALife::eHitTypeFireWound;

    m_explosion_flags.assign(0);
    m_vExplodeSize.set(0.001f, 0.001f, 0.001f);

    m_bHideInExplosion = TRUE;
    m_fExplodeHideDurationMax = 0;
    m_bDynamicParticles = FALSE;
    m_pExpParticle = nullptr;
}

void CExplosive::LightCreate()
{
    m_pLight = GEnv.Render->light_create();
    m_pLight->set_shadow(true);
}

void CExplosive::LightDestroy()
{
    m_pLight.destroy();
}

CExplosive::~CExplosive() {}

void CExplosive::Load(LPCSTR section)
{
    Load(pSettings, section);
}

void CExplosive::Load(CInifile const* ini, LPCSTR section)
{
    m_fBlastHit = ini->r_float(section, "blast");
    m_fBlastRadius = ini->r_float(section, "blast_r");
    m_fBlastHitImpulse = ini->r_float(section, "blast_impulse");

    m_iFragsNum = ini->r_s32(section, "frags");
    m_fFragsRadius = ini->r_float(section, "frags_r");
    m_fFragHit = ini->r_float(section, "frag_hit");
    m_fFragHitImpulse = ini->r_float(section, "frag_hit_impulse");

    m_eHitTypeBlast = ALife::g_tfString2HitType(ini->r_string(section, "hit_type_blast"));
    m_eHitTypeFrag = ALife::g_tfString2HitType(ini->r_string(section, "hit_type_frag"));

    m_fUpThrowFactor = ini->r_float(section, "up_throw_factor");

    m_fragment.param_s.kAP = 1.f;
    m_fragment.param_s.fWallmarkSize = ini->r_float(section, "wm_size");
    R_ASSERT(m_fragment.param_s.fWallmarkSize > 0);
    m_fragment.bullet_material_idx = GMLib.GetMaterialIdx(g_strike_materials->bullet.c_str());
    m_fragment.m_flags.set(CCartridge::cfTracer, FALSE);

    m_sExplodeParticles = ini->r_string(section, "explode_particles");
    // Written and compiled behind the game, the first blast finds it ready.
    g_pGamePersistent->Effects().bank().prepare(m_sExplodeParticles.c_str());

    scan(ini->r_string(section, "light_color"), m_LightColor.r, ',', m_LightColor.g, ',', m_LightColor.b);
    m_fLightRange = ini->r_float(section, "light_range");
    m_fLightTime = ini->r_float(section, "light_time");

    //трассы для разлета осколков
    m_fFragmentSpeed = ini->r_float(section, "fragment_speed");

	//Alundaio: LAYERED_SND_SHOOT
	m_layered_sounds.LoadSound(ini, section, "snd_explode", "sndExplode", false, HudSoundUse(m_eSoundExplode, "explosion"));
    m_layered_sounds.LoadAround(ini, section, "snd_explode", "sndExplode");

    m_fExplodeDurationMax = ini->r_float(section, "explode_duration");

    effector.effect_sect_name = ini->r_string("explode_effector", "effect_sect_name");
    m_wave.Load();

    m_bHideInExplosion = TRUE;
    if (ini->line_exist(section, "hide_in_explosion"))
    {
        m_bHideInExplosion = ini->r_bool(section, "hide_in_explosion");
        m_fExplodeHideDurationMax = 0;
        if (ini->line_exist(section, "explode_hide_duration"))
        {
            m_fExplodeHideDurationMax = ini->r_float(section, "explode_hide_duration");
        }
    }

    m_bDynamicParticles = FALSE;
    if (ini->line_exist(section, "dynamic_explosion_particles"))
        m_bDynamicParticles = ini->r_bool(section, "dynamic_explosion_particles");
}

void CExplosive::net_Destroy()
{
    m_wave.Cancel();
    StopLight();
    m_explosion_flags.assign(0);
}

void CExplosive::Explode()
{
    VERIFY(0xffff != Initiator());
    VERIFY(m_explosion_flags.test(flReadyToExplode)); // m_bReadyToExplode
    VERIFY(!physics_world()->Processing());
    m_explosion_flags.set(flExploding, TRUE);
    cast_game_object()->processing_activate();

    Fvector& pos = m_vExplodePos;
    Fvector& dir = m_vExplodeDir;
    GamepadFeel::Explosion(pos, m_fBlastRadius);
    item_events::explosion(cast_game_object(), Initiator(), pos, m_fBlastRadius);
    OnBeforeExplosion();

    //играем звук взрыва
    m_layered_sounds.PlaySound("sndExplode", pos, smart_cast<IGameObject*>(this), false, false, (u8)-1);

    // Blast wave through the vegetation: an expanding wind-motor ring bends grass and crowns
    // outward from the epicentre - EVERY explosion (grenades, barrels, rockets) comes through
    // this base class.
    if (ps_e_wind_dbg)
        Msg("* [wind] Explode at (%.0f, %.0f, %.0f)", pos.x, pos.y, pos.z);
    // The wind ring scales with THIS charge's authored lethal radius (Hopkinson-Cranz
    // cube-root scaling: bigger charge = same kick at proportionally larger distance).
    env::services().wind.Impulse(pos, m_fBlastRadius, g_explosion->wind);
    debris::blast(pos, m_fBlastRadius, m_fBlastHitImpulse);
    // ...and through the snow: a blast near the ground blows a ragged hole down to the ground, or a bowl into soft one.
    da_snow_deform_crater(pos, m_fBlastRadius);
    soft_ground::blast(pos, m_fBlastRadius);
    if (Level().m_SmallAnimals)
        Level().m_SmallAnimals->Blast(pos);

    // Water response: an epicentre in a puddle throws the water out. The fountain size
    // follows how much water is actually THERE (mask x wetness - a shallow film cannot
    // splash a geyser), the puddle dries in a radius and seeps back, the dark wet ground
    // stays, and a big ripple ring runs over whatever water remains around the crater.
    {
        const auto& wcfg = da_water_impact_cfg();
        if (wcfg.enabled)
        {
            // Where the water is: the surface of a lake or a river (a liquid material) below
            // or above the epicentre - a grenade sinks before it goes off - or a rain puddle
            // under it. Open water takes the splash and the ring; it does not dry out.
            collide::rq_result rq;
            const Fvector down{0.f, -1.f, 0.f};
            const Fvector up{0.f, 1.f, 0.f};
            env::Water& service = env::services().water;
            const env::WaterFrame& water = env::frame().water;
            const auto pick = [&](const Fvector& from, const Fvector& dir, float range, Fvector& hit, Fvector& hn,
                                  bool& liquid) {
                if (!Level().ObjectSpace.RayPick(from, dir, range, collide::rqtStatic, rq, nullptr))
                    return false;
                hit.mad(from, dir, rq.range);
                const Fvector* verts = Level().ObjectSpace.GetStaticVerts();
                const CDB::TRI& tri = Level().ObjectSpace.GetStaticTris()[rq.element];
                hn.mknormal(verts[tri.verts[0]], verts[tri.verts[1]], verts[tri.verts[2]]);
                const SGameMtl* m = GMLib.GetMaterialByIdx(u16(tri.face.material));
                liquid = m && m->Flags.test(SGameMtl::flLiquid);
                return true;
            };
            Fvector probe = pos;
            probe.y += g_explosion_water->looks_from;
            Fvector gp, n, gp_d, n_d, gp_u, n_u;
            bool liq_d = false, liq_u = false, open_water = false, found = true;
            const bool has_d = pick(probe, down, g_explosion_water->looks_within, gp_d, n_d, liq_d);
            const bool has_u = pick(pos, up, g_explosion_water->looks_within, gp_u, n_u, liq_u);
            if (has_d && liq_d)
            {
                gp = gp_d; n = n_d; open_water = true;
            }
            else if (has_u && liq_u)
            {
                gp = gp_u; n = n_u; open_water = true;
            }
            else if (has_d)
            {
                gp = gp_d; n = n_d;
            }
            else
                found = false;
            // Frozen water throws no fountain where the ice stays; the blast breaks it by its strength
            // (da_ice_game.h), and a hole it opened answers as open water.
            if (found && open_water && water.map->IceAt(gp) > g_water_response->ice)
            {
                da_ice_blast(gp, m_fBlastRadius);
                found = water.map->IceAt(gp) <= g_water_response->ice;
            }
            if (found)
            {
                const float mask = open_water ? 1.f : env::frame().PuddleAt(gp, n.y);
                if (mask > wcfg.mid_threshold)
                {
                    const float depth = open_water ? 1.f : mask * env::frame().wet.At(gp).pool;
                    service.Ring(gp, std::max(m_fBlastRadius * wcfg.ring_radius_scale, g_explosion_water->least_ring));
                    if (!open_water)
                        service.Drain(gp,
                            clampr(m_fBlastRadius * wcfg.drain_radius_scale, wcfg.drain_radius_min, wcfg.drain_radius_max));

                    const auto play = [&](const shared_str& name) {
                        if (!name.size() || da_particle_suppressed(name.c_str()))
                            return;
                        CParticlesObject* ps = CParticlesObject::Create(name.c_str(), TRUE);
                        Fmatrix xf;
                        xf.identity();
                        xf.c.set(gp);
                        ps->UpdateParent(xf, zero_vel);
                        ps->Play(false);
                    };
                    play(wcfg.ps_hit_big);
                    if (depth > wcfg.deep_threshold)
                    {
                        play(wcfg.ps_fountain);
                        play(wcfg.ps_distort_big);
                    }
                }
            }
        }
    }

    //показываем эффекты
    Fvector vel;
    smart_cast<CPhysicsShellHolder*>(cast_game_object())->PHGetLinearVell(vel);

    Fmatrix explode_matrix;
    explode_matrix.identity();
    explode_matrix.j.set(dir);
    Fvector::generate_orthonormal_basis(explode_matrix.j, explode_matrix.i, explode_matrix.k);
    explode_matrix.c.set(pos);

    CParticlesObject* pStaticPG;
    pStaticPG = CParticlesObject::Create(m_sExplodeParticles.c_str(), !m_bDynamicParticles);
    if (m_bDynamicParticles)
        m_pExpParticle = pStaticPG;
    pStaticPG->UpdateParent(explode_matrix, vel);
    pStaticPG->Play(false);

    //включаем подсветку от взрыва
    StartLight();

    //////////////////////////////
    //осколки
    //////////////////////////////
    if (m_iFragsNum > 0)
    {
        const SVolley fragments{
            .position = pos,
            .cartridge = m_fragment,
            .speed = m_fFragmentSpeed,
            .power = m_fFragHit,
            .impulse = m_fFragHitImpulse,
            .max_dist = m_fFragsRadius,
            .parent_id = Initiator(),
            .weapon_id = cast_game_object()->ID(),
            .hit_type = m_eHitTypeFrag,
            .shiver = 0.f,
        };
        Level().BulletManager().AddBullets(fragments, u32(m_iFragsNum), [](u32) { return Fvector().random_dir(); });
    }

    /////////////////////////////////
    //взрывная волна
    ////////////////////////////////
    //---------------------------------------------------------------------
    GetExplosionBox(m_vExplodeSize);
    ActivateExplosionBox(m_vExplodeSize, m_vExplodePos);
    m_wave.Start(*cast_game_object(), ExplosionSource(), m_fBlastRadius);
//---------------------------------------------------------------------
    //////////////////////////////////////////////////////////////////////////
    // Explode Effector	//////////////
    if (IPlayer* const player = player_of(Level().CurrentEntity()))
    {
        float dist_to_actor = player->body().Position().distance_to(pos);
        float max_dist = g_explosion->shakes_within;
        if (dist_to_actor < max_dist)
            AddEffector(player->Cameras(), effExplodeHit, effector.effect_sect_name, (max_dist - dist_to_actor) / max_dist);
    }
}

void CExplosive::GetExplPosition(Fvector& p) { p.set(m_vExplodePos); }
void CExplosive::GetExplDirection(Fvector& d) { d.set(m_vExplodeDir); }
void CExplosive::GetExplVelocity(Fvector& v)
{
    smart_cast<CPhysicsShellHolder*>(cast_game_object())->PHGetLinearVell(v);
}

void CExplosive::UpdateCL()
{
    VERIFY(!physics_world()->Processing());
    if (!m_explosion_flags.test(flExploding))
        return; // !m_bExploding
    if (m_explosion_flags.test(flExploded))
    {
        CGameObject* go = cast_game_object();
        go->processing_deactivate();
        m_explosion_flags.set(flExploding, FALSE); // m_bExploding = false;
        OnAfterExplosion();
        return;
    }
    //время вышло, убираем объект взрывчатки
    if (m_fExplodeDuration < 0.f && m_wave.Over())
    {
        m_explosion_flags.set(flExploded, TRUE);

        StopLight();

    }
    else
    {
        m_fExplodeDuration -= Device.fTimeDelta;
        if (!m_bHideInExplosion && !m_bAlreadyHidden)
        {
            if (m_fExplodeHideDurationMax <= (m_fExplodeDurationMax - m_fExplodeDuration))
            {
                HideExplosive();
            }
        }
        UpdateExplosionParticles();
        m_wave.Take([this](CPhysicsShellHolder& object, const CBlastWave::Victim& victim) { StrikeByWave(object, victim); });
        m_wave.LeaveMarks();
        //обновить подсветку взрыва
        if (m_pLight && m_pLight->get_active() && m_fLightTime > 0)
        {
            if (m_fExplodeDuration > (m_fExplodeDurationMax - m_fLightTime))
            {
                const float scale = (m_fExplodeDuration - (m_fExplodeDurationMax - m_fLightTime)) / m_fLightTime;
                const float share = scale * g_accessibility.flash();
                m_pLight->set_color(m_LightColor.r * share, m_LightColor.g * share, m_LightColor.b * share);
                m_pLight->set_range(m_fLightRange * scale);
            }
            else
                StopLight();
        }
    }
}

void CExplosive::OnAfterExplosion()
{
    if (m_pExpParticle)
    {
        m_pExpParticle->Stop();
        CParticlesObject::Destroy(m_pExpParticle);
        m_pExpParticle = nullptr;
    }
    //ликвидировать сам объект
    cast_game_object()->DestroyObject();

}
void CExplosive::OnBeforeExplosion()
{
    m_bAlreadyHidden = false;
    if (m_bHideInExplosion)
    {
        HideExplosive();
    }
}
void CExplosive::HideExplosive()
{
    CGameObject* GO = cast_game_object();
    GO->setVisible(FALSE);
    GO->setEnabled(FALSE);
    CPhysicsShell* phshell = (smart_cast<CPhysicsShellHolder*>(GO))->PPhysicsShell();
    if (phshell)
    {
        phshell->Disable();
        phshell->DisableCollision();
    }
    m_bAlreadyHidden = true;
};

void CExplosive::OnEvent(const GameEvent& event)
{
    switch (event.type)
    {
    case GE_GRENADE_EXPLODE:
    {
        // Without a blast it is something fragile that breaks.
        const auto* const blast = std::get_if<GameEvent::Blast>(&event.payload);
        if (blast && !m_explosion_flags.test(flExploding))
        {
            SetInitiator(blast->initiator);
            ExplodeParams(blast->position, blast->normal);
            Explode();
            m_fExplodeDuration = m_fExplodeDurationMax;
        }
        break;
    }
    }
}

void CExplosive::ExplodeParams(const Fvector& pos, const Fvector& dir)
{
    m_explosion_flags.set(flReadyToExplode, TRUE);
    m_vExplodePos = pos;
    m_vExplodePos.y += g_explosion->raised;
    m_vExplodeDir = dir;
}

void CExplosive::GenExplodeEvent(const Fvector& pos, const Fvector& normal)
{
    VERIFY(!m_explosion_flags.test(flExplodEventSent)); //! m_bExplodeEventSent
    VERIFY(0xffff != Initiator());

    Level().Post({ GE_GRENADE_EXPLODE, cast_game_object()->ID(), GameEvent::Blast{ Initiator(), pos, normal } });

    m_explosion_flags.set(flExplodEventSent, TRUE);
}

void CExplosive::FindNormal(Fvector& normal)
{
    collide::rq_result RQ;

    Fvector pos, dir;
    dir.set(0, -1.f, 0);
    cast_game_object()->Center(pos);

    BOOL result = Level().ObjectSpace.RayPick(pos, dir, cast_game_object()->Radius(), collide::rqtBoth, RQ, nullptr);
    if (!result || RQ.O)
    {
        normal.set(0, 1, 0);
        //если лежим на статике
        //найти треугольник и вычислить нормаль по нему
    }
    else
    {
        Fvector* pVerts = Level().ObjectSpace.GetStaticVerts();
        CDB::TRI* pTri = Level().ObjectSpace.GetStaticTris() + RQ.element;
        normal.mknormal(pVerts[pTri->verts[0]], pVerts[pTri->verts[1]], pVerts[pTri->verts[2]]);
    }
}

void CExplosive::StartLight()
{
    VERIFY(!physics_world()->Processing());
    if (m_fLightTime > 0)
    {
        //		VERIFY					(!m_pLight);
        LightCreate();

        const float share = g_accessibility.flash();
        m_pLight->set_color(m_LightColor.r * share, m_LightColor.g * share, m_LightColor.b * share);
        m_pLight->set_range(m_fLightRange);
        m_pLight->set_position(m_vExplodePos);
        m_pLight->set_active(true);
    }
}
void CExplosive::StopLight()
{
    if (m_pLight)
    {
        VERIFY(!physics_world()->Processing());
        m_pLight->set_active(false);
        LightDestroy();
    }
}

combat::BlastSource CExplosive::ExplosionSource()
{
    return combat::BlastSource::box(m_vExplodePos, Fvector(m_vExplodeSize).mul(0.5f));
}

void CExplosive::StrikeByWave(CPhysicsShellHolder& object, const CBlastWave::Victim& victim)
{
    if (object.getDestroy() || !object.Visual())
        return;
    const float power = m_fBlastHit * victim.share;
    const float impulse = m_fBlastHitImpulse * victim.share;
    if (impulse <= .001f && power <= .001f)
        return;

    // Away from the blast, and thrown up by up_throw_factor of it.
    Fvector middle;
    object.Center(middle);
    Fvector direction;
    direction.sub(middle, m_vExplodePos).normalize_safe();
    direction.y += m_fUpThrowFactor;
    if (direction.magnitude() <= EPS_L)
        direction.set(0.f, 1.f, 0.f);
    direction.normalize();

    // The wave takes the whole object: the place of the hit is its middle, in the space of the root bone.
    Fmatrix root = object.XFORM();
    u16 root_bone = 0; // not the first one of what has come off a body
    if (IKinematics* skeleton = object.Visual()->dcast_PKinematics())
    {
        root_bone = skeleton->LL_GetBoneRoot();
        root.mulB_43(skeleton->LL_GetTransform(root_bone));
    }
    Fvector place;
    Fmatrix().invert(root).transform_tiny(place, middle);
    // The physics takes the origin of a bone for a place nobody has named (CPHShell::ExplosionHit).
    if (place.magnitude() <= EPS_L)
        place.set(0.f, 2.f * EPS_L, 0.f);

    SHit hit;
    hit.whoID = Initiator();
    hit.weaponID = cast_game_object()->ID();
    hit.dir = direction;
    hit.power = power;
    hit.p_in_bone_space = place;
    hit.impulse = impulse;
    hit.hit_type = m_eHitTypeBlast;
    hit.boneID = root_bone;
    Level().Post(GameEvent::Hit(object.ID(), hit));
}

void CExplosive::GetExplosionBox(Fvector& size) { size.set(m_vExplodeSize); }
void CExplosive::SetExplosionSize(const Fvector& thing) { m_vExplodeSize.mul(thing, g_explosion->size_in_things); }
void CExplosive::ActivateExplosionBox(const Fvector& size, Fvector& in_out_pos)
{
    ActivateShapeExplosive(*smart_cast<CPhysicsShellHolder*>(cast_game_object()), size, in_out_pos);
}
u16 CExplosive::Initiator()
{
    u16 initiator = CurrentParentID();
    if (initiator == u16(-1))
        initiator = cast_game_object()->ID();
    return initiator;
}

void CExplosive::UpdateExplosionParticles()
{
    if (!m_bDynamicParticles || !m_pExpParticle || !m_pExpParticle->IsPlaying())
        return;
    CGameObject* GO = cast_game_object();
    if (!GO)
        return;

    Fmatrix ParticleMatrix = m_pExpParticle->XFORM();
    Fvector Vel;
    Vel.sub(GO->Position(), ParticleMatrix.c).div(std::max(Device.fTimeDelta, EPS_S));
    ParticleMatrix.c.set(GO->Position());
    m_pExpParticle->UpdateParent(ParticleMatrix, Vel);
}

bool CExplosive::Useful() const { return m_explosion_flags.flags == 0; }
