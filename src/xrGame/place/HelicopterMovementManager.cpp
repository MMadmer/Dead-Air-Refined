#include "pch_script.h"
#include "place/helicopter.h"
#include "object/Level.h"
#include "alife/saved_value.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "xrEngine/game_object_space.h"
#include "xrScriptEngine/script_callback_ex.h"

#include <algorithm>
#include "base/ai_space.h"
#include "creature/flight.h"
#include "object/GameObject.h"
#include "xrCDB/xr_area.h"
#include "xrCore/Tuning.h"
#include "xrEngine/IGame_Level.h"
#include "xrNav/FlightBody.h"

namespace
{
// configs\engine\helicopter.ltx
struct HelicopterWay
{
    float at_point, round_step;

    void Read(const Tuning::Section& in)
    {
        in(at_point, "at_point");
        in(round_step, "round_step", EPS);
    }
};
const Tuning::Table<HelicopterWay> g_helicopter_way{"engine_helicopter_way"};
} // namespace

void SHeliMovementState::Load(LPCSTR section)
{
    Nav::FlightModel& model = m_flight.body.model;
    model.fastest = pSettings->r_float(section, "velocity");
    model.thrust = pSettings->r_float(section, "path_linear_acc_fw");
    model.brake = pSettings->r_float(section, "path_linear_acc_bk");
    model.slow_down_at = pSettings->r_float(section, "magic_angle");

    // The rates of a turn as it stands and at the speed of the section.
    const float heading = pSettings->r_float(section, "path_angular_sp_heading");
    const float heading_still = pSettings->r_float(section, "path_angular_sp_heading_0");
    if (pSettings->read_if_exists<float>(section, "flag_by_new_acc", 0.f) == 0.f)
        model.turn = {.still = heading_still, .by_speed = (heading - heading_still) / model.fastest};
    else
        model.turn = {.still = heading,
            .under = 2.f * heading_still - heading,
            .under_by_speed = (heading_still - heading) / 2.f};
    const float pitch = pSettings->r_float(section, "path_angular_sp_pitch");
    const float pitch_still = pSettings->r_float(section, "path_angular_sp_pitch_0");
    model.climb = {.still = pitch_still, .by_speed = (pitch - pitch_still) / model.fastest};

    onPointRangeDist = pSettings->r_float(section, "on_point_range_dist");
    m_safe_altitude_add = pSettings->r_float(section, "safe_altitude");
}

void SHeliMovementState::reinit(const Fmatrix& place)
{
    type = eMovNone;
    desiredPoint = place.c;
    speedInDestPoint = 0.0f;
    m_patrol = nullptr;
    m_patrol_vertex = nullptr;
    m_patrol_begins = 0;
    m_patrol_name = "";
    m_round_center.set(0.0f, 0.0f, 0.0f);
    m_round_radius = 0.0f;
    m_round_reverse = false;

    float heading, pitch, bank;
    place.getHPB(heading, pitch, bank);
    m_flight.body.place(place.c, heading, pitch, 0.f);
}

void SHeliMovementState::Update()
{
    if (type != eMovNone && AlreadyOnPoint())
        PassPoint();
    if (type == eMovNone)
        m_flight.rest();
    else
        m_flight.go_to({.place = desiredPoint, .end_speed = GetSpeedInDestPoint()});
}

float SHeliMovementState::GetDistanceToDestPosition() const
{
    return desiredPoint.distance_to(m_flight.body.now().position);
}

bool SHeliMovementState::AlreadyOnPoint() const
{
    const float dist = GetDistanceToDestPosition();
    if (dist >= onPointRangeDist)
        return dist <= g_helicopter_way->at_point;
    // As near as it comes on the level.
    const Nav::FlightState& now = m_flight.body.now();
    const Fvector next =
        Fvector().mad(now.position, Fvector().setHP(now.heading, 0.0f), now.speed * Nav::FlightBody::step_time);
    return desiredPoint.distance_to(next) > dist;
}

void SHeliMovementState::PassPoint()
{
    const bool patrols = type == eMovPatrolPath, goes_round = type == eMovRoundPath;
    const int point = patrols ? int(m_patrol_vertex->vertex_id()) : goes_round ? int(m_round_at) : -1;
    const u32 orders = m_orders;
    m_owner.callback(GameObject::eHelicopterOnPoint)(GetDistanceToDestPosition(), m_flight.body.now().position, point);
    // The script has sent it elsewhere.
    if (orders != m_orders)
        return;

    if (goes_round)
    {
        m_round_enters = false;
        m_round_at = (m_round_at + 1) % u32(m_round.size());
        desiredPoint = m_round[m_round_at];
        return;
    }
    if (patrols)
    {
        CPatrolPath::const_iterator b, e;
        m_patrol->begin(m_patrol_vertex, b, e);
        if (b != e)
        {
            m_patrol_vertex = m_patrol->vertex((*b).vertex_id());
            desiredPoint = m_patrol_vertex->data().position();
            return;
        }
    }
    type = eMovNone;
}

void SHeliMovementState::SetDestPosition(const Fvector& pos)
{
    ++m_orders;
    desiredPoint = pos;
    type = eMovToPoint;
}

void SHeliMovementState::goPatrolByPatrolPath(LPCSTR path_name, int start_idx)
{
    ++m_orders;
    m_patrol_begins = start_idx;
    m_patrol_name = path_name;
    m_patrol = ai().patrol_paths().path(m_patrol_name);
    m_patrol_vertex = m_patrol->vertex(m_patrol_begins);
    desiredPoint = m_patrol_vertex->data().position();
    type = eMovPatrolPath;
}

void SHeliMovementState::goByRoundPath(const Fvector& center, float radius, bool clockwise)
{
    if (BuildRound(center, radius, type == eMovRoundPath ? !clockwise : clockwise))
        ++m_orders;
}

bool SHeliMovementState::BuildRound(const Fvector& center, float radius, bool clockwise)
{
    const Nav::FlightBody& body = m_flight.body;
    const float smallest = body.model.fastest * body.model.turn.at(body.model.fastest);
    if (smallest > radius)
    {
        Msg("! Helicopter: cannot build round path R=%f. Min R=%f", radius, smallest);
        return false;
    }
    m_round_center = center;
    m_round_radius = radius;
    m_round_reverse = !clockwise;

    const float step = g_helicopter_way->round_step / radius;
    m_round.clear();
    for (float heading = 0.0f; m_round.empty() || heading + step < PI_MUL_2 - EPS; heading += step)
        m_round.push_back(Fvector().mad(center, Fvector().setHP(heading, 0.0f), radius));
    if (clockwise)
        std::reverse(m_round.begin() + 1, m_round.end());

    // It begins at the nearest point it can still stop at.
    const float stop_path = _sqr(m_flight.speed()) / (2.0f * std::max(body.model.brake, EPS_L));
    float min_dist = flt_max;
    m_round_at = 0;
    for (u32 i = 0; i < m_round.size(); ++i)
    {
        const float dist = m_round[i].distance_to(body.now().position);
        if (dist > stop_path && dist < min_dist)
        {
            min_dist = dist;
            m_round_at = i;
        }
    }
    m_round_enters = true;
    desiredPoint = m_round[m_round_at];
    type = eMovRoundPath;
    return true;
}

float SHeliMovementState::GetSpeedInDestPoint() const
{
    return type == eMovRoundPath && m_round_enters ? 0.0f : speedInDestPoint;
}

float SHeliMovementState::GetSafeAltitude() const
{
    return Level().ObjectSpace.GetBoundingVolume().vMax.y + m_safe_altitude_add;
}

void SHeliMovementState::save(NET_Packet& output_packet)
{
    const Nav::FlightModel& model = m_flight.body.model;
    const Nav::FlightState& now = m_flight.body.now();

    output_packet.w_s16((s16)type);
    output_packet.w_u32(m_patrol_begins);
    output_packet.w_stringZ(m_patrol_name);

    output_packet.w_float(model.fastest);
    output_packet.w_float(model.thrust);
    output_packet.w_float(model.brake);

    output_packet.w_float(speedInDestPoint);

    output_packet.w_vec3(desiredPoint);

    output_packet.w_float(now.speed);
    output_packet.w_float(now.acceleration);

    output_packet.w_vec3(now.position);

    output_packet.w_float(now.heading);
    output_packet.w_float(now.pitch);

    output_packet.w_vec3(m_round_center);

    output_packet.w_float(m_round_radius);

    output_packet.w_u8(m_round_reverse ? 1 : 0);

    output_packet.w_float(onPointRangeDist);

    if (type == eMovPatrolPath)
        output_packet.w_s32(m_patrol_vertex->vertex_id());
}

void SHeliMovementState::load(IReader& input_packet)
{
    Nav::FlightModel& model = m_flight.body.model;
    Nav::FlightState& now = m_flight.body.state();

    type = saved_value("the movement of a helicopter", input_packet.r_s16(), eMovTakeOff, eMovNone);
    m_patrol_begins = input_packet.r_u32();
    input_packet.r_stringZ(m_patrol_name);

    model.fastest = input_packet.r_float();
    model.thrust = input_packet.r_float();
    model.brake = input_packet.r_float();

    speedInDestPoint = input_packet.r_float();

    input_packet.r_fvector3(desiredPoint);

    now.speed = input_packet.r_float();
    now.acceleration = input_packet.r_float();

    input_packet.r_fvector3(now.position);

    now.heading = input_packet.r_float();
    now.pitch = input_packet.r_float();

    input_packet.r_fvector3(m_round_center);

    m_round_radius = input_packet.r_float();

    m_round_reverse = !!input_packet.r_u8();

    onPointRangeDist = input_packet.r_float();

    if (type == eMovPatrolPath)
    {
        m_patrol = ai().patrol_paths().path(m_patrol_name);
        m_patrol_vertex = m_patrol->vertex(input_packet.r_s32());
    }
    if (type == eMovRoundPath && !BuildRound(m_round_center, m_round_radius, !m_round_reverse))
        type = eMovNone;
}

// The way it goes, of one metre.
Fvector CHelicopter::GetCurrVelocityVec()
{
    return m_flight.body.now().course().normalize_safe();
}
