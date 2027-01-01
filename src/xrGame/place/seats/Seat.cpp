// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/seats/Seat.h"

#include "player/CameraFirstEye.h"
#include "player/CameraLook.h"
#include "Common/world/ControlIntent.h"
#include "object/GameObject.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "object/Level.h"
#include "object/PhysicsShellHolder.h"
#include "base/ai_space.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "object/client_spawn_manager.h"
#include "object/entity_alive.h"
#include "creature/seats/SeatDrive.h"
#include "object/seats/SeatGunner.h"
#include "object/seats/SeatOccupant.h"
#include "object/seats/Turrets.h"
#include "object/vehicles/Chassis.h"
#include "object/vehicles/WheelMover.h"
#include "xrPhysics/PhysicsShell.h"
#include "alife/alife_simulator_base.h"
#include "object/Entity.h"
#include "object/MountedGun.h"
#include "base/save_bytes.h"
#include "object/seats/TurretDef.h"
#include "xrNav/Vehicle.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\seats.ltx
struct PlainSeat
{
    shared_str view;
    float awaited_within;

    void Read(const Tuning::Section& in)
    {
        in(view, "view");
        in(awaited_within, "awaited_within");
    }
};
const Tuning::Table<PlainSeat> g_plain_seat{"engine_seats"};

u16 bone_of(const CGameObject& object, const shared_str& name)
{
    if (!name.size())
        return BI_NONE;
    IKinematics* const model = PKinematics(object.Visual());
    const u16 bone = model ? model->LL_BoneID(name) : BI_NONE;
    if (bone == BI_NONE)
        Msg("! [%s] a seat names the bone '%s', and the model has none", object.cNameSect().c_str(), name.c_str());
    return bone;
}

// The frame of a bone in the world, the object's own without one.
Fmatrix frame_of(const CGameObject& object, const u16 bone)
{
    Fmatrix frame = object.XFORM();
    if (bone != BI_NONE)
    {
        IKinematics* const model = PKinematics(object.Visual());
        model->CalculateBones(true);
        frame.mulB_43(model->LL_GetTransform(bone));
    }
    return frame;
}

xr_unique_ptr<CCameraBase> make_view(CGameObject& object, const u8 kind, const SeatDef& def)
{
    const shared_str& section = def.cameras[kind];
    if (!section.size())
        return nullptr;

    xr_unique_ptr<CCameraBase> view;
    switch (kind)
    {
    case SeatDef::First:
        view = xr_make_unique<CCameraFirstEye>(&object,
            CCameraBase::flRelativeLink | CCameraBase::flPositionRigid | (def.view_lags ? 0 : CCameraBase::flDirectionRigid));
        break;
    case SeatDef::Chase: view = xr_make_unique<CCameraLook>(&object, CCameraBase::flRelativeLink); break;
    default: view = xr_make_unique<CCameraLook>(&object); break;
    }
    view->tag = kind;
    view->Load(section.c_str());
    return view;
}
} // namespace

// ---- a seat

Seat::Seat(Parts::Seats& seats, const u16 index, SeatDef&& def) : m_def(std::move(def)), m_seats(seats), m_index(index)
{
    m_bone = bone_of(object(), m_def.bone);
    m_camera_bone = bone_of(object(), m_def.camera_bone);
    for (u8 limb = 0; limb < LimbHolds::Limbs; ++limb)
        m_anchor_bones[limb] = bone_of(object(), m_def.anchors[limb].bone);
    for (u8 kind = 0; kind < SeatDef::Views; ++kind)
        m_views[kind] = make_view(object(), kind, m_def);
}

Seat::~Seat() = default;

CGameObject& Seat::object() const { return m_seats.owner(); }
SeatHost& Seat::host() const { return m_seats.host(); }

bool Seat::place(Fmatrix& there) const
{
    if (!m_def.placed)
        return false;
    Fmatrix sits;
    sits.setHPB(m_def.angle.x, m_def.angle.y, m_def.angle.z);
    sits.c = m_def.offset;
    there.mul_43(frame_of(object(), m_bone), sits);
    return true;
}

LimbHolds Seat::holds(const bool hands) const
{
    LimbHolds holds;
    for (u8 limb = 0; limb < LimbHolds::Limbs; ++limb)
    {
        const bool hand = limb == LimbHolds::LeftHand || limb == LimbHolds::RightHand;
        if (m_anchor_bones[limb] == BI_NONE || (hand && !hands))
            continue;
        const SeatDef::Anchor& anchor = m_def.anchors[limb];
        Fmatrix place;
        place.setHPB(anchor.angle.x, anchor.angle.y, anchor.angle.z);
        place.c = anchor.offset;
        holds.places[limb].mul_43(frame_of(object(), m_anchor_bones[limb]), place);
        const u8 bit = u8(1 << limb);
        holds.held |= bit;
        if (anchor.turned)
            holds.turned |= bit;
    }
    return holds;
}

Fvector Seat::eyes() const
{
    Fvector point;
    frame_of(object(), m_camera_bone).transform_tiny(point, m_def.camera_pos);
    return point;
}

void Seat::show(const u8 view)
{
    if (view >= SeatDef::Views || !m_views[view] || view == m_view)
        return;
    m_view = view;
    if (view == SeatDef::Free)
    {
        // It is not linked to the object and looks along it once.
        Fvector turn;
        object().XFORM().getXYZi(turn);
        camera().yaw = turn.y;
    }
    if (m_occupant)
        m_occupant->seat_view_changed(*this);
}

void Seat::show_next()
{
    for (u8 i = 1; i < SeatDef::Views; ++i)
    {
        if (const u8 next = (m_view + i) % SeatDef::Views; m_views[next])
        {
            show(next);
            return;
        }
    }
}

void Seat::steer(const float side)
{
    const SeatDef::Pose pose = fis_zero(side) ? SeatDef::Straight : side < 0.f ? SeatDef::Left : SeatDef::Right;
    if (pose == m_pose)
        return;
    m_pose = pose;
    if (m_occupant)
        m_occupant->seat_pose_changed(*this);
}

MotionID Seat::pose(IKinematicsAnimated& model) const
{
    for (const auto* const list : {&m_def.poses[m_pose], &m_def.poses[SeatDef::Straight]})
    {
        for (const shared_str& name : *list)
        {
            if (const MotionID motion = model.ID_Cycle_Safe(name))
                return motion;
        }
    }
    return {};
}

void Seat::look_ahead()
{
    m_view = SeatDef::First;
    // The view is told in the frame of the object, and a yaw is a heading inverted.
    camera().Set(0.f, 0.f, 0.f);
    if (Fmatrix there; place(there))
    {
        Fvector ahead;
        Fmatrix().invert(object().XFORM()).transform_dir(ahead, there.k);
        camera().yaw = -ahead.getH();
    }
}

void Seat::turn(const ControlIntent& intent)
{
    CCameraBase& view = camera();
    const auto move = [&view](const int back, const int on, const float angle, const float pace) {
        if (!fis_zero(angle))
            view.Move(angle < 0.f ? back : on, _abs(angle));
        if (!fis_zero(pace))
            view.Move(pace < 0.f ? back : on, 0.f, 1.f / _abs(pace));
    };
    move(kLEFT, kRIGHT, intent.look.x, intent.turn.x);
    move(kDOWN, kUP, intent.look.y, intent.turn.y);
    move(kCAM_ZOOM_OUT, kCAM_ZOOM_IN, 0.f, intent.zoom);
}

void Seat::look(const float fov)
{
    CCameraBase& view = camera();
    if (through_own_eyes())
        host().lead_view(*this, view);
    view.pose.fov = fov;
    Fvector shift = m_def.camera_angle;
    view.Update(eyes(), shift);
}

void Seat::release_controls()
{
    m_controls = {};
    m_controlled_at = Device.fTimeGlobal;
}

void Seat::control(const ControlIntent& intent)
{
    if (intent.is_pressed(ControlIntent::NextSeat) && m_occupant)
    {
        if (Seat* const next = m_seats.next_free(*this); next && m_occupant->sitting().take(*next, SeatManner::Asked) == SeatAnswer::Done)
            return;
    }

    if (intent.view)
        show(intent.view - 1);
    else if (intent.is_pressed(ControlIntent::Camera))
        show_next();

    ControlIntent now = intent;
    m_controls.follow(now, m_def.pace, Device.fTimeGlobal - m_controlled_at);
    m_controlled_at = Device.fTimeGlobal;
    host().operate(*this, now);
}

bool Seat::answers(const EGameActions action) const
{
    switch (action)
    {
    case kVEHICLE_CAMERA: return std::ranges::count_if(m_views, [](const auto& view) { return bool(view); }) > 1;
    case kVEHICLE_NEXT_SEAT: return m_seats.all().size() > 1;
    default: return m_def.role == SeatRole::Driver;
    }
}

// ---- what an object does for its seats

SeatHost::SeatHost(Parts::Seats& seats) : m_seats(seats) { seats.serve(*this); }

CEntityAlive* SeatHost::occupant(const SeatRole role) const
{
    for (const auto& seat : m_seats.all())
    {
        if (seat->occupant() && seat->def().role == role)
            return seat->occupant();
    }
    return nullptr;
}

bool SeatHost::holds_together() const
{
    const CEntityAlive* const creature = m_seats.owner().cast_entity_alive();
    return !creature || creature->g_Alive();
}

bool SeatHost::drives() const
{
    Parts::Chassis* const chassis = m_seats.owner().part<Parts::Chassis>();
    return chassis && chassis->drives();
}

bool SeatHost::drive_of(SeatDrive& drive) const
{
    const Parts::Chassis* const chassis = m_seats.owner().part<Parts::Chassis>();
    const std::optional<Nav::Vehicle> vehicle = chassis ? chassis->on_road() : std::nullopt;
    if (!vehicle)
        return false;
    const WheelMover& wheels = *chassis->wheels();
    drive.vehicle = *vehicle;
    drive.position = wheels.place();
    drive.ahead = wheels.ahead();
    drive.speed = wheels.speed();
    drive.steer = wheels.steered();
    drive.engine_runs = chassis->runs();
    return true;
}

Parts::Chassis* SeatHost::driven_from(const Seat& seat) const
{
    return seat.def().role == SeatRole::Driver ? m_seats.owner().part<Parts::Chassis>() : nullptr;
}

void SeatHost::seat_taken(Seat& seat)
{
    if (Parts::Chassis* const chassis = driven_from(seat))
        chassis->take();
    if (TurretGun* const turret = seat.turret())
        turret->take(seat.occupant()->ID());
}

void SeatHost::seat_left(Seat& seat, CEntityAlive& who)
{
    if (TurretGun* const turret = seat.turret())
        turret->leave();
    Parts::Chassis* const chassis = driven_from(seat);
    if (!chassis)
        return;
    chassis->let_go();
    // The player leaves the engine as he pleases, nobody else forgets it.
    if (!who.cast_actor())
        chassis->stop_engine();
}

void SeatHost::operate(Seat& seat, const ControlIntent& intent)
{
    seat.turn(intent);
    if (Parts::Chassis* const chassis = driven_from(seat))
    {
        chassis->operate(intent);
        seat.steer(intent.steer);
    }
    if (TurretGun* const turret = seat.turret())
        turret->operate(seat.camera().pose.forward(), intent.is_held(ControlIntent::Fire));
}

bool SeatHost::gun(const Seat& seat, SeatGun& gun) const
{
    const TurretGun* const turret = seat.turret();
    if (!turret)
        return false;
    gun = turret->seat_gun(seat.camera().pose.forward());
    return true;
}

bool SeatHost::gun_reaches(const Seat& seat, const Fvector& point) const
{
    const TurretGun* const turret = seat.turret();
    return !turret || turret->can_reach(point);
}

TurretGun* SeatHost::commanded() const
{
    const Parts::Turrets* const turrets = m_seats.owner().part<Parts::Turrets>();
    return turrets ? turrets->first() : nullptr;
}

void SeatHost::Action(const u16 id, const u32 flags)
{
    if (TurretGun* const turret = commanded())
        turret->obey(id, flags == 1);
}

void SeatHost::SetParam(const int id, const Fvector2 value)
{
    if (TurretGun* const turret = commanded(); turret && id == TurretGun::Direction)
        turret->look_along(Fvector().setHP(value.x, value.y));
}

void SeatHost::SetParam(const int id, const Fvector value)
{
    if (TurretGun* const turret = commanded(); turret && id == TurretGun::Point)
        turret->look_at(value);
}

Fvector SeatHost::velocity_at(const Fvector& point) const
{
    Fvector velocity{0.f, 0.f, 0.f};
    CPhysicsShellHolder* const holder = m_seats.owner().cast_physics_shell_holder();
    if (CPhysicsShell* const shell = holder ? holder->PPhysicsShell() : nullptr; shell && shell->isActive())
        shell->get_ElementByStoreOrder(0)->GetPointVel(velocity, point);
    return velocity;
}

bool SeatHost::engaged() const { return m_seats.taken(); }

void SeatHost::lock_enter(const bool locked)
{
    for (const auto& seat : m_seats.all())
        seat->def().lock_enter = locked;
}

void SeatHost::lock_exit(const bool locked)
{
    for (const auto& seat : m_seats.all())
        seat->def().lock_exit = locked;
}

// ---- the seats of an object

namespace Parts
{
Seats::Seats(CGameObject& object) : ObjectPart(object) {}
Seats::~Seats() = default;

void Seats::load(pcstr /*section*/)
{
    if (!m_host)
        m_plain_host = xr_make_unique<SeatHost>(*this);
}

void Seats::spawned()
{
    const pcstr own = object().cNameSect().c_str();
    xr_vector<shared_str> sections;
    if (pSettings->line_exist(own, "seats"))
    {
        const pcstr list = pSettings->r_string(own, "seats");
        string128 name;
        for (int i = 0, count = _GetItemCount(list); i < count; ++i)
        {
            if (pSettings->section_exist(_GetItem(list, i, name)))
                sections.emplace_back(name);
            else
                Msg("! [%s] seats: there is no section '%s'", own, name);
        }
    }
    else
        sections.emplace_back(own);

    m_seats.clear();
    for (const shared_str& section : sections)
    {
        const u16 index = u16(m_seats.size());
        SeatDef def;
        def.cameras[SeatDef::First] = g_plain_seat->view;
        m_host->describe_seat(def, index);
        def.read(*pSettings, section.c_str());
        if (def.role == SeatRole::Driver && !m_host->drives())
        {
            Msg("! [%s] seat_role: nobody drives [%s], it has no chassis with an engine; he is a passenger",
                section.c_str(), own);
            def.role = SeatRole::Passenger;
        }
        m_seats.push_back(xr_make_unique<Seat>(*this, index, std::move(def)));
    }
    arm_gunners(sections);

    SaveComponents::attach(SaveComponents::Seats, object().ID(), own, *this);
    // Who is on the level already sits down at once and leaves the list.
    const xr_vector<Awaited> awaited = m_awaited;
    for (const Awaited& record : awaited)
        Level().client_spawn_manager().add(record.who, object().ID(), MakeDelegate<&Seats::sit_down>(this));
}

// Every gunner has a weapon of his own.
void Seats::arm_gunners(const std::span<const shared_str> sections)
{
    Turrets* const turrets = object().part<Turrets>();
    xr_vector<shared_str> there;
    if (turrets)
    {
        turrets->spawned();
        for (const auto& turret : turrets->all())
            there.push_back(turret->section());
    }

    xr_vector<Seat*> gunners;
    xr_vector<shared_str> named;
    bool object_is_free = m_host->is_weapon();
    for (const auto& seat : m_seats)
    {
        const SeatDef& def = seat->def();
        if (def.role != SeatRole::Gunner)
            continue;
        if (object_is_free && !def.turret.size())
        {
            object_is_free = false;
            continue;
        }
        gunners.push_back(seat.get());
        named.push_back(def.turret);
    }

    const xr_vector<u16> given = share_turrets(named, there);
    for (size_t i = 0; i < gunners.size(); ++i)
    {
        Seat& seat = *gunners[i];
        if (given[i] != no_turret)
        {
            seat.arm(*turrets->all()[given[i]]);
            continue;
        }
        Msg("! [%s] seat_role: [%s] has no weapon for this gunner; he is a passenger", sections[seat.index()].c_str(),
            object().cNameSect().c_str());
        seat.def().role = SeatRole::Passenger;
    }
}

void Seats::leaving()
{
    for (const Awaited& record : m_awaited)
        Level().client_spawn_manager().remove(record.who, object().ID());
    SaveComponents::detach(*this);
    m_awaited.clear();
    clear();
}

void Seats::await(const Seat& seat, const u16 who)
{
    // Who is no more in the world is not coming.
    if (!ai().get_alife() || !ai().alife().objects().object(who, true))
        return;
    m_awaited.push_back({seat.index(), who});
    Level().client_spawn_manager().add(who, object().ID(), MakeDelegate<&Seats::sit_down>(this));
}

void Seats::sit_down(IGameObject* const who)
{
    const auto record = std::ranges::find(m_awaited, who->ID(), &Awaited::who);
    if (record == m_awaited.end())
        return;
    const Awaited said = *record;
    m_awaited.erase(record);

    CEntityAlive* const body = who->cast_entity_alive();
    Seat* const place = seat(said.seat);
    if (body && place && body->Position().distance_to(place->eyes()) < g_plain_seat->awaited_within)
        body->sitting().take(*place, SeatManner::Forced);
}

// The driver's seat goes before the others.
template <typename Suits>
Seat* Seats::first_of(const Suits& suits) const
{
    Seat* first = nullptr;
    for (const auto& seat : m_seats)
    {
        if (seat->occupant() || !suits(*seat))
            continue;
        if (seat->def().role == SeatRole::Driver)
            return seat.get();
        if (!first)
            first = seat.get();
    }
    return first;
}

bool Seats::taken() const
{
    return std::ranges::any_of(m_seats, [](const auto& seat) { return bool(seat->occupant()); });
}

Seat* Seats::first_free() const { return first_of([](const Seat&) { return true; }); }

Seat* Seats::place_for(const u16 who) const
{
    if (const auto his = std::ranges::find(m_awaited, who, &Awaited::who); his != m_awaited.end())
        return seat(his->seat);
    return first_of([this](const Seat& seat) { return !std::ranges::contains(m_awaited, seat.index(), &Awaited::seat); });
}

Seat* Seats::nearest_free(const SeatLook& look) const
{
    Seat* nearest = nullptr;
    float least = flt_max;
    for (const auto& seat : m_seats)
    {
        if (seat->occupant())
            continue;
        // From the line of the look, and from him where it passes behind.
        const Fvector way = Fvector(seat->eyes()).sub(look.eyes);
        const float along = std::max(way.dotproduct(look.direction), 0.f);
        const float off = Fvector(way).mad(look.direction, -along).magnitude();
        if (off < least)
        {
            least = off;
            nearest = seat.get();
        }
    }
    return nearest;
}

Seat* Seats::next_free(const Seat& seat) const
{
    for (size_t i = 1; i < m_seats.size(); ++i)
    {
        Seat* const next = m_seats[(seat.index() + i) % m_seats.size()].get();
        if (!next->occupant() && !next->def().lock_enter)
            return next;
    }
    return nullptr;
}

void Seats::clear()
{
    for (const auto& seat : m_seats)
    {
        CEntityAlive* const body = seat->occupant();
        if (!body)
            continue;
        if (body->getDestroy())
            body->sitting().drop();
        else
            body->sitting().leave(SeatManner::Forced);
    }
}

void Seats::think(u32 /*dt*/)
{
    if (!m_host->holds_together())
        clear();
}

void Seats::save_state(SaveComponents::Writer& record) const
{
    xr_vector<Awaited> sitting = m_awaited;
    for (const auto& seat : m_seats)
    {
        if (seat->occupant())
            sitting.push_back({seat->index(), seat->occupant()->ID()});
    }
    record.write(u16(sitting.size()));
    for (const Awaited& one : sitting)
    {
        record.write(one.seat);
        record.write(one.who);
    }
}

void Seats::load_state(SaveComponents::Reader& record, u16 /*version*/)
{
    xr_vector<Awaited> sitting;
    for (u16 left = record.read<u16>(); left && record.good(); --left)
    {
        const u16 seat = record.read<u16>();
        const u16 who = record.read<u16>();
        if (!std::ranges::contains(sitting, who, &Awaited::who))
            sitting.push_back({seat, who});
    }
    if (record.good())
        m_awaited = std::move(sitting);
}
} // namespace Parts
