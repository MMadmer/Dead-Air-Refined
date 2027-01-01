#include "StdAfx.h"
#include "place/CustomZone.h"

#include "player/Actor.h"
#include "item/Artefact.h"
#include "item/Bolt.h"
#include "place/BreakableObject.h"
#include "level/GamePersistent.h"
#include "base/Hit.h"
#include "base/ModEvents.h"
#include "base/clsid_game.h"
#include "object/Level.h"
#include "object/ParticlesObject.h"
#include "object/ParticlesPlayer.h"
#include "object/PhysicsShellHolder.h"
#include "object/entity_alive.h"
#include "object/script_game_object.h"
#include "base/section_defs.h"
#include "object/triggers/LevelTriggers.h"
#include "alife/life_view.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "player/zone_effector.h"

#include "Include/xrRender/Kinematics.h"
#include "xrEngine/xr_collide_form.h"
#include "xrPhysics/PhysicsShell.h"
#include "Common/math/Volume.h"
#include "object/Entity.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "object/ShootingObject.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "xrCDB/ICollisionForm.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\anomaly_contact.ltx
struct AnomalyContact
{
    float middle, bolt_shows, felt;

    void Read(const Tuning::Section& in)
    {
        in(middle, "middle");
        in(bolt_shows, "bolt_shows", 0.001f);
        in(felt, "felt");
    }
};
const Tuning::Table<AnomalyContact> g_anomaly_contact{"engine_anomaly_contact"};

const CCF_Shape& shape_of(const CCustomZone& zone) { return *static_cast<const CCF_Shape*>(zone.GetCForm()); }

void set_off(const shared_str& particles, const Fmatrix& place, const Fvector& velocity)
{
    CParticlesObject* effect = CParticlesObject::Create(particles.c_str(), TRUE);
    effect->UpdateParent(place, velocity);
    effect->Play(false);
}

void load_sound(ref_sound& sound, const shared_str& name)
{
    if (name.size())
        sound.create(name.c_str(), st_Effect, sg_SourceType);
}

const ModEvents::Event s_blowout{"anomaly_blowout"};
} // namespace

CCustomZone::CCustomZone(anomaly::Force force) : m_show(*this), m_kernel(make_kernel(force, *this)) {}

CCustomZone::~CCustomZone()
{
    m_entrance_sound.destroy();
    m_strike_sound.destroy();
    m_birth_sound.destroy();
}

void CCustomZone::Load(LPCSTR section)
{
    inherited::Load(section);

    m_kind = &def_of<anomaly::Archetype>(section);
    if (m_kind->force)
        m_kernel = make_kernel(*m_kind->force, *this);
    m_kernel->load(section);
    spatial.type |= STYPE_COLLIDEABLE | STYPE_SHAPE;

    load_sound(m_entrance_sound, m_kind->entrance_sound);
    load_sound(m_strike_sound, m_kind->strike_sound);
    if (m_kind->births)
        load_sound(m_birth_sound, m_kind->births->sound);
    if (m_kind->screen_effect.size())
    {
        m_screen_effect = std::make_unique<CZoneEffector>();
        m_screen_effect->Load(m_kind->screen_effect.c_str());
    }
}

bool CCustomZone::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return false;

    const CSE_ALifeCustomZone* said = smart_cast<CSE_ALifeCustomZone*>(DC);
    VERIFY(said);

    m_power = kind().power.value_or(said->m_maxPower);
    m_owner_id = said->m_owner_id;
    m_laid = m_owner_id != u32(-1);
    if (m_owner_id < ObjectTable::no_id)
        g_objects.watch(u16(m_owner_id), m_owner, MakeDelegate<&CCustomZone::OwnerGone>(this));
    else
        m_owner.clear();

    m_hours = { said->m_enabled_time * 1000, said->m_disabled_time * 1000, said->m_start_time_shift * 1000,
        Device.dwTimeGlobal };
    if (const CInifile* ini = spawn_ini(); ini && ini->line_exist("fast_mode", "always_fast"))
        m_always_near = ini->r_bool("fast_mode", "always_fast");

    setEnabled(TRUE);

    m_lived = Device.dwTimeGlobal;
    m_kernel->spawned();
    m_show.begin(kind());
    refresh_show();
    return true;
}

void CCustomZone::net_Destroy()
{
    m_kernel->leaving();
    release_contacts();
    m_show.end();
    if (m_screen_effect)
        m_screen_effect->Stop();
    m_owner.clear();

    inherited::net_Destroy();
}

void CCustomZone::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    output_packet.w_u8(u8(m_life.phase()));
}

// Whatever it was doing, one that is not disabled begins anew. One that is was so before: nothing goes out now.
void CCustomZone::load(IReader& input_packet)
{
    inherited::load(input_packet);
    if (Phase(input_packet.r_u8()) == Phase::Disabled)
        m_life.rest_in(Phase::Disabled);
    else
        m_life.enter(Phase::Idle, kind().lengths);
}

//////////////////////////////////////////////////////////////////////////
// Its life

void CCustomZone::UpdateCL()
{
    inherited::UpdateCL();
    if (m_near)
        live_on();
}

void CCustomZone::shedule_Update(u32 dt)
{
    m_stirred = std::exchange(m_called, false);
    if (IsEnabled())
    {
        attend(dt);
        if (m_life.phase() == Phase::Idle && m_kernel->wakes(m_stirred))
            go_on_to(Phase::Awaking);
        inherited::shedule_Update(dt);
    }
    m_kernel->think();

    const Fsphere& sphere = GetCForm()->getSphere();
    const float away = Device.vCameraPosition.distance_to(Middle()) - sphere.R;
    set_near(restless() && (m_always_near || away <= m_show.seen_from()));
    if (!m_near)
        live_on();

    follow_hours();
}

void CCustomZone::live_on()
{
    const u32 now = Device.dwTimeGlobal;
    live(now - std::exchange(m_lived, now));
}

void CCustomZone::live(u32 dt)
{
    const anomaly::Archetype& kind = this->kind();
    if (IsEnabled())
        wander(dt);

    const anomaly::Slice slice = m_life.run(dt, kind.lengths);
    m_steps.run(slice.till - slice.from);
    m_show.run(slice, living(), m_steps, dt);
    if (!IsEnabled())
        return;

    if (!Device.dwPrecacheFrame)
        m_kernel->run(slice, m_steps);
    const bool burst = slice.phase == Phase::Blowout && slice.has(kind.burst);
    if (burst)
        bear_artefact();
    update_screen_effect();

    if (slice.last)
        go_on_to(next_phase(slice.phase, m_stirred));
    // One that bursts once has no strength to gather.
    if (kind.once && slice.phase == Phase::Accumulate)
        ZoneDisable();

    // (Last: who hears it may do anything to the anomaly.)
    if (burst && s_blowout.heard() && !getDestroy())
        s_blowout.tell(lua_game_object());
}

anomaly::Living CCustomZone::living() const
{
    const anomaly::Phases now = only(m_life.phase());
    return { now, now };
}

// The word comes with the next round of messages: until then it lives on in the phase it is in.
void CCustomZone::change(Phase phase)
{
    m_asked = phase;
    Level().Post({ GE_ZONE_STATE_CHANGE, ID(), GameEvent::ZoneState{ u8(phase) } });
}

// Its own course gives way to what it was told: one that was put out does not go on with its next phase.
void CCustomZone::go_on_to(Phase phase)
{
    if (!m_asked)
        change(phase);
}

void CCustomZone::become(Phase phase)
{
    if (m_asked == phase)
        m_asked.reset();
    const Phase before = m_life.phase();
    if (phase == Phase::Disabled && before == phase)
        return;
    m_life.enter(phase, kind().lengths);
    m_kernel->changed(before, phase);

    const bool enabled = phase != Phase::Disabled;
    if (enabled == (before != Phase::Disabled))
        return;
    if (!enabled)
    {
        release_contacts();
        if (m_screen_effect)
            m_screen_effect->Stop();
    }
    turned(enabled);
    set_near(restless());
    refresh_show();
}

void CCustomZone::set_near(bool on)
{
    if (m_near == on)
        return;
    m_near = on;
    if (on)
        processing_activate();
    else
        processing_deactivate();
    refresh_show();
}

void CCustomZone::refresh_show() { m_show.run(m_life.here(), living(), m_steps, 0); }

void CCustomZone::follow_hours()
{
    const auto& [on, off, shift, since] = m_hours;
    if (!on || !off)
        return;
    const bool enabled = (Device.dwTimeGlobal - since + shift) % (on + off) < on;
    if (enabled && !IsEnabled())
        ZoneEnable();
    else if (!enabled && m_life.phase() == Phase::Idle)
        ZoneDisable();
}

bool CCustomZone::AlwaysTheCrow()
{
    const Phase phase = m_life.phase();
    const bool rests = phase == Phase::Idle || phase == Phase::Disabled;
    return !rests || (m_always_near && IsEnabled()) || inherited::AlwaysTheCrow();
}

void CCustomZone::update_screen_effect()
{
    const IGameObject* viewer = Level().CurrentEntity();
    if (!m_screen_effect || !viewer)
        return;
    // The middle of the body and not the camera.
    const Fvector body = Fvector().add(viewer->Position(), Fvector().set(0.f, g_anomaly_contact->middle, 0.f));
    float distance, radius;
    CalcDistanceTo(body, distance, radius);
    m_screen_effect->Update(distance, radius, GetHitType());
}

//////////////////////////////////////////////////////////////////////////
// Who is inside

bool CCustomZone::takes(IGameObject* thing)
{
    CGameObject* object = smart_cast<CGameObject*>(thing);
    if (!object || object == this || !m_kernel->takes(*object))
        return false;
    if (object->cast_custom_zone() || smart_cast<CBreakableObject*>(object) || !smart_cast<IKinematics*>(object->Visual()))
        return false;
    if (!object->IsVisibleForZones() || object->IsGhost())
        return false;
    return object->feel_touch_on_contact(this);
}

bool CCustomZone::feel_touch_on_contact(IGameObject* O)
{
    return (spatial.type & STYPE_VISIBLEFORAI) && inherited::feel_touch_on_contact(O);
}

void CCustomZone::entered(IGameObject* thing)
{
    CGameObject* object = smart_cast<CGameObject*>(thing);
    Contact contact;
    contact.object = object;
    contact.body = smart_cast<CPhysicsShellHolder*>(object);
    contact.creature = smart_cast<CEntityAlive*>(object);
    contact.small = object->Radius() < anomaly::g_rules->small_body;
    contact.dead = !contact.creature || !contact.creature->g_Alive();
    contact.dosed = Device.dwTimeGlobal;

    const anomaly::Archetype& kind = this->kind();
    contact.ignored = (contact.small ? kind.ignores_small : kind.ignores_big) ||
        (contact.dead ? kind.ignores_dead : kind.ignores_alive) ||
        (kind.ignores_artefacts && smart_cast<CArtefact*>(object));
    m_called |= !contact.ignored;

    enter(m_contacts.emplace_back(contact));
}

void CCustomZone::left(IGameObject* thing)
{
    const auto contact = std::ranges::find_if(m_contacts, [&](const Contact& known) { return known.object == thing; });
    if (contact == m_contacts.end())
        return;
    leave(*contact);
    m_contacts.erase(contact);
}

void CCustomZone::attend(u32 dt)
{
    LevelTriggers::look(*this);

    const anomaly::Archetype& kind = this->kind();
    for (Contact& contact : m_contacts)
    {
        contact.time += dt;
        if (!contact.creature || !contact.creature->g_Alive())
        {
            if (contact.time > (contact.small ? kind.answers_small_for : kind.answers_for))
                contact.ignored = true;
            if (contact.time > kind.marks_for)
                unmark(contact);
        }
        m_stirred |= !contact.ignored;
    }
}

void CCustomZone::release_contacts()
{
    for (Contact& contact : m_contacts)
        leave(contact);
    m_contacts.clear();
    m_called = false;
    stop_watching();
}

void CCustomZone::enter(Contact& contact)
{
    if (kind().blurs_far && contact.object == Level().CurrentEntity())
        GamePersistent().SetPickableEffectorDOF(true);
    m_kernel->entered(contact);
    show_entrance(contact);

    const shared_str& marks = kind().marks.of(contact.small);
    if (!marks.size())
        return;
    anomaly::unmark(*contact.object, marks);
    anomaly::mark(*contact.object, marks, ID());
    contact.marked = true;
}

void CCustomZone::leave(Contact& contact)
{
    m_kernel->left(contact);
    unmark(contact);
    if (kind().blurs_far && contact.object == Level().CurrentEntity())
        GamePersistent().SetPickableEffectorDOF(false);
}

void CCustomZone::unmark(Contact& contact)
{
    if (!contact.marked || (kind().marks_stay && !contact.object->cast_actor()))
        return;
    contact.marked = false;
    anomaly::unmark(*contact.object, kind().marks.of(contact.small));
}

void CCustomZone::show_entrance(Contact& contact)
{
    m_entrance_sound.play_at_pos(nullptr, contact.object->Position());

    const shared_str& particles = kind().entrance.of(contact.small);
    CParticlesPlayer* player = particles.size() ? smart_cast<CParticlesPlayer*>(contact.object) : nullptr;
    if (const u16 bone = player ? player->GetRandomBone() : BI_NONE; bone != BI_NONE)
    {
        // Along its way.
        Fvector velocity{};
        if (contact.body)
            contact.body->PHGetLinearVell(velocity);
        Fvector direction{ 0.f, 1.f, 0.f };
        if (!fis_zero(velocity.magnitude()))
            direction.normalize(velocity);
        Fmatrix place;
        player->MakeXFORM(contact.object, bone, direction, Fvector{}, place);
        set_off(particles, place, velocity);
    }

    if (kind().bolt_particles.size() && smart_cast<CBolt*>(contact.object))
        show_bolt();
}

// All over the balls of its shape, outward.
void CCustomZone::show_bolt()
{
    for (const Volume::Part& part : shape_of(*this).volume().parts())
    {
        if (!part.ball())
            continue;
        Fvector middle;
        XFORM().transform_tiny(middle, part.centre());

        const float radius = part.radius();
        const float count = g_anomaly_contact->bolt_shows * radius;
        const float heading = PI_MUL_2 / count * 2.f * radius;
        const float pitch = PI_DIV_2 / count;
        for (float i = 0.f; i < count; ++i)
        {
            const float turned = ::Random.randF(heading / 2.f, heading) * i;
            const float raised = ::Random.randF(pitch / 2.f, pitch) * i;
            Fvector outward;
            outward.setHP(turned, raised).mul(radius);
            Fmatrix place;
            place.identity();
            place.k.normalize(outward);
            Fvector::generate_orthonormal_basis(place.k, place.j, place.i);
            place.c.add(middle, outward);
            set_off(kind().bolt_particles, place, outward);
        }
    }
}

void CCustomZone::Hit(SHit* pHDS)
{
    Fmatrix place = XFORM();
    XFORM().transform_tiny(place.c, pHDS->p_in_bone_space);
    m_entrance_sound.play_at_pos(nullptr, place.c);
    if (kind().entrance.small.size())
        set_off(kind().entrance.small, place, zero_vel);
}

//////////////////////////////////////////////////////////////////////////
// What it does

void CCustomZone::Center(Fvector& C) const
{
    if (m_kernel->about_its_place())
        C.set(Position());
    else
        inherited::Center(C);
}

Fvector CCustomZone::Middle() const
{
    Fvector middle;
    XFORM().transform_tiny(middle, GetCForm()->getSphere().P);
    return middle;
}

void CCustomZone::CalcDistanceTo(const Fvector& P, float& dist, float& radius) const
{
    const CCF_Shape& form = shape_of(*this);
    radius = form.getRadius();
    if (form.volume().parts().size() == 1)
    {
        dist = P.distance_to(Position());
        return;
    }

    const Fvector point = form.to_volume(P);
    dist = flt_max;
    for (const Volume::Part& part : form.volume().parts())
    {
        const float away = point.distance_to(part.centre());
        if (away < dist)
        {
            dist = away;
            radius = part.ball() ? part.radius() : part.length();
        }
    }
}

void CCustomZone::Strike(Contact& contact, const Fvector& direction, float power)
{
    if (power <= g_anomaly_contact->felt)
        return;
    HitBody(*contact.object, direction, power, kind().impulse * power * contact.body->GetMass(), GetHitType());

    CGameObject& object = *contact.object;
    m_strike_sound.play_at_pos(nullptr, object.Position());
    const shared_str& particles = kind().strike.of(contact.small);
    CParticlesPlayer* player = particles.size() ? smart_cast<CParticlesPlayer*>(&object) : nullptr;
    if (const u16 bone = player ? player->GetRandomBone() : BI_NONE; bone != BI_NONE)
        player->StartParticles(particles, bone, Fvector().set(0, 1, 0), ID());
}

void CCustomZone::HitBody(Contact& contact, const Fvector& direction, float power)
{
    power *= Growth();
    HitBody(*contact.object, direction, power, kind().impulse * power * contact.body->GetMass(), GetHitType());
}

// A campfire is no anomaly, and what an artefact leaves is as strong as the artefact.
float CCustomZone::Growth() const
{
    if (m_laid || CLS_ID == CLSID_Z_CAMPFIRE)
        return 1.f;
    return float(LifeView::Curve(life::Curves::Anomalies)) / float(life::whole);
}

void CCustomZone::HitBody(
    CGameObject& object, const Fvector& direction, float power, float impulse, ALife::EHitType type, u16 bone)
{
    Fvector toward = direction;
    SHit hit(power, toward, this, bone, Fvector{}, impulse, type, 0.0f, false);
    hit.whoID = m_owner_id != u32(-1) ? u16(m_owner_id) : ID();
    hit.weaponID = ID();
    Level().Post(GameEvent::Hit(object.ID(), hit));
}

//////////////////////////////////////////////////////////////////////////
// The artefacts it holds

void CCustomZone::OnEvent(const GameEvent& event)
{
    switch (event.type)
    {
    case GE_ZONE_STATE_CHANGE: become(Phase(event.as<GameEvent::ZoneState>().state)); break;
    case GE_OWNERSHIP_TAKE:
    {
        CGameObject* object = smart_cast<CGameObject*>(Level().Objects.net_Find(event.as<GameEvent::Object>().id));
        CArtefact* artefact = smart_cast<CArtefact*>(object);
        if (!artefact)
        {
            if (object)
                Msg("! Anomaly [%s] cannot hold [%s]: only an artefact", cName().c_str(), object->cName().c_str());
            break;
        }
        artefact->H_SetParent(this);
        artefact->setVisible(false);
        artefact->setEnabled(false);
        m_artefacts.push_back(artefact);
        break;
    }
    case GE_OWNERSHIP_REJECT:
    {
        const auto& [id, just_before_destroy, position] = event.as<GameEvent::Release>();
        CArtefact* artefact = smart_cast<CArtefact*>(Level().Objects.net_Find(id));
        if (!artefact)
            break;
        std::erase(m_artefacts, artefact);
        artefact->H_SetParent(nullptr, just_before_destroy);
        if (!just_before_destroy)
            throw_out(*artefact);
        break;
    }
    }
    inherited::OnEvent(event);
}

void CCustomZone::bear_artefact()
{
    erase_lost(m_artefacts, std::identity{});
    if (!kind().births || m_artefacts.empty() || ::Random.randF(0.f, 1.f) > kind().births->chance)
        return;
    CArtefact* artefact = m_artefacts.back().get();
    m_artefacts.pop_back();
    Level().Post({ GE_OWNERSHIP_REJECT, ID(), GameEvent::Release{ artefact->ID() } });
}

void CCustomZone::throw_out(CArtefact& artefact)
{
    artefact.XFORM().c.set(Position());
    const std::optional<anomaly::Births>& births = kind().births;
    if (!births)
        return;

    artefact.XFORM().c.y += births->height;
    if (births->particles.size())
        set_off(births->particles, artefact.XFORM(), zero_vel);
    m_birth_sound.play_at_pos(nullptr, artefact.Position());
    if (CPhysicsShell* shell = artefact.PPhysicsShell())
    {
        Fvector direction;
        direction.random_dir();
        shell->applyImpulse(direction, births->push);
    }
}
