// Level_Bullet_Manager.cpp:	для обеспечения полета пули по траектории
//								все пули и осколки передаются сюда
//								(для просчета столкновений и их визуализации)
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "Level_Bullet_Manager.h"
#include "da_ai.h"
#include "Entity.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "Level.h"
#include "GamePersistent.h"
#include "game_cl_base.h"
#include "xrMessages.h"
#include "Include/xrRender/Kinematics.h"
#include "Actor.h"
#include "ai/stalker/ai_stalker.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/xr_collide_form.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "da_water_impact.h"
#include "da_ice_game.h"
#include "xrEngine/da_ice.h"
#include "xrEngine/da_climate.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"

extern int ps_r__WallmarksOnSkeleton;

#ifdef DEBUG
xr_vector<Fvector> g_hit[3];
#endif

namespace
{
// A bullet leaves its shooter alone until it has flown this far or has bounced.
constexpr float parent_ignore_distance = 3.f;
// A flight that goes on from a surface looks for the next one behind this, so that it does not meet the same again.
constexpr float contact_skin = 1e-3f;
// How far behind a face of the level its solid may end.
constexpr float solid_reach = 100.f;

Fvector along(const Fvector& from, const Fvector& direction, float distance)
{
    return Fvector().mad(from, direction, distance);
}

combat::Surface surface_of(u16 material)
{
    combat::Surface surface;
    if (const SGameMtl* mtl = GMLib.GetMaterialByIdx(material))
    {
        surface.resistance = mtl->fShootFactor;
        surface.density = mtl->fDensityFactor;
        surface.bounces = !mtl->Flags.test(SGameMtl::flNoRicoshet);
    }
    return surface;
}

// The ground's own material, or the season's ice over the water where it holds (da_ice_game.h).
u16 level_material(int triangle, const Fvector& point)
{
    return da_ice_bullet_material(u16(Level().ObjectSpace.GetStaticTris()[triangle].material), point);
}

Fvector level_normal(int triangle)
{
    const CDB::TRI& tri = Level().ObjectSpace.GetStaticTris()[triangle];
    const Fvector* verts = Level().ObjectSpace.GetStaticVerts();
    return Fvector().mknormal(verts[tri.verts[0]], verts[tri.verts[1]], verts[tri.verts[2]]);
}
} // namespace

// The first look at an object: whether the bullet may strike it at all. Somebody whose sphere the line crosses is noted for
// FlownPast on the way.
bool CBulletManager::MayStrike(const collide::ray_defs& rd, IGameObject* object, LPVOID params)
{
    const SObjectQuery& query = *static_cast<SObjectQuery*>(params);
    const SBullet& bullet = query.bullet;
    if (object->ID() == bullet.shot.parent_id || object->ID() == bullet.shot.weapon_id)
        return bullet.bounced || bullet.fly_dist >= parent_ignore_distance;

    const CEntity* entity = smart_cast<const CEntity*>(object);
    if (!entity || !entity->g_Alive())
        return true;
    const bool actor = smart_cast<const CActor*>(entity) != nullptr;
    if (!actor && !smart_cast<const CAI_Stalker*>(entity))
        return true;
    const ICollisionForm* form = object->GetCForm();
    if (!form || form->Type() != cftObject)
        return true;

    Fsphere sphere = form->getSphere();
    object->XFORM().transform_tiny(sphere.P);
    float distance = rd.range;
    if (sphere.intersect_full(rd.start, rd.dir, distance) == Fsphere::rpNone)
        return false;

    if (query.passed && query.passed->count < std::size(query.passed->people))
        query.passed->people[query.passed->count++] = { object->ID(), actor, distance };
    if (!actor)
        return true;

    const float far_share = _min(1.f, (bullet.fly_dist + distance) / query.manager.m_fHPMaxDist);
    return bullet.luck <= bullet.near_chance + (bullet.far_chance - bullet.near_chance) * far_share;
}

// The parts the line crosses come nearest first; a part the bullet begins in or has struck already is none.
bool CBulletManager::TakeObject(collide::rq_result& result, LPVOID params)
{
    SObjectQuery& query = *static_cast<SObjectQuery*>(params);
    if (result.range <= EPS)
        return true;
    if (result.O->ID() == query.bullet.struck_object && u32(result.element) < 64 &&
        (query.bullet.struck_parts >> result.element & 1))
        return true;
    query.contact = { result.O, result.element, result.range };
    return false;
}

bool CBulletManager::NearestObject(const SBullet& bullet, const Fvector& start, const Fvector& direction, float range,
    SPassedList* passed, SContact& contact)
{
    if (range <= EPS)
        return false;
    SObjectQuery query{ *this, bullet, passed, {} };
    const collide::ray_defs rd(start, direction, range, CDB::OPT_FULL_TEST, collide::rqtObject);
    Level().ObjectSpace.RayQuery(m_rq_results, rd, TakeObject, &query, MayStrike, nullptr);
    if (!query.contact.object)
        return false;
    contact = query.contact;
    return true;
}

bool CBulletManager::FirstContact(SBullet& bullet, const combat::Chord& chord, SContact& contact)
{
    const float skin = bullet.time == 0.f && bullet.fly_dist > 0.f ? contact_skin : 0.f;
    const Fvector start = along(chord.from, chord.direction, skin);
    float range = chord.length - skin;
    if (range <= EPS)
        return false;

    bool met = false;
    m_collider.ray_query(CDB::OPT_ONLYNEAREST, Level().ObjectSpace.GetStaticModel(), start, chord.direction, range);
    if (m_collider.r_count())
    {
        met = true;
        range = m_collider.r_begin()->range;
        contact = { nullptr, m_collider.r_begin()->id, range };
    }

    SPassedList passed;
    met |= NearestObject(bullet, start, chord.direction, range, &passed, contact);
    FlownPast(bullet, start, chord.direction, passed, met ? &contact : nullptr);
    contact.distance += skin;

#ifdef DEBUG
    extern BOOL g_bDrawBulletHit;
    if (g_bDrawBulletHit)
    {
        m_next_bullet_points.push_back(chord.from);
        m_next_bullet_points.push_back(along(chord.from, chord.direction, met ? contact.distance : chord.length));
    }
#endif
    return met;
}

// The people the bullet flew past hear it, and the people of the AI duck: whoever stands before the thing it struck, once.
void CBulletManager::FlownPast(SBullet& bullet, const Fvector& start, const Fvector& direction, const SPassedList& passed,
    const SContact* struck)
{
    for (u32 i = 0; i < passed.count; ++i)
    {
        const SPassed& person = passed.people[i];
        if (struck && (person.distance > struck->distance || (struck->object && struck->object->ID() == person.id)))
            continue;
        if (std::find(std::begin(bullet.missed), std::end(bullet.missed), person.id) != std::end(bullet.missed))
            continue;
        bullet.missed[bullet.missed_next] = person.id;
        bullet.missed_next = u8((bullet.missed_next + 1) % std::size(bullet.missed));

        const Fvector point = along(start, direction, person.distance);
        // One whine a bullet is enough for the others; the actor always hears his.
        if (person.actor || !bullet.whined)
            m_Whines.push_back(
                { point, bullet.shot.volley, bullet.shot.parent_id, person.id, bullet.shot.hit_type });
        bullet.whined = true;
        da_ai_sense_queue_near_miss(bullet.shot.parent_id, person.id, point, direction);
    }
}

CBulletManager::SImpact& CBulletManager::AddImpact(const SBullet& bullet, const Fvector& from, const Fvector& direction,
    const Fvector& point, const Fvector& normal, u16 object_id, int element, u16 material, combat::Outcome outcome)
{
    // The hit is as strong as the bullet is still fast.
    const float power = bullet.shot.power * bullet.speed / bullet.max_speed;
    return m_Impacts.emplace_back(SImpact{ bullet.shot, from, direction, point, normal, power, 0.f,
        bullet.bullet.armor_piercing, element, object_id, material, outcome });
}

bool CBulletManager::StrikeObject(SBullet& bullet, const combat::Chord& chord, const SContact& contact)
{
    const Fvector direction = chord.direction;
    const Fvector point = along(chord.from, direction, contact.distance);
    const u16 id = contact.object->ID(), part = u16(contact.element);

    if (bullet.struck_object != id)
    {
        bullet.struck_object = id;
        bullet.struck_parts = 0;
    }
    if (part < 64)
        bullet.struck_parts |= u64(1) << part;

    IKinematics* kinematics = smart_cast<IKinematics*>(contact.object->Visual());
    if (!kinematics)
    {
        Restart(bullet, point, direction, bullet.speed);
        return true;
    }

    const u16 material = kinematics->LL_GetData(part).game_mtl_idx;
    const combat::Surface surface = surface_of(material);
    Fvector normal;
    CCF_Skeleton* form = smart_cast<CCF_Skeleton*>(contact.object->GetCForm());
    if (!form || !form->_ElementNormal(part, point, normal))
        normal.invert(direction);

    const combat::Strike strike = combat::strike(bullet.bullet, direction, bullet.speed, normal, surface,
        { m_fCollisionEnergyMin, m_fCollisionEnergyMax }, bullet.random);
    SImpact& impact = AddImpact(bullet, chord.from, direction, point, normal, id, part, material, strike.outcome);
    // The push is what the bullet has lost.
    impact.impulse = bullet.shot.impulse * (bullet.speed - strike.speed) / bullet.max_speed;
    if (strike.outcome == combat::Outcome::stopped)
        return false;

    Fvector away = strike.direction;
    if (strike.outcome == combat::Outcome::bounced)
    {
        bullet.bounced = true;
        bullet.bullet.may_bounce = false;
    }
    else if (strike.speed < bullet.speed)
        away = combat::bend(direction, bullet.speed, strike.speed, bullet.random);
    bullet.bullet.armor_piercing = strike.armor_piercing;
    Restart(bullet, point, away, strike.speed);
    return true;
}

const combat::Face* CBulletManager::SolidBehind(
    const SBullet& bullet, const Fvector& point, const Fvector& direction, int triangle, bool& stops)
{
    stops = false;
    const float reach = _min(bullet.max_dist - bullet.fly_dist, solid_reach);
    m_collider.ray_query(CDB::OPT_FULL_TEST, Level().ObjectSpace.GetStaticModel(),
        along(point, direction, -combat::one_place), direction, reach + combat::one_place);

    // The back of a sheet may answer a hair before its front.
    m_faces.clear();
    for (size_t i = 0; i < m_collider.r_count(); ++i)
    {
        const CDB::RESULT& face = m_collider.r_begin()[i];
        const float distance = face.range - combat::one_place;
        if (face.id != triangle && distance > -contact_skin)
            m_faces.push_back({ distance, face.id, level_normal(face.id).dotproduct(direction) < 0.f });
    }
    std::sort(m_faces.begin(), m_faces.end(), [](const combat::Face& a, const combat::Face& b) {
        return a.distance < b.distance || (a.distance == b.distance && a.triangle < b.triangle);
    });

    const int exit = combat::solid_exit(m_faces.data(), int(m_faces.size()));
    if (exit < 0 || m_faces[exit].distance < combat::one_place)
        return nullptr;

    // A solid with a body in it is a room, and what the bullet struck is the wall's skin.
    SContact inside;
    if (NearestObject(bullet, along(point, direction, contact_skin), direction, m_faces[exit].distance - contact_skin,
            nullptr, inside))
        return nullptr;

    for (int i = 0; i < exit && !stops; ++i)
    {
        const combat::Surface surface = surface_of(level_material(m_faces[i].triangle, point));
        stops = m_faces[i].entering && !surface.open() &&
            combat::face_share(bullet.bullet.armor_piercing, surface.resistance) <= 0.f;
    }
    return &m_faces[exit];
}

bool CBulletManager::StrikeLevel(SBullet& bullet, const combat::Chord& chord, const SContact& contact, float& left)
{
    const Fvector direction = chord.direction;
    const Fvector point = along(chord.from, direction, contact.distance);
    const u16 material = level_material(contact.element, point);
    const combat::Surface surface = surface_of(material);
    Fvector normal = level_normal(contact.element);
    const bool front = normal.dotproduct(direction) < 0.f;
    bullet.water = 0.f;
    // A back met from outside is the other side of a sheet.
    if (!front)
        normal.invert();

    const float before = bullet.speed;
    combat::Strike strike = combat::strike(bullet.bullet, direction, before, normal, surface,
        { m_fCollisionEnergyMin, m_fCollisionEnergyMax }, bullet.random);
    AddImpact(bullet, chord.from, direction, point, normal, u16(-1), contact.element, material, strike.outcome);

    if (strike.outcome == combat::Outcome::stopped)
        return false;
    if (strike.outcome == combat::Outcome::bounced)
    {
        bullet.bounced = true;
        bullet.bullet.may_bounce = false;
        Restart(bullet, point, strike.direction, strike.speed);
        return true;
    }

    Fvector exit_point = point;
    const SGameMtl* mtl = GMLib.GetMaterialByIdx(material);
    if (mtl && mtl->Flags.test(SGameMtl::flLiquid))
        // Water holds the bullet up to whatever comes next, the bed or the air.
        bullet.water = front ? surface.density : 0.f;
    else if (surface.density > EPS || !surface.open())
    {
        bool stops = false;
        const combat::Face* exit = front ? SolidBehind(bullet, point, direction, contact.element, stops) : nullptr;
        if (stops)
            return false;
        if (exit)
        {
            const float inside = strike.speed;
            exit_point = along(point, direction, exit->distance);
            const u16 last = level_material(exit->triangle, exit_point);
            strike = combat::leave(bullet.bullet, strike, surface.density, exit->distance, surface_of(last));
            if (strike.outcome == combat::Outcome::stopped)
                return false;
            AddImpact(bullet, point, direction, exit_point, level_normal(exit->triangle), u16(-1), exit->triangle, last,
                strike.outcome);
            bullet.fly_dist += exit->distance;
            left = _max(0.f, left - 2.f * exit->distance / (inside + strike.speed));
        }
        else
            strike.speed = _max(0.f, strike.speed - surface.density * combat::open_sheet);
    }

    bullet.bullet.armor_piercing = strike.armor_piercing;
    Restart(bullet, exit_point,
        surface.open() || bullet.bullet.beam ? direction :
        combat::bend(direction, before, strike.speed, bullet.random),
        strike.speed);
    return true;
}

void CBulletManager::PlayExplodePS(const Fmatrix& xf)
{
    if (m_ExplodeParticles.empty())
        return;

    shared_str const& ps_name = m_ExplodeParticles[Random.randI(0, m_ExplodeParticles.size())];
    CParticlesObject* const ps = CParticlesObject::Create(ps_name.c_str(), TRUE);
    ps->UpdateParent(xf, zero_vel);
    GamePersistent().ps_schedule_play(ps);
}

void CBulletManager::PlaySoundAt(ref_sound sound, u16 parent_id, const Fvector& point, float loudness)
{
    sound.play_at_pos(Level().Objects.net_Find(parent_id), point);
    if (loudness != 1.f)
        sound.set_volume(loudness);
}

void CBulletManager::PlayRicochetSound(const SImpact& impact, float loudness)
{
    if (m_RicochetSounds.empty() || impact.shot.hit_type != ALife::eHitTypeFireWound)
        return;
    PlaySoundAt(
        m_RicochetSounds[Random.randI(0, m_RicochetSounds.size())], impact.shot.parent_id, impact.point, loudness);
}

void CBulletManager::FireShotmark(
    const SImpact& impact, IGameObject* object, const combat::ImpactShow& show, bool ShowMark /*= true*/)
{
    const SShot& shot = impact.shot;
    const Fvector& vEnd = impact.point;
    const u16 target_material = impact.material;
    SGameMtlPair* mtl_pair = GMLib.GetMaterialPairByIndices(shot.material_idx, target_material);

    // A static hit inside a procedural puddle is a WATER hit: the response is rerouted to
    // the game's own bullet-x-water material pair (its sound, its splash particles, and no
    // bullet-hole decal - water pairs author none), plus an expanding ring ripple on the
    // puddle surface. The mask test replicates the shader, so this fires exactly where the
    // player sees water.
    if (!object && ShowMark)
    {
        const SGameMtl* tgt = GMLib.GetMaterialByIdx(target_material);
        const auto& wcfg = da_water_impact_cfg();
        if (tgt && !tgt->Flags.test(SGameMtl::flDynamic) && wcfg.enabled)
        {
            const env::WaterFrame& water = env::frame().water;
            // The season's ice: a bullet the ice stopped marks it with a star; one through ice too thin to stop it
            // holes it, and the water under it splashes without a ring (da_ice_game.h).
            const bool on_ice = da_ice_material() != u16(GAMEMTL_NONE_IDX) && target_material == da_ice_material();
            const bool through_ice = da_climate_enabled() && tgt->Flags.test(SGameMtl::flLiquid) && water.map->IceAt(vEnd) > 0.5f;
            if (on_ice || through_ice)
                da_ice_bullet_hit(vEnd, on_ice);
            // Water is water: the liquid material of a lake or a river as much as the rain
            // puddle - the same ring, the same splash pair.
            if (!on_ice && (tgt->Flags.test(SGameMtl::flLiquid) || water.PuddleAt(vEnd, impact.normal.y) > wcfg.mask_threshold))
            {
                static const u16 water_idx = GMLib.GetMaterialIdx(wcfg.material.c_str());
                if (water_idx != u16(GAMEMTL_NONE_IDX))
                    mtl_pair = GMLib.GetMaterialPairByIndices(shot.material_idx, water_idx);
                if (!through_ice && show.dust)
                    g_pGamePersistent->Environment().water.Ring(vEnd, wcfg.ring_radius_bullet);
            }
        }
    }

    Fvector particle_dir;

    if (object)
    {
        particle_dir = impact.direction;
        particle_dir.invert();

        // XXX: review
        // на текущем актере отметок не ставим
        if (Level().CurrentEntity() && Level().CurrentEntity()->ID() == object->ID())
            return;

        if (object->renderable_HUD())
            return;

        if (mtl_pair && !mtl_pair->CollideMarks->empty() && ShowMark && ps_r__WallmarksOnSkeleton)
        {
            //добавить отметку на материале
            // From where this step of the bullet starts: the drawn skin may lie in front of the shape it hit.
            GEnv.Render->add_SkeletonWallmark(&object->XFORM(), PKinematics(object->Visual()),
                &*mtl_pair->CollideMarks, impact.from, impact.direction, shot.wallmark_size);
        }
    }
    else
    {
        //вычислить нормаль к пораженной поверхности
        particle_dir = impact.normal;
        Fvector* pVerts = Level().ObjectSpace.GetStaticVerts();
        CDB::TRI* pTri = Level().ObjectSpace.GetStaticTris() + impact.element;

        if (mtl_pair && !mtl_pair->CollideMarks->empty() && ShowMark)
        {
            //добавить отметку на материале
            GEnv.Render->add_StaticWallmark(&*mtl_pair->CollideMarks, vEnd, shot.wallmark_size, pTri, pVerts);
        }
    }

    //проиграть звук
    if (show.loudness > 0.f && ShowMark && mtl_pair && !mtl_pair->CollideSounds.empty())
        PlaySoundAt(mtl_pair->CollideSounds[::Random.randI(0, mtl_pair->CollideSounds.size())], shot.parent_id, vEnd,
            show.loudness);

    if (!show.dust)
        return;

    LPCSTR ps_name = (!mtl_pair || mtl_pair->CollideParticles.empty()) ?
        nullptr :
        mtl_pair->CollideParticles[::Random.randI(0, mtl_pair->CollideParticles.size())].c_str();

    SGameMtl* tgt_mtl = GMLib.GetMaterialByIdx(target_material);
    BOOL bStatic = tgt_mtl && !tgt_mtl->Flags.test(SGameMtl::flDynamic);

    if ((ps_name && ShowMark) || (shot.explosive && bStatic))
    {
        VERIFY2((particle_dir.x * particle_dir.x + particle_dir.y * particle_dir.y + particle_dir.z * particle_dir.z) >
                flt_zero,
            make_string("[%f][%f][%f]", VPUSH(particle_dir)));
        Fmatrix pos;
        pos.k.normalize(particle_dir);
        Fvector::generate_orthonormal_basis(pos.k, pos.j, pos.i);
        pos.c.set(vEnd);
        if (ps_name && ShowMark)
        {
            //отыграть партиклы попадания в материал
            CParticlesObject* ps = CParticlesObject::Create(ps_name, TRUE);

            ps->UpdateParent(pos, zero_vel);
            GamePersistent().ps_schedule_play(ps);
        }

        if (shot.explosive && bStatic)
        {
            PlayExplodePS(pos);
        }
    }
}

void CBulletManager::ObjectHit(const SImpact& impact, IGameObject& object, const combat::ImpactShow& show)
{
    CEntity* entity = smart_cast<CEntity*>(&object);
    if (entity && !entity->in_solid_state())
        return;

    IKinematics* kinematics = smart_cast<IKinematics*>(object.Visual());
    if (!kinematics || impact.element >= int(kinematics->LL_BoneCount()))
        return;

    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object);
    FireShotmark(impact, &object, show, !monster || monster->need_shotmark());

    // The place of the hit in the space of the bone.
    VERIFY3(kinematics->LL_GetBoneVisible(u16(impact.element)), object.cNameVisual().c_str(),
        kinematics->LL_BoneName_dbg(u16(impact.element)));
    Fvector point;
    Fmatrix().invert(object.XFORM()).transform_tiny(point, impact.point);
    Fmatrix().invert(kinematics->LL_GetBoneInstance(u16(impact.element)).mTransform).transform_tiny(point);

    Fvector direction = impact.direction;
    SHit Hit = SHit(impact.power, direction, nullptr, u16(impact.element), point, impact.impulse,
        impact.shot.hit_type, impact.armor_piercing, impact.shot.aimed);
    Hit.GenHeader(GE_HIT, object.ID());
    Hit.whoID = impact.shot.parent_id;
    Hit.weaponID = impact.shot.weapon_id;
    Hit.BulletID = impact.shot.id;

    NET_Packet np;
    Hit.Write_Packet(np);
    CGameObject::u_EventSend(np);
}
