#include "StdAfx.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/beast_gait.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/creature_kind.h"
#include "creature/detail_path_manager.h"
#include "xrAICore/Navigation/level_graph.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "object/PHMovementControl.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/control_movement.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/creature_traits.h"
#include "base/ai_monster_space.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "xrCore/Tuning.h"
#include "xrNav/Path.h"

namespace
{
// configs\engine\beast_gait.ltx
struct Slopes
{
    float pitch_speed;
    Fvector2 pitch_speeds; // degrees a second
    float way_piece;

    void Read(const Tuning::Section& in)
    {
        in(pitch_speed, "pitch_speed");
        in(pitch_speeds, "pitch_speeds", 0.f, 360.f);
        in(way_piece, "way_piece");
    }
};
const Tuning::Table<Slopes> g_slopes{"engine_beast_turn"};
} // namespace

void CControlDirection::reinit()
{
    inherited::reinit();

    m_heading.init();
    m_heading.current_angle = m_man->path_builder().m_body.current.yaw;

    m_pitch.init();
    m_pitch.current_angle = m_man->path_builder().m_body.current.pitch;

    m_data.heading.target_angle = m_man->path_builder().m_body.target.yaw;
    m_data.pitch.target_angle = m_man->path_builder().m_body.target.pitch;
    m_data.linear_dependency = true;
}

//////////////////////////////////////////////////////////////////////////
// Update
//////////////////////////////////////////////////////////////////////////

void CControlDirection::update_frame()
{
    pitch_correction();

    const float turned = m_object->drive().turned(m_object->client_update_fdelta());
    m_heading.current_angle -= turned;
    m_data.heading.target_angle -= turned;

    SRotationEventData event_data;
    event_data.angle = 0;

    bool heading_similar = false;
    bool pitch_similar = false;

    // difference
    float diff = angle_difference(m_pitch.current_angle, m_data.pitch.target_angle) * g_slopes->pitch_speed;
    clamp(diff, deg2rad(g_slopes->pitch_speeds.x), deg2rad(g_slopes->pitch_speeds.y));

    m_data.pitch.target_speed = m_pitch.current_speed = diff;

    const float tighter =
        m_data.linear_dependency ? beast::tighter(m_man->movement().real_velocity(), m_data.full_speed) : 1.f;
    def_lerp(m_heading.current_speed, m_data.heading.target_speed * tighter, m_heading.current_acc,
        m_object->client_update_fdelta());

    m_heading.current_angle = angle_normalize(m_heading.current_angle);
    m_data.heading.target_angle = angle_normalize(m_data.heading.target_angle);

    if (fsimilar(m_heading.current_angle, m_data.heading.target_angle))
        heading_similar = true;
    angle_lerp(m_heading.current_angle, m_data.heading.target_angle, m_heading.current_speed,
        m_object->client_update_fdelta());
    if (!heading_similar && fsimilar(m_heading.current_angle, m_data.heading.target_angle))
    {
        event_data.angle |= SRotationEventData::eHeading;
    }
    if (const std::optional<float> yaw = m_object->drive().yaw())
        m_heading.current_angle = angle_normalize(*yaw);

    // update pitch
    def_lerp(
        m_pitch.current_speed, m_data.pitch.target_speed, m_pitch.current_acc, m_object->client_update_fdelta());

    m_pitch.current_angle = angle_normalize_signed(m_pitch.current_angle);
    m_data.pitch.target_angle = angle_normalize_signed(m_data.pitch.target_angle);

    if (fsimilar(m_pitch.current_angle, m_data.pitch.target_angle))
        pitch_similar = true;
    angle_lerp(
        m_pitch.current_angle, m_data.pitch.target_angle, m_pitch.current_speed, m_object->client_update_fdelta());
    if (!pitch_similar && fsimilar(m_pitch.current_angle, m_data.pitch.target_angle))
    {
        event_data.angle |= SRotationEventData::ePitch;
    }

    // set
    m_man->path_builder().m_body.speed = m_heading.current_speed;
    m_man->path_builder().m_body.current.yaw = m_heading.current_angle;
    m_man->path_builder().m_body.target.yaw = m_heading.current_angle;
    m_man->path_builder().m_body.current.pitch = m_pitch.current_angle;
    m_man->path_builder().m_body.target.pitch = m_pitch.current_angle;

    if (!m_object->animation_movement_controlled())
        m_object->drive().face(m_heading.current_angle, m_pitch.current_angle);

    // if there is an event
    if (event_data.angle)
        m_man->notify(ControlCom::eventRotationEnd, &event_data);
}

void CControlDirection::pitch_correction()
{
    if (m_object->kind().traits.keeps_level)
        return;
    // The ground is not what it goes along.
    if (m_object->drive().finds_own_way())
    {
        m_data.pitch.target_angle = 0.f;
        return;
    }

    // extended feature to pitch by path (wall climbing)
    // a piece of the way between two travel points has to be long enough to tell it
    if (m_object->control().path_builder().is_moving_on_path() &&
        (m_object->movement().detail().path().size() > m_object->movement().detail().curr_travel_point_index() + 1))
    {
        const DetailPathManager::STravelPathPoint cur_point =
            m_object->movement().detail().path()[m_object->movement().detail().curr_travel_point_index()];
        const DetailPathManager::STravelPathPoint next_point =
            m_object->movement().detail().path()[m_object->movement().detail().curr_travel_point_index() + 1];

        if (cur_point.position.distance_to_sqr(next_point.position) > _sqr(g_slopes->way_piece))
        {
            // получаем искомый вектор направления
            Fvector target_dir;
            target_dir.sub(next_point.position, cur_point.position);
            m_data.pitch.target_angle = -target_dir.getP();
            return;
        }
    }

    // get current plane
    u32 node = m_object->ai_location().level_vertex_id();
    Fplane P;
    pvDecompress(P.n, ai().level_graph().vertex(node)->plane());
    P.d = -P.n.dotproduct(ai().level_graph().vertex_position(node));

    Fvector position_on_plane;
    P.project(position_on_plane, m_object->Position());

    // находим проекцию точки, лежащей на векторе текущего направления
    Fvector dir_point, proj_point;
    dir_point.mad(position_on_plane, m_object->Direction(), 1.f);
    P.project(proj_point, dir_point);

    // получаем искомый вектор направления
    Fvector target_dir;
    target_dir.sub(proj_point, position_on_plane);

    float yaw, pitch;
    target_dir.getHP(yaw, pitch);

    m_data.pitch.target_angle = -pitch;
}

//////////////////////////////////////////////////////////////////////////
// Services
//////////////////////////////////////////////////////////////////////////

bool CControlDirection::is_face_target(const Fvector& position, float eps_angle)
{
    const CreatureDrive& drive = m_object->drive();
    float target_h = drive.to_level(Fvector().sub(position, m_object->Position())).getH();
    float my_h = drive.to_level(m_object->Direction()).getH();

    if (angle_difference(target_h, my_h) > eps_angle)
        return false;

    return true;
}

bool CControlDirection::is_face_target(const IGameObject* obj, float eps_angle)
{
    return is_face_target(obj->Position(), eps_angle);
}

bool CControlDirection::is_from_right(const Fvector& position)
{
    float yaw, pitch;
    m_object->drive().to_level(Fvector().sub(position, m_object->Position())).getHP(yaw, pitch);
    yaw *= -1;

    return (from_right(yaw, m_heading.current_angle));
}
bool CControlDirection::is_from_right(float yaw) { return (from_right(yaw, m_heading.current_angle)); }
bool CControlDirection::is_turning(float eps_angle)
{
    return (!fsimilar(m_heading.current_angle, m_data.heading.target_angle, eps_angle));
}
void CControlDirection::get_heading(float& current, float& target)
{
    current = m_heading.current_angle;
    target = m_data.heading.target_angle;
}

float CControlDirection::angle_to_target(const Fvector& position)
{
    float angle = m_object->drive().to_level(Fvector().sub(position, m_object->Position())).getH();
    angle *= -1;

    return (angle_normalize(angle));
}
