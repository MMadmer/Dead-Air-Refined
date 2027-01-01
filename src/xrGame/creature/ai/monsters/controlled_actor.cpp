#include "StdAfx.h"
#include "creature/ai/monsters/controlled_actor.h"
#include "player/Actor.h"
#include "xrEngine/CameraBase.h"
#include "xrEngine/xr_level_controller.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "item/Inventory.h"
#include "item/InventoryOwner.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\mind_control.ltx
struct TurnedView
{
    Fvector2 turn_speed; // radians a second
    float turned_within; // degrees

    void Read(const Tuning::Section& in)
    {
        in(turn_speed, "turn_speed");
        in(turned_within, "turned_within");
    }
};
const Tuning::Table<TurnedView> g_turned_view{"engine_mind_control"};
} // namespace

void CControlledActor::reinit()
{
    inherited::reinit();
    reset();
}

void CControlledActor::release()
{
    inherited::release();
    reset();
}

void CControlledActor::frame_update()
{
    if (is_controlling() && m_need_turn)
    {
        update_turn();
    }
}

void CControlledActor::install(CActor* a)
{
    inherited::install(a);
    m_need_turn = true;
}

void CControlledActor::install()
{
    inherited::install();
    m_need_turn = true;
}

void CControlledActor::look_point(const Fvector& point) { m_target_point = point; }
void CControlledActor::update_turn()
{
    const Fvector2& speeds = g_turned_view->turn_speed;
    const float turned_within = deg2rad(g_turned_view->turned_within);

    // get yaw and pitch to target
    float cam_target_yaw, cam_target_pitch;

    Fvector P, D, N;
    m_actor->cam_Active()->Get(P, D, N);
    Fvector().sub(m_target_point, P).getHP(cam_target_yaw, cam_target_pitch);

    // get yaw and pitch of current cam direction
    float cam_current_yaw, cam_current_pitch;
    D.getHP(cam_current_yaw, cam_current_pitch);

    // YAW
    float speed_factor = angle_difference(cam_current_yaw, cam_target_yaw) / PI;
    clamp(speed_factor, 0.f, 1.f);
    if (speed_factor > 0.5f)
        speed_factor = 1.f - speed_factor;

    float speed;
    if (fsimilar(cam_current_yaw, cam_target_yaw, turned_within))
    {
        m_turned_yaw = true;
    }
    else
    {
        speed = speeds.x + speed_factor * (speeds.y - speeds.x);

        if (from_right(cam_target_yaw, cam_current_yaw))
            m_actor->cam_Active()->Move(kLEFT, speed * Device.fTimeDelta);
        else
            m_actor->cam_Active()->Move(kRIGHT, speed * Device.fTimeDelta);
    }

    // PITCH
    speed_factor = angle_difference(cam_current_pitch, cam_target_pitch) / PI;
    clamp(speed_factor, 0.f, 1.f);
    if (speed_factor > 0.5f)
        speed_factor = 1.f - speed_factor;

    if (fsimilar(cam_current_pitch, cam_target_pitch, turned_within))
    {
        m_turned_pitch = true;
    }
    else
    {
        speed = speeds.x + speed_factor * (speeds.y - speeds.x);

        if (from_right(cam_target_pitch, cam_current_pitch))
            m_actor->cam_Active()->Move(kDOWN, speed * Device.fTimeDelta);
        else
            m_actor->cam_Active()->Move(kUP, speed * Device.fTimeDelta);
    }
}

void CControlledActor::reset()
{
    m_turned_yaw = false;
    m_turned_pitch = false;
}

bool CControlledActor::is_turning() { return (!m_turned_yaw || !m_turned_pitch); }
bool CControlledActor::authorized(int cmd)
{
    if (cmd == kWPN_1)
        return true;
    if (cmd == kWPN_FIRE)
    {
        if (m_actor->inventory().GetActiveSlot() == 0)
            return true;
    }

    return false;
}
