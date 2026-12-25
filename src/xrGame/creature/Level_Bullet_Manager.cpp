// Level_Bullet_Manager.cpp:	для обеспечения полета пули по траектории
//								все пули и осколки передаются сюда
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "object/Level.h"
#include "level/Level_Bullet_Manager.h"
#include "object/frame_systems.h"
#include "player/Actor.h"
#include "item/Weapon.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "level/da_ai.h"
#include "object/da_snow_deformers.h"
#include "xrEngine/Environment.h"

#include "xrUICore/UIQuads.h"
#include "level/Actor_Flags.h"
#include "base/Cartridge.h"
#include "item/InventoryOwner.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/Wind.h"
#include "xrEngine/Frame/WorkQueue.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/character_definitions.h"

#ifdef DEBUG
#include "object/debug_renderer.h"
#endif

float g_bullet_time_factor = 1.f;

namespace
{
// A bullet slower than this is one no more, m/s.
constexpr float slowest_bullet = 1.f;
// How many things one bullet may meet within a frame.
constexpr u32 contacts_per_frame = 32;
// So many bullets one thread flies as fast as many would. More are shared out in blocks.
constexpr size_t bullets_alone = 64;
constexpr size_t bullets_of_block = 16;
} // namespace

CBulletManager::CBulletManager()
#ifdef DEBUG
    : m_thread_id(std::this_thread::get_id())
#endif // #ifdef DEBUG
{
    m_Bullets.reserve(128);
    m_Impacts.reserve(128);
    m_tracer_pieces.reserve(128);
    m_next_tracer_pieces.reserve(128);
    m_seed = Random.next();
}

CBulletManager::~CBulletManager() { GameFrame::bullets.cancel<&CBulletManager::UpdateWorkload>(this); }

void CBulletManager::Load()
{
    char const* bullet_manager_sect = "bullet_manager";

    m_fTracerWidth = pSettings->r_float(bullet_manager_sect, "tracer_width");
    m_fTracerLengthMax = pSettings->r_float(bullet_manager_sect, "tracer_length_max");
    m_fTracerLengthMin = pSettings->r_float(bullet_manager_sect, "tracer_length_min");

    m_fGravityConst = pSettings->r_float(bullet_manager_sect, "gravity_const");
    m_fAirResistanceK = pSettings->r_float(bullet_manager_sect, "air_resistance_k");

    m_fCollisionEnergyMin = pSettings->r_float(bullet_manager_sect, "collision_energy_min");
    m_fCollisionEnergyMax = pSettings->r_float(bullet_manager_sect, "collision_energy_max");

    m_fHPMaxDist = pSettings->r_float(bullet_manager_sect, "hit_probability_max_dist");

    if (pSettings->line_exist(bullet_manager_sect, "bullet_velocity_time_factor"))
    {
        g_bullet_time_factor = pSettings->r_float(bullet_manager_sect, "bullet_velocity_time_factor");
    }

    LPCSTR whine_sounds = pSettings->r_string(bullet_manager_sect, "whine_sounds");
    int cnt = _GetItemCount(whine_sounds);
    m_WhineSounds.reserve(cnt);
    xr_string tmp;
    for (int k = 0; k < cnt; ++k)
    {
        m_WhineSounds.push_back(ref_sound());
        m_WhineSounds.back().create(_GetItem(whine_sounds, k, tmp), st_Effect, sg_SourceType);
    }

    // The configs of the game name none; a mod may bring its own list or an empty one.
    LPCSTR ricochet_sounds = READ_IF_EXISTS(pSettings, r_string, bullet_manager_sect, "ricochet_sounds",
        "dead_air_x64\\ricochet\\ricochet_1, dead_air_x64\\ricochet\\ricochet_2, dead_air_x64\\ricochet\\ricochet_3, "
        "dead_air_x64\\ricochet\\ricochet_4, dead_air_x64\\ricochet\\ricochet_5, dead_air_x64\\ricochet\\ricochet_6");
    cnt = ricochet_sounds ? _GetItemCount(ricochet_sounds) : 0;
    m_RicochetSounds.reserve(cnt);
    for (int k = 0; k < cnt; ++k)
        m_RicochetSounds.emplace_back().create(_GetItem(ricochet_sounds, k, tmp), st_Effect, sg_SourceType);

    LPCSTR explode_particles = pSettings->r_string(bullet_manager_sect, "explode_particles");
    cnt = _GetItemCount(explode_particles);
    m_ExplodeParticles.reserve(cnt);
    for (int k = 0; k < cnt; ++k)
        m_ExplodeParticles.push_back(_GetItem(explode_particles, k, tmp));
}

void CBulletManager::Clear()
{
    m_Bullets.clear();
    m_Impacts.clear();
    m_Whines.clear();
    m_tracer_pieces.clear();
    m_next_tracer_pieces.clear();
    m_tracers_ready = false;
}

CBulletManager::SLaunch CBulletManager::Prepare(const SVolley& volley)
{
    // Always called in Primary thread
    VERIFY(m_thread_id == std::this_thread::get_id());
    VERIFY(u16(-1) != volley.cartridge.bullet_material_idx);
    VERIFY(volley.speed > 0.f);

    const CCartridge& cartridge = volley.cartridge;
    SLaunch launch;
    SBullet& bullet = launch.bullet;

    SShot& shot = bullet.shot;
    shot.volley = m_next_id + 1;
    shot.parent_id = volley.parent_id;
    shot.weapon_id = volley.weapon_id;
    shot.material_idx = cartridge.bullet_material_idx;
    shot.color_id = cartridge.param_s.u8ColorID;
    // A belt of one tracer to four plain rounds shows every fifth.
    shot.tracer = cartridge.m_flags.test(CCartridge::cfTracer) &&
        (!cartridge.m_flags.test(CCartridge::cf4to1Tracer) || volley.number % 5 == 0);
    shot.explosive = cartridge.m_flags.test(CCartridge::cfExplosive);
    shot.hit_type = volley.hit_type;
    shot.power = volley.power * cartridge.param_s.kHit;
    shot.impulse = volley.impulse * cartridge.param_s.kImpulse;
    shot.wallmark_size = cartridge.param_s.fWallmarkSize;

    bullet.bullet.armor_piercing = cartridge.param_s.kAP;
    bullet.bullet.beam = cartridge.m_flags.test(CCartridge::cfMagneticBeam);
    bullet.bullet.beam_wear = cartridge.param_s.kAirRes * volley.air_resistance;
    bullet.bullet.may_bounce = cartridge.m_flags.test(CCartridge::cfRicochet);

    bullet.late = volley.late;
    bullet.position = bullet.tracer_start = volley.position;
    bullet.max_speed = volley.speed;
    bullet.max_dist = volley.max_dist * cartridge.param_s.kDist;

    // The wind this shot drifts by, decided at the muzzle: the air of the shooter's spot at chest height. Sheltered means
    // no drift, exactly as the grenade thrown from the same spot.
    bullet.flight.wind = env::frame().AirAt(volley.position, 1.5f);
    bullet.flight.gravity = m_fGravityConst;
    bullet.flight.drag = m_fAirResistanceK;

    // The chance of a bullet to hit the actor falls from the muzzle to hit_probability_max_dist, down to the weapon's own
    // for the difficulty; a shot of no weapon has the actor's at any distance.
    if (g_actor)
    {
        const CAI_Stalker* stalker = smart_cast<const CAI_Stalker*>(Level().Objects.net_Find(volley.parent_id));
        const CWeapon* weapon = smart_cast<const CWeapon*>(Level().Objects.net_Find(volley.weapon_id));
        const float skill = stalker ? stalker->Character().hit_probability_factor : 1.f;
        bullet.far_chance = skill * (weapon ? weapon->hit_probability() : g_actor->HitProbability());
        bullet.near_chance = weapon ? skill : bullet.far_chance;
    }

    // Near the camera alone: it is a detail of metres.
    if (volley.position.distance_to_sqr(Device.vCameraPosition) < 50.f * 50.f)
        launch.shiver = std::min(volley.max_dist, volley.shiver);
    return launch;
}

Fvector CBulletManager::Launch(const SLaunch& launch, const Fvector& direction, bool aimed)
{
    VERIFY(direction.magnitude() > 0.f);
    SBullet& bullet = m_Bullets.emplace_back(launch.bullet);
    bullet.shot.id = ++m_next_id;
    bullet.shot.aimed = aimed;
    bullet.random = RandomStream(m_seed, bullet.shot.id);
    bullet.luck = bullet.random.unit();
    Restart(bullet, bullet.position, Fvector().normalize(direction), bullet.max_speed);
    return bullet.direction;
}

void CBulletManager::ShiverPlants(const SLaunch& launch, const Fvector& ways)
{
    if (launch.shiver > 0.f && ways.magnitude() > EPS)
        env::services().wind.Shot(
            launch.bullet.position, Fvector().normalize(ways), launch.shiver, 0.5f);
}

void CBulletManager::Restart(SBullet& bullet, const Fvector& position, const Fvector& direction, float speed)
{
    bullet.flight.origin = position;
    bullet.flight.velocity.mul(direction, speed);
    bullet.time = 0.f;
    bullet.position = position;
    bullet.direction = direction;
    bullet.speed = speed;
}

bool CBulletManager::Fly(SLane& lane, SBullet& bullet, float dt) const
{
    const Fbox& box = Level().ObjectSpace.GetBoundingVolume();
    bullet.tracer_start = bullet.position;
    float left = dt + bullet.late * g_bullet_time_factor;
    bullet.late = 0.f;

    for (u32 contacts = 0; contacts < contacts_per_frame;)
    {
        const float reach = bullet.max_dist - bullet.fly_dist;
        if (bullet.speed < slowest_bullet || reach <= EPS)
            return false;
        if (left <= EPS)
            return true;

        const combat::Chord chord = combat::chord(bullet.flight, bullet.time, bullet.time + left, reach);
        bullet.direction = chord.direction;

        SContact contact;
        if (FirstContact(lane, bullet, chord, contact))
        {
            ++contacts;
            const float moment = chord.time_at(contact.distance);
            left -= moment - chord.begin;
            bullet.fly_dist += contact.distance;
            bullet.speed = bullet.flight.velocity_at(moment).magnitude() -
                bullet.water * (bullet.fly_dist - bullet.water_from);
            bullet.water_from = bullet.fly_dist;
            if (bullet.speed < slowest_bullet)
                return false;
            if (!(contact.object ? StrikeObject(lane, bullet, chord, contact) :
                                   StrikeLevel(lane, bullet, chord, contact, left)))
                return false;
            continue;
        }

        const Fvector velocity = bullet.flight.velocity_at(chord.end);
        left -= chord.end - chord.begin;
        bullet.time = chord.end;
        bullet.fly_dist += chord.length;
        bullet.position.mad(chord.from, chord.direction, chord.length);
        bullet.speed = velocity.magnitude();
        bullet.direction.normalize_safe(velocity);

        // There is no roof over a level.
        const Fvector& p = bullet.position;
        if (p.x < box.vMin.x || p.x > box.vMax.x || p.y < box.vMin.y || p.z < box.vMin.z || p.z > box.vMax.z)
            return false;
    }
    return false;
}

void CBulletManager::UpdateWorkload()
{
    const float dt = Device.fTimeDelta * g_bullet_time_factor;
    if (dt <= 0.f)
        return;

    const size_t count = m_Bullets.size();
    const size_t in_lane = count > bullets_alone ? bullets_of_block : bullets_alone;
    const size_t lanes = (count + in_lane - 1) / in_lane;
    while (m_lanes.size() < lanes)
        m_lanes.emplace_back();
    xray::frame::WorkQueue::ForEachPart("bullets", lanes, [&](const size_t index) {
        SLane& lane = m_lanes[index];
        for (size_t i = index * in_lane, end = std::min(count, i + in_lane); i < end; ++i)
        {
            SBullet& bullet = m_Bullets[i];
            bullet.ended = !Fly(lane, bullet, dt);
            if (!bullet.ended && bullet.shot.tracer)
                lane.tracers.push_back(
                    { bullet.position, bullet.tracer_start, bullet.speed, bullet.shot.parent_id, bullet.shot.color_id });
        }
    });

    const auto take = [](auto& to, auto& from) {
        to.insert(to.end(), from.begin(), from.end());
        from.clear();
    };
    m_next_tracer_pieces.clear();
#ifdef DEBUG
    m_next_bullet_points.clear();
#endif
    for (size_t index = 0; index < lanes; ++index)
    {
        SLane& lane = m_lanes[index];
        take(m_Impacts, lane.impacts);
        take(m_next_tracer_pieces, lane.tracers);
#ifdef DEBUG
        take(m_next_bullet_points, lane.points);
#endif
        for (const SMiss& miss : lane.misses)
        {
            if (miss.whines)
                m_Whines.push_back(miss.whine);
            da_ai_sense_queue_near_miss(miss.whine.parent_id, miss.whine.person_id, miss.whine.point, miss.direction);
        }
        lane.misses.clear();
    }
    std::erase_if(m_Bullets, [](const SBullet& bullet) { return bullet.ended; });
    m_tracers_ready = true;
}

#ifdef DEBUG
BOOL g_bDrawBulletHit = FALSE;
#endif

static float SqrDistancePointToSegment(const Fvector& pt, const Fvector& orig, const Fvector& dir)
{
    Fvector diff;
    diff.sub(pt, orig);
    float fT = diff.dotproduct(dir);

    if (fT <= 0.0f)
    {
        fT = 0.0f;
    }
    else
    {
        float fSqrLen = dir.square_magnitude();
        if (fT >= fSqrLen)
        {
            fT = 1.0f;
            diff.sub(dir);
        }
        else
        {
            fT /= fSqrLen;
            diff.sub(Fvector().mul(dir, fT));
        }
    }

    return diff.square_magnitude();
}

void CBulletManager::Render()
{
#ifdef DEBUG
    if (g_bDrawBulletHit && !m_bullet_points.empty())
    {
        VERIFY(!(m_bullet_points.size() % 2));
        CDebugRenderer& renderer = Level().debug_renderer();
        Fmatrix sphere = Fmatrix().scale(.05f, .05f, .05f);
        BulletPoints::const_iterator i = m_bullet_points.begin();
        BulletPoints::const_iterator e = m_bullet_points.end();
        for (; i != e; i += 2)
        {
            sphere.c = *i;
            renderer.draw_ellipse(sphere, color_xrgb(255, 0, 0));

            renderer.draw_line(Fidentity, *i, *(i + 1), color_xrgb(0, 255, 0));

            sphere.c = *(i + 1);
            renderer.draw_ellipse(sphere, color_xrgb(255, 0, 0));
        }

        if (m_bullet_points.size() > 32768)
            m_bullet_points.clear();
    }
    else
        m_bullet_points.clear();

    // 0-рикошет
    // 1-застрявание пули в материале
    // 2-пробивание материала
    if (g_bDrawBulletHit)
    {
        extern xr_vector<Fvector> g_hit[];
        u32 C[3] = {0xffff0000, 0xff00ff00, 0xff0000ff};
        GEnv.DRender->CacheSetXformWorld(Fidentity);
        for (int i = 0; i < 3; ++i)
        {
            for (auto it = g_hit[i].begin(); it != g_hit[i].end(); ++it)
            {
                Level().debug_renderer().draw_aabb(*it, 0.01f, 0.01f, 0.01f, C[i]);
            }
        }
    }
#endif

    if (m_tracer_pieces.empty() || !psActorFlags.test(AF_USE_TRACERS))
        return;

    UIQuads quads;
    const u16 viewer = Level().CurrentViewEntity() ? Level().CurrentViewEntity()->ID() : u16(-1);
    for (const STracerPiece& piece : m_tracer_pieces)
    {
        Fvector const tracer = Fvector().sub(piece.head, piece.tail);
        float length = tracer.magnitude();
        Fvector const tracer_direction =
            length >= EPS_L ? Fvector(tracer).mul(1.f / length) : Fvector().set(0.f, 0.f, 1.f);

        if (length < m_fTracerLengthMin)
            continue;

        if (length > m_fTracerLengthMax)
            length = m_fTracerLengthMax;

        float width = m_fTracerWidth;
        float dist2segSqr = SqrDistancePointToSegment(Device.vCameraPosition, piece.head, tracer);
        //---------------------------------------------
        float MaxDistSqr = 1.0f;
        float MinDistSqr = 0.09f;
        if (dist2segSqr < MaxDistSqr)
        {
            if (dist2segSqr < MinDistSqr)
                dist2segSqr = MinDistSqr;

            width *= _sqrt(dist2segSqr / MaxDistSqr);
        }
        if (Device.vCameraPosition.distance_to_sqr(piece.head) < (length * length))
        {
            length = Device.vCameraPosition.distance_to(piece.head) - 0.3f;
        }

        Fvector center;
        center.mad(piece.head, tracer_direction, -length * .5f);
        tracers.Render(quads, piece.head, center, tracer_direction, length, width, piece.color_id, piece.speed,
            piece.parent_id == viewer);
    }

    GEnv.UIRender->SetWorld(Fidentity);
    quads.Draw(tracers.sh_Tracer, IUIRender::pttLIT);
}

void CBulletManager::CommitRenderSet() // @ the end of frame
{
    if (m_tracers_ready)
    {
        m_tracers_ready = false;
        m_tracer_pieces.swap(m_next_tracer_pieces);
#ifdef DEBUG
        m_bullet_points.insert(m_bullet_points.end(), m_next_bullet_points.begin(), m_next_bullet_points.end());
#endif
    }

    GameFrame::bullets.add<&CBulletManager::UpdateWorkload>(this);
}

void CBulletManager::CommitEvents() // @ the start of frame
{
    if (m_Impacts.size() > 1000)
        Msg("! too many bullets during single frame: %u", u32(m_Impacts.size()));

    m_shown.clear();
    for (const SWhine& whine : m_Whines)
        m_shown.push_back({ whine.point, whine.volley, 0, whine.person_id });
    const combat::ImpactShow* show = m_show.arrange(m_shown).data();
    for (const SWhine& whine : m_Whines)
    {
        const float loudness = show++->loudness;
        if (loudness > 0.f && !m_WhineSounds.empty() && whine.hit_type == ALife::eHitTypeFireWound)
            PlaySoundAt(m_WhineSounds[m_whine_takes.next(u32(m_WhineSounds.size()))], whine.parent_id, whine.point,
                loudness);
    }
    m_Whines.clear();

    m_shown.clear();
    for (const SImpact& impact : m_Impacts)
    {
        const u32 matter = u32(impact.shot.material_idx) << 17 ^ u32(impact.material) << 1 ^
            u32(impact.outcome == combat::Outcome::bounced);
        m_shown.push_back({ impact.point, impact.shot.volley, matter, impact.object_id });
    }
    show = m_show.arrange(m_shown).data();
    for (const SImpact& impact : m_Impacts)
    {
        if (impact.outcome == combat::Outcome::bounced && show->loudness > 0.f)
            PlayRicochetSound(impact, show->loudness);

        if (impact.object_id == u16(-1))
        {
            FireShotmark(impact, nullptr, *show);
            // the channel it bored through the snow over the ground it struck
            da_snow_deform_bullet(impact.point, impact.direction, impact.shot.wallmark_size);
        }
        else if (IGameObject* object = Level().Objects.net_Find(impact.object_id))
            ObjectHit(impact, *object, *show);
        ++show;

#ifdef DEBUG
        extern xr_vector<Fvector> g_hit[];
        if (g_bDrawBulletHit)
            g_hit[u32(impact.outcome)].push_back(impact.point);
#endif
    }
    m_Impacts.clear();
}
