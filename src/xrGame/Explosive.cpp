// Explosive.cpp: интерфейс для взврывающихся объектов
//
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "da_gamepad_feedback.h"

#include "Explosive.h"

#include "xrPhysics/PhysicsShell.h"
#include "Entity.h"

#include "ParticlesObject.h"

//для вызова статических функций поражения осколками
#include "Weapon.h"

#include "Actor.h"
#include "ActorEffector.h"
#include "Level.h"
#include "Level_Bullet_Manager.h"
#include "xrMessages.h"
#include "xrMaterialSystem/GameMtlLib.h"

#ifdef DEBUG
#include "xrEngine/StatGraph.h"
#include "PHDebug.h"
#endif

#include "xrPhysics/MathUtils.h"

#include "xrPhysics/IActivationShape.h"
#include "xrPhysics/IPHWorld.h"
#include "game_base_space.h"
#include "xrEngine/profiler.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrCDB/xr_collide_defs.h"
#include "da_water_impact.h"
#include "da_ice_game.h"
#include "da_snow_deformers.h"
#include "xrEngine/da_particle_suppress.h"

#include "Include/xrRender/Kinematics.h"
#define EFFECTOR_RADIUS 30.f

CExplosive::CExplosive()
{
    m_fBlastHit = 50.0f;
    m_fBlastRadius = 10.0f;
    m_iFragsNum = 20;
    m_fFragsRadius = 30.0f;
    m_fFragHit = 50.0f;
    m_fUpThrowFactor = 0.f;

    m_eSoundExplode = ESoundTypes(SOUND_TYPE_WEAPON_SHOOTING);

    m_eHitTypeBlast = ALife::eHitTypeExplosion;
    m_eHitTypeFrag = ALife::eHitTypeFireWound;

    m_iCurrentParentID = 0xffff;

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

    fWallmarkSize = ini->r_float(section, "wm_size");
    R_ASSERT(fWallmarkSize > 0);

    m_sExplodeParticles = ini->r_string(section, "explode_particles");

    sscanf(ini->r_string(section, "light_color"), "%f,%f,%f", &m_LightColor.r, &m_LightColor.g, &m_LightColor.b);
    m_fLightRange = ini->r_float(section, "light_range");
    m_fLightTime = ini->r_float(section, "light_time");

    //трассы для разлета осколков
    m_fFragmentSpeed = ini->r_float(section, "fragment_speed");

	//Alundaio: LAYERED_SND_SHOOT
	m_layered_sounds.LoadSound(ini, section, "snd_explode", "sndExplode", false, m_eSoundExplode);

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
#ifdef DEBUG
    if (ph_dbg_draw_mask.test(phDbgDrawExplosions))
    {
        DBG_OpenCashedDraw();
        DBG_DrawPoint(pos, 0.3f, color_xrgb(255, 0, 0));
    }
#endif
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
    g_pGamePersistent->Environment().wind.Impulse(pos, m_fBlastRadius, 1.15f);
    // ...and through the snow: a blast near the ground blows a ragged hole down to the ground.
    da_snow_deform_crater(pos, m_fBlastRadius);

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
            env::Water& service = g_pGamePersistent->Environment().water;
            const env::WaterFrame& water = env::frame().water;
            const auto pick = [&](const Fvector& from, const Fvector& dir, float range, Fvector& hit, Fvector& hn,
                                  bool& liquid) {
                if (!Level().ObjectSpace.RayPick(from, dir, range, collide::rqtStatic, rq, nullptr))
                    return false;
                hit.mad(from, dir, rq.range);
                const Fvector* verts = Level().ObjectSpace.GetStaticVerts();
                const CDB::TRI& tri = Level().ObjectSpace.GetStaticTris()[rq.element];
                hn.mknormal(verts[tri.verts[0]], verts[tri.verts[1]], verts[tri.verts[2]]);
                const SGameMtl* m = GMLib.GetMaterialByIdx(u16(tri.material));
                liquid = m && m->Flags.test(SGameMtl::flLiquid);
                return true;
            };
            Fvector probe = pos;
            probe.y += 0.5f;
            Fvector gp, n, gp_d, n_d, gp_u, n_u;
            bool liq_d = false, liq_u = false, open_water = false, found = true;
            const bool has_d = pick(probe, down, 3.5f, gp_d, n_d, liq_d);
            const bool has_u = pick(pos, up, 3.5f, gp_u, n_u, liq_u);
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
            if (found && open_water && water.map->IceAt(gp) > 0.5f)
            {
                da_ice_blast(gp, m_fBlastRadius);
                found = water.map->IceAt(gp) <= 0.5f;
            }
            if (found)
            {
                const float mask = open_water ? 1.f : env::frame().PuddleAt(gp, n.y);
                if (mask > wcfg.mid_threshold)
                {
                    const float depth = open_water ? 1.f : mask * water.puddle_wet;
                    service.Ring(gp, std::max(m_fBlastRadius * wcfg.ring_radius_scale, 2.f));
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
        CCartridge cartridge;
        cartridge.param_s.kDist = 1.f;
        cartridge.param_s.kHit = 1.f;
        cartridge.param_s.kImpulse = 1.f;
        cartridge.param_s.kPierce = 1.f;
        cartridge.param_s.kAP = 1.f;
        cartridge.param_s.fWallmarkSize = fWallmarkSize;
        cartridge.bullet_material_idx = GMLib.GetMaterialIdx(WEAPON_MATERIAL_NAME);
        cartridge.m_flags.set(CCartridge::cfTracer, FALSE);

        const SVolley fragments{
            .position = pos,
            .cartridge = cartridge,
            .speed = m_fFragmentSpeed,
            .power = m_fFragHit,
            .impulse = m_fFragHitImpulse,
            .max_dist = m_fFragsRadius,
            .parent_id = Initiator(),
            .weapon_id = cast_game_object()->ID(),
            .hit_type = m_eHitTypeFrag,
        };
        Level().BulletManager().AddBullets(fragments, u32(m_iFragsNum), [](u32) { return Fvector().random_dir(); });
    }

    /////////////////////////////////
    //взрывная волна
    ////////////////////////////////
    //---------------------------------------------------------------------
    GetExplosionBox(m_vExplodeSize);
    START_PROFILE("explosive/activate explosion box")
    ActivateExplosionBox(m_vExplodeSize, m_vExplodePos);
    STOP_PROFILE
    m_wave.Start(*cast_game_object(), ExplosionSource(), m_fBlastRadius);
//---------------------------------------------------------------------
#ifdef DEBUG
    if (ph_dbg_draw_mask.test(phDbgDrawExplosions))
    {
        DBG_ClosedCashedDraw(100000);
    }
#endif
    //////////////////////////////////////////////////////////////////////////
    // Explode Effector	//////////////
    CGameObject* GO = smart_cast<CGameObject*>(Level().CurrentEntity());
    CActor* pActor = smart_cast<CActor*>(GO);
    if (pActor)
    {
        float dist_to_actor = pActor->Position().distance_to(pos);
        float max_dist = EFFECTOR_RADIUS;
        if (dist_to_actor < max_dist)
            AddEffector(pActor, effExplodeHit, effector.effect_sect_name, (max_dist - dist_to_actor) / max_dist);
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
        m_wave.Take([this](const CBlastWave::Victim& victim) { StrikeByWave(victim); });
        m_wave.LeaveMarks();
        //обновить подсветку взрыва
        if (m_pLight && m_pLight->get_active() && m_fLightTime > 0)
        {
            if (m_fExplodeDuration > (m_fExplodeDurationMax - m_fLightTime))
            {
                float scale = (m_fExplodeDuration - (m_fExplodeDurationMax - m_fLightTime)) / m_fLightTime;
                m_pLight->set_color(m_LightColor.r * scale, m_LightColor.g * scale, m_LightColor.b * scale);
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

void CExplosive::OnEvent(NET_Packet& P, u16 type)
{
    switch (type)
    {
    case GE_GRENADE_EXPLODE:
    {
        if (!m_explosion_flags.test(flExploding))
        {
            Fvector pos, normal;
            u16 parent_id;
            P.r_u16(parent_id);
            P.r_vec3(pos);
            P.r_vec3(normal);

            SetInitiator(parent_id);
            ExplodeParams(pos, normal);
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
    m_vExplodePos.y += 0.1f; // fake
    m_vExplodeDir = dir;
}

void CExplosive::GenExplodeEvent(const Fvector& pos, const Fvector& normal)
{
    VERIFY(!m_explosion_flags.test(flExplodEventSent)); //! m_bExplodeEventSent
    VERIFY(0xffff != Initiator());

    NET_Packet P;
    cast_game_object()->u_EventGen(P, GE_GRENADE_EXPLODE, cast_game_object()->ID());
    P.w_u16(Initiator());
    P.w_vec3(pos);
    P.w_vec3(normal);
    cast_game_object()->u_EventSend(P);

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

        m_pLight->set_color(m_LightColor.r, m_LightColor.g, m_LightColor.b);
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

void CExplosive::StrikeByWave(const CBlastWave::Victim& victim)
{
    CPhysicsShellHolder& object = *victim.object;
    if (object.getDestroy() || !object.Visual())
        return;
#ifdef DEBUG
    if (ph_dbg_draw_mask.test(phDbgDrawExplosions))
    {
        DBG_OpenCashedDraw();
        for (const Fvector& point : victim.body.points())
            DBG_DrawLine(m_vExplodePos, point, color_xrgb(0, 0, 255));
        DBG_ClosedCashedDraw(100000);
        Msg("damage effect of [%s] on [%s]: %f", cast_game_object()->cName().c_str(), object.cName().c_str(), victim.share);
    }
#endif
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
    if (IKinematics* skeleton = object.Visual()->dcast_PKinematics())
        root.mulB_43(skeleton->LL_GetTransform(0));
    Fvector place;
    Fmatrix().invert(root).transform_tiny(place, middle);
    // The physics takes the origin of a bone for a place nobody has named (CPHShell::ExplosionHit).
    if (place.magnitude() <= EPS_L)
        place.set(0.f, 2.f * EPS_L, 0.f);

    SHit hit;
    hit.GenHeader(GE_HIT, object.ID());
    hit.whoID = Initiator();
    hit.weaponID = cast_game_object()->ID();
    hit.dir = direction;
    hit.power = power;
    hit.p_in_bone_space = place;
    hit.impulse = impulse;
    hit.hit_type = m_eHitTypeBlast;
    hit.boneID = 0;
    NET_Packet packet;
    hit.Write_Packet(packet);
    cast_game_object()->u_EventSend(packet);
}

void CExplosive::GetExplosionBox(Fvector& size) { size.set(m_vExplodeSize); }
void CExplosive::SetExplosionSize(const Fvector& new_size) { m_vExplodeSize.set(new_size); }
void CExplosive::ActivateExplosionBox(const Fvector& size, Fvector& in_out_pos)
{
    CPhysicsShellHolder* self_obj = smart_cast<CPhysicsShellHolder*>(cast_game_object());
    CPhysicsShell* self_shell = self_obj->PPhysicsShell();
    if (self_shell && self_shell->isActive())
        self_shell->DisableCollision();
    ActivateShapeExplosive(self_obj, size, m_vExplodeSize, in_out_pos);
    if (self_shell && self_shell->isActive())
        self_shell->EnableCollision();
}
void CExplosive::net_Relcase(IGameObject* O)
{
    if (O->ID() == m_iCurrentParentID)
        m_iCurrentParentID = u16(-1);
    m_wave.Forget(O);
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
