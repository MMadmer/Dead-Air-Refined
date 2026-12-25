// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/vehicles/Chassis.h"

#include "Common/world/ControlIntent.h"
#include "object/GameObject.h"
#include "Include/xrRender/Kinematics.h"
#include "object/PhysicsShellHolder.h"
#include "object/presence.h"
#include "object/vehicles/EngineSound.h"
#include "object/vehicles/WheelMover.h"
#include "xrPhysics/PhysicsShell.h"

#include <cmath>
#include "base/save_bytes.h"
#include "object/vehicles/ChassisDef.h"
#include "object/vehicles/ChassisMover.h"
#include "xrNav/Vehicle.h"

namespace Parts
{
namespace
{
constexpr float wheel_follows = 0.1f; // of its way in a hundredth of a second: the hands are slower than the wheels
constexpr float wheel_step = 0.01f; // s
} // namespace

Chassis::Chassis(CGameObject& object) : ObjectPart(object) {}
Chassis::~Chassis() = default;

void Chassis::read()
{
    if (m_def)
        return;
    m_def.emplace();

    const pcstr own = object().cNameSect().c_str();
    IKinematics* const model = PKinematics(object().Visual());
    m_text = VehicleText(*pSettings, own, model ? model->LL_UserData() : nullptr);
    const auto& [config, section] = m_text.first();
    if (!model || !config || !config->section_exist(section))
    {
        Msg("! [%s] chassis: there is no [%s] to say what it is", own, section.c_str());
        return;
    }

    m_def = ChassisDef::read(*config, section.c_str(), *model);
    if (!m_def->train)
        return;
    m_train = xr_make_unique<DriveTrain>(*m_def->train);
    const pcstr sound = config == pSettings ? config->read_if_exists<pcstr>(section, "engine_sound", "") : "car_sound";
    m_sound = xr_make_unique<EngineSound>(object(), *config, sound, m_train->def().torque_at);
    SaveComponents::attach(SaveComponents::Vehicle, object().ID(), own, *this);
}

const ChassisDef& Chassis::def()
{
    read();
    return *m_def;
}

const VehicleText& Chassis::text()
{
    read();
    return m_text;
}

DriveTrain* Chassis::train()
{
    read();
    return m_train.get();
}

bool Chassis::drives()
{
    return train() && std::ranges::any_of(m_def->wheels, &ChassisDef::Wheel::drives);
}

bool Chassis::stands() const
{
    if (m_movers.empty())
        return false;
    CPhysicsShellHolder* const holder = object().cast_physics_shell_holder();
    return holder && holder->PPhysicsShell() == m_body;
}

void Chassis::body_made(CPhysicsShell& body)
{
    read();
    if (m_def->wheels.empty() || !body.isActive())
        return;
    m_body = &body;
    m_movers.clear();
    auto wheels = xr_make_unique<WheelMover>(*m_def, m_train.get(), body, object().XFORM());
    m_wheels = wheels.get();
    m_movers.push_back(std::move(wheels));

    if (m_def->steering_wheel != BI_NONE && !m_wheel_turn)
    {
        IKinematics& model = *PKinematics(object().Visual());
        CBoneInstance& bone = model.LL_GetBoneInstance(m_def->steering_wheel);
        bone.link_body(bone.body(), BodyLink::Carried);
        m_wheel_turn = model.AddLayer({.bone = m_def->steering_wheel, .kind = poses::LayerKind::BoneTurn});
    }
    CPHUpdateObject::Activate();
}

void Chassis::leaving()
{
    CPHUpdateObject::Deactivate();
    if (m_wheel_turn)
        PKinematics(object().Visual())->RemoveLayer(m_wheel_turn);
    m_wheel_turn = {};
    m_wheel_angle = 0.f;
    m_movers.clear();
    m_wheels = nullptr;
    m_body = nullptr;

    if (m_works)
        object().processing_deactivate();
    m_works = false;
    SaveComponents::detach(*this);
    m_sound.reset();
    m_train.reset();
    m_def.reset();
    m_text = {};
}

void Chassis::operate(const ControlIntent& intent)
{
    if (intent.is_pressed(ControlIntent::Engine))
    {
        if (runs())
            stop_engine();
        else
            start_engine();
    }
    for (const auto& mover : m_movers)
        mover->operate(intent);
}

void Chassis::take() { hand_brake(false); }

void Chassis::let_go()
{
    for (const auto& mover : m_movers)
        mover->let_go();
}

void Chassis::hand_brake(const bool holds)
{
    if (m_wheels)
        m_wheels->park(holds);
}

bool Chassis::start_engine()
{
    if (!train() || !m_train->start())
        return false;
    // A vehicle at rest is not asked every frame, and its engine is heard.
    if (!m_works)
        object().processing_activate();
    m_works = true;
    return true;
}

void Chassis::stop_engine()
{
    if (m_train)
        m_train->stop();
}

std::optional<Nav::Vehicle> Chassis::on_road() const
{
    constexpr float lies_over = 0.3f; // the cosine of what no wheels hold it at
    if (!stands() || object().XFORM().j.y < lies_over || !m_train || !m_train->has_fuel())
        return {};
    return m_wheels->on_road(object().BoundingBox(), object().cast_physics_shell_holder()->EffectiveGravity());
}

void Chassis::PhTune(const float step)
{
    if (!stands())
        return;
    for (const auto& mover : m_movers)
        mover->step(step);
    turn_steering_wheel(step);
}

void Chassis::turn_steering_wheel(const float seconds)
{
    if (!m_wheel_turn)
        return;
    const float behind = -m_wheels->steer_angle() - m_wheel_angle;
    if (fis_zero(behind))
        return;
    m_wheel_angle += behind * (1.f - std::pow(1.f - wheel_follows, seconds / wheel_step));
    PKinematics(object().Visual())->SetLayer(m_wheel_turn, Fmatrix().rotateZ(m_wheel_angle));
}

void Chassis::tell_presence() const
{
    CPhysicsShellHolder* const holder = object().cast_physics_shell_holder();
    CPhysicsShell* const body = holder ? holder->PPhysicsShell() : nullptr;
    if (!body || !body->isEnabled())
        return;
    const Fbox& box = holder->BoundingBox();
    const Fvector middle = Fvector().add(box.vMin, box.vMax).mul(0.5f);
    Presence told{.object = holder->ID(),
        .kind = Presence::Kind::Vehicle,
        .mass = body->getMass(),
        .breadth = 0.5f * std::min(box.vMax.x - box.vMin.x, box.vMax.z - box.vMin.z),
        .press = 1.15f};
    holder->XFORM().transform_tiny(told.place, {middle.x, box.vMin.y, middle.z});
    presence::tell(told);
}

void Chassis::frame()
{
    tell_presence();
    if (!m_works)
        return;
    Fvector velocity{};
    if (stands())
        m_body->get_LinearVel(velocity);
    m_sound->follow(*m_train, velocity.magnitude(), stands() ? m_wheels->rolls() : 0.f);
    if (m_train->runs() || !m_sound->silent())
        return;
    m_works = false;
    object().processing_deactivate();
}

void Chassis::save_state(SaveComponents::Writer& record) const { record.write(m_train->fuel()); }

void Chassis::load_state(SaveComponents::Reader& record, u16 /*version*/)
{
    const float fuel = record.read<float>();
    if (record.good() && _valid(fuel))
        m_train->set_fuel(std::max(fuel, 0.f));
}
} // namespace Parts
