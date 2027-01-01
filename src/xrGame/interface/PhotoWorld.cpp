// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/PhotoWorld.h"
#include "interface/UITimeDilator.h"

#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "object/Level.h"
#include "object/entity_alive.h"
#include "object/seats/SeatOccupant.h"
#include "xrCDB/xr_area.h"
#include "xrCore/Tuning.h"
#include "xrEngine/Environment.h"
#include "xrEngine/camera/CameraRig.h"
#include "xrEngine/env/Weather.h"
#include "xrEngine/EngineAPI.h"
#include "xrEngine/xr_object_list.h"
#include "xrPhoto/Session.h"

namespace
{
constexpr pcstr rows_file = "dead_air_x64_photo.ltx";
constexpr float second_of_hour = 3600.f;

struct Camera
{
    float longest_way, gathers_around, beyond_level, in_his_head, farthest_met, lamp_power;
    xr_vector<shared_str> carrying_bones;
    void Read(const Tuning::Section& in)
    {
        in(longest_way, "longest_way");
        in(gathers_around, "gathers_around");
        in(beyond_level, "beyond_level");
        in(in_his_head, "in_his_head");
        in(farthest_met, "farthest_met");
        in(lamp_power, "lamp_power");
        in(carrying_bones, "carrying_bones");
    }
};
const Tuning::Table<Camera> g_camera{"engine_photo_mode"};

CInifile read_rows()
{
    string_path path;
    FS.update_path(path, "$game_config$", rows_file);
    return CInifile(path, true, true, false);
}
} // namespace

PhotoWorld::PhotoWorld()
    : m_actor(*Actor()), m_pin_before(g_env_time_pin)
{
    static_assert(photo::Session::LampCount == std::tuple_size_v<decltype(m_lamps)>);
    Fmatrix frame;
    frame.set(Device.vCameraRight, Device.vCameraTop, Device.vCameraDirection, Device.vCameraPosition);
    m_view_before.place(frame);
    m_view_before.fov = Device.fFOV;
    m_view_before.aspect = Device.fASPECT;
    m_view_before.far_plane = xray::weather::FarPlane();
    m_eye = Device.vCameraPosition;
    m_shown.fill(true);

    const CInifile rows = read_rows();
    list_weathers(rows);
    list_poses(rows);
    m_reach = rows.read_if_exists<float>("camera", "reach", m_reach);
    m_actor.SitFor(this);
}

PhotoWorld::~PhotoWorld()
{
    Device.Pause(false, true, true, "photo mode");
    if (!g_pGameLevel)
        return;
    for (const u16 id : m_hidden)
    {
        if (IGameObject* const object = Level().Objects.net_Find(id))
            object->setVisible(true);
    }
    if (g_actor == &m_actor)
        m_actor.SitFor(nullptr);
    env::services().LayCycle({});
    g_env_time_pin = m_pin_before;
    TimeDilator()->HoldBack(UITimeDilator::Photo, 1.f);
    CameraRig::Look(m_view_before);
}

// A cycle the game does not have is not offered, and under a surge or a storm of the story none is.
void PhotoWorld::list_weathers(const CInifile& rows)
{
    m_weathers.ids.emplace_back();
    m_weathers.words.emplace_back("st_photo_weather_usual");
    const env::Weather& weather = env::services().weather;
    if (weather.EffectRules() || !rows.section_exist("weathers"))
        return;
    for (const CInifile::Item& row : rows.r_section("weathers").Data)
    {
        if (weather.cycles.contains(row.first))
        {
            m_weathers.ids.push_back(row.first);
            m_weathers.words.push_back(row.second);
        }
    }
}

// Nor is a motion the figure does not have.
void PhotoWorld::list_poses(const CInifile& rows)
{
    m_poses.ids.emplace_back();
    m_poses.words.emplace_back("st_photo_pose_usual");
    if (!rows.section_exist("poses"))
        return;
    IRenderVisual* figure = GEnv.Render->model_Create(m_actor.FigureVisual().c_str());
    if (IKinematicsAnimated* const animated = figure ? figure->dcast_PKinematicsAnimated() : nullptr)
    {
        for (const CInifile::Item& row : rows.r_section("poses").Data)
        {
            if (animated->ID_Cycle_Safe(row.first).valid())
            {
                m_poses.ids.push_back(row.first);
                m_poses.words.push_back(row.second);
            }
        }
    }
    GEnv.Render->model_Delete(figure);
}

void PhotoWorld::Keep()
{
    // The clock of the sky that was set goes on from there.
    if (g_env_time_pin >= 0.f && m_pace > 0.f)
        g_env_time_pin = env::Weather::Normalize(g_env_time_pin + Device.fTimeDelta * Level().GetGameTimeFactor());
    hide_cast();
}

void PhotoWorld::hide_cast()
{
    const bool all = shown(photo::Cast::People) && shown(photo::Cast::Monsters) && (shown(photo::Cast::Player) || m_actor.HUDview());
    if (all && m_hidden.empty())
        return;
    for (u32 i = 0; i < Level().Objects.o_count(); ++i)
    {
        IGameObject* const object = Level().Objects.o_get_by_iterator(i);
        CEntityAlive* const alive = object->cast_entity_alive();
        if (!alive)
            continue;
        const photo::Cast who = alive == &m_actor ? photo::Cast::Player :
            alive->cast_base_monster()            ? photo::Cast::Monsters :
                                                    photo::Cast::People;
        const auto hidden = std::ranges::find(m_hidden, object->ID());
        if (!shown(who) && object->getVisible())
        {
            object->setVisible(false);
            if (hidden == m_hidden.end())
                m_hidden.push_back(object->ID());
        }
        else if (shown(who) && hidden != m_hidden.end())
        {
            object->setVisible(true);
            m_hidden.erase(hidden);
        }
    }
}

// ---- the camera

bool PhotoWorld::Holds() const { return g_pGameLevel && g_pGameLevel->bReady && g_actor == &m_actor && m_actor.g_Alive(); }

float PhotoWorld::Wide() const { return Device.fWidth_2 / Device.fHeight_2; }

photo::Eye PhotoWorld::Start() const
{
    photo::Eye eye;
    const Fmatrix frame = m_view_before.matrix();
    eye.place = frame.c;
    frame.getHPB(eye.heading, eye.pitch, eye.roll);
    eye.fov = m_view_before.fov;
    return eye;
}

CameraPose PhotoWorld::pose_of(const photo::Eye& eye) const
{
    CameraPose pose;
    pose.place(eye.Frame());
    pose.fov = eye.fov;
    pose.aspect = Device.fHeight_2 / Device.fWidth_2;
    pose.far_plane = xray::weather::FarPlane();
    return pose;
}

Fvector PhotoWorld::Go(const photo::Eye& eye, const Fvector& way, bool through_walls)
{
    Fvector to;
    if (through_walls)
        to.add(eye.place, way);
    else
    {
        Fvector step = way;
        if (const float length = step.magnitude(); length > g_camera->longest_way)
            step.mul(g_camera->longest_way / length);
        BoxSweep::Box box = eye_box(pose_of(eye));
        const float around = box.half.magnitude() + step.magnitude() + g_camera->gathers_around;
        const Fvector from = box.centre;
        Fbox region;
        region.set(from, from);
        region.grow(around);
        m_around.gather(region, &m_actor, false);
        m_around.go(box, step);
        to.add(eye.place, Fvector().sub(box.centre, from));
    }
    Fbox level = Level().ObjectSpace.GetBoundingVolume();
    level.grow(g_camera->beyond_level);
    return to.max(level.vMin).min(level.vMax);
}

void PhotoWorld::Show(const photo::Eye& eye)
{
    m_eye = eye.place;
    CameraRig::Look(pose_of(eye));
}

std::optional<Fvector> PhotoWorld::Meet(const Fvector& from, const Fvector& ray) const
{
    collide::rq_result met;
    if (!Level().ObjectSpace.RayPick(from, ray, g_camera->farthest_met, collide::rqtBoth, met, &m_actor))
        return std::nullopt;
    return Fvector().mad(from, ray, met.range);
}

// ---- the world

float PhotoWorld::Hour() const
{
    return (g_env_time_pin >= 0.f ? g_env_time_pin : Level().GetEnvironmentGameDayTimeSec()) / second_of_hour;
}

void PhotoWorld::SetHour(float hour)
{
    g_env_time_pin = env::Weather::Normalize(hour * second_of_hour);
    env::services().Jump();
}

void PhotoWorld::SetWeather(u32 weather)
{
    if (weather == m_weather || weather >= m_weathers.ids.size())
        return;
    m_weather = weather;
    env::services().LayCycle(m_weathers.ids[weather]);
    env::services().Jump();
}

void PhotoWorld::SetPace(float pace)
{
    m_pace = pace;
    if (pace <= 0.f)
    {
        Device.Pause(true, true, true, "photo mode");
        return;
    }
    TimeDilator()->HoldBack(UITimeDilator::Photo, pace);
    Device.Run(true, true, "photo mode");
}

void PhotoWorld::SetShown(photo::Cast who, bool is_shown) { m_shown[size_t(who)] = is_shown; }

void PhotoWorld::SetLamp(u32 lamp, const photo::Lamp* light)
{
    ref_light& burning = m_lamps[lamp];
    // Its kind is chosen as it is made.
    burning.destroy();
    if (!light)
        return;
    burning = GEnv.Render->light_create();
    const bool around = light->angle >= PI_MUL_2;
    burning->set_type(around ? IRender_Light::POINT : IRender_Light::SPOT);
    Fmatrix frame;
    frame.setHPB(light->heading, light->pitch, 0.f);
    burning->set_position(light->place);
    burning->set_rotation(frame.k, frame.i);
    if (!around)
        burning->set_cone(light->angle);
    burning->set_range(light->range);
    const float power = g_camera->lamp_power;
    burning->set_color(light->colour.x * power, light->colour.y * power, light->colour.z * power);
    burning->set_shadow(light->shadow);
    burning->set_never_demote(true);
    burning->set_active(true);
}

void PhotoWorld::Shoot()
{
    string64 stamp;
    timestamp(stamp);
    string_path name;
    xr_sprintf(name, "photo_%s_%02u_(%s).jpg", stamp, Device.dwFrame % 100, Level().name().c_str());
    GEnv.Render->Screenshot(IRender::SM_PHOTO, name);
}

// ---- the player

bool PhotoWorld::CanPose() const { return m_actor.HUDview() && !m_actor.sitting(); }

bool PhotoWorld::Seen() const
{
    return !m_eye.similar(m_view_before.position, g_camera->in_his_head) || m_stand.place.has_value() || m_stand.pose;
}

void PhotoWorld::Pose(IKinematics& figure, IKinematics& body, bool made)
{
    if (made)
        m_posed = 0;
    IKinematicsAnimated* const animated = figure.dcast_PKinematicsAnimated();
    const u32 wanted = animated ? m_stand.pose : 0;
    if (wanted != m_posed)
    {
        m_posed = wanted;
        m_motions.fill({});
        figure.FollowPose(wanted ? nullptr : &body);
        if (wanted)
        {
            const MotionID motion = animated->ID_Cycle_Safe(m_poses.ids[wanted]);
            for (u16 part = 0; part < MAX_PARTS; ++part)
                m_motions[part] = animated->PlayCycle(part, motion, FALSE);
            animated->LL_HoldTracks(true);
        }
    }
    for (const BlendRef& motion : m_motions)
    {
        if (!motion)
            continue;
        motion->playing = false;
        motion->blendAmount = motion->blendPower;
        motion->timeCurrent = std::min(m_stand.moment, 0.999f) * motion->timeTotal;
    }
}

void PhotoWorld::Place(IKinematics& figure, IKinematics& body, const Fmatrix& stood, u32 part, Fmatrix& place) const
{
    // What he carries goes where the bone it is nearest to has gone in the new pose.
    if (part && m_posed)
    {
        float least = flt_max;
        Fmatrix carried{};
        bool found = false;
        for (const shared_str& name : g_camera->carrying_bones)
        {
            const u16 was = body.LL_BoneID(name), is = figure.LL_BoneID(name);
            if (was == BI_NONE || is == BI_NONE)
                continue;
            Fmatrix before, after;
            before.mul_43(stood, body.LL_GetTransform(was));
            after.mul_43(stood, figure.LL_GetTransform(is));
            const float distance = before.c.distance_to_sqr(place.c);
            if (distance >= least)
                continue;
            least = distance;
            found = true;
            carried.mul_43(after, Fmatrix().invert(before));
        }
        if (found)
            place.mulA_43(carried);
    }
    Fmatrix turned;
    turned.rotateY(m_stand.turn);
    turned.translate_over(m_stand.place.value_or(stood.c));
    Fmatrix to_feet;
    to_feet.translate(Fvector(stood.c).mul(-1.f));
    place.mulA_43(to_feet);
    place.mulA_43(turned);
}
