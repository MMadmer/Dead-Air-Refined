// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/alien_view.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "Common/math/Damp.h"
#include "player/Actor.h"
#include "creature/sound_player.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_enemy_memory.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/perception/beliefs.h"
#include "creature/CustomMonster.h"
#include "object/GameObject.h"
#include "object/Screen.h"
#include "item/HandsDirector.h"
#include "xrEngine/EffectorPP.h"
#include "creature/ai/monsters/monster_voice.h"
#include "xrCore/Tuning.h"

namespace
{
struct CreatureEyes
{
    Fvector2 strength;
    float strength_speed;
    Fvector sway;
    float sway_speed;
    Fvector2 view;
    float view_speed, lag_distance, full_speed;
    void Read(const Tuning::Section& in)
    {
        in(strength, "strength", 0.f, 1.f);
        in(strength_speed, "strength_speed");
        in(sway, "sway");
        in(sway_speed, "sway_speed");
        in(view, "view", 1.f, 179.f);
        in(view_speed, "view_speed");
        in(lag_distance, "lag_distance", 0.01f);
        in(full_speed, "full_speed", 0.01f);
    }
};
const Tuning::Table<CreatureEyes> g_creature_eyes{"engine_creature_eyes"};

constexpr u32 sound_of_view = MonsterSound::eMonsterSoundCustom | 7;
}

////////////////////////////////////////////////////////////////////////////////////
// CAlienEffectorPP
////////////////////////////////////////////////////////////////////////////////////
class CAlienEffectorPP : public CEffectorPP
{
    using inherited = CEffectorPP;

    SPPInfo state;
    float factor;
    float target_factor;

public:
    CAlienEffectorPP(const SPPInfo& ppi, EEffectorPPType type);
    ~CAlienEffectorPP() override;

    void Update(float new_factor) { factor = new_factor; }
    void Destroy();

private:
    bool Process(SPPInfo& pp) override;
};

CAlienEffectorPP::CAlienEffectorPP(const SPPInfo& ppi, EEffectorPPType type) : CEffectorPP(type, flt_max, false)
{
    state = ppi;
    factor = 0.f;
    target_factor = 1.f;
}

CAlienEffectorPP::~CAlienEffectorPP() {}

bool CAlienEffectorPP::Process(SPPInfo& pp)
{
    inherited::Process(pp);

    if (fsimilar(factor, target_factor))
    {
        const Fvector2& strength = g_creature_eyes->strength;
        target_factor = target_factor > strength.x ? strength.x : strength.y;
    }

    def_lerp(factor, target_factor, g_creature_eyes->strength_speed, Device.fTimeDelta);
    pp.lerp(pp_identity, state, factor);

    return TRUE;
}

void CAlienEffectorPP::Destroy()
{
    fLifeTime = 0.f;
    CAlienEffectorPP* self = this;
    xr_delete(self);
}

//////////////////////////////////////////////////////////////////////////
// Alien Camera Effector
//////////////////////////////////////////////////////////////////////////

class CAlienEffector final : public CEffectorCam
{
    using inherited = CEffectorCam;

    Fvector dangle_target;
    Fvector dangle_current;

    CBaseMonster* monster;

    float m_current_fov;
    Fmatrix m_prev_eye_matrix;
    float m_inertion;

    static float any_sway(float most) { return angle_normalize(Random.randFs(deg2rad(most))); }

public:
    CAlienEffector(ECamEffectorType type, CBaseMonster* obj);
    bool ProcessCam(CameraPose& view) override;
};

CAlienEffector::CAlienEffector(ECamEffectorType type, CBaseMonster* obj) : inherited(type, flt_max)
{
    const Fvector& sway = g_creature_eyes->sway;
    dangle_target.set(any_sway(sway.x), any_sway(sway.y), any_sway(sway.z));
    dangle_current.set(0.f, 0.f, 0.f);

    monster = obj;

    m_prev_eye_matrix.c = get_head_position(monster);
    m_prev_eye_matrix.k = monster->Direction();
    Fvector::generate_orthonormal_basis(m_prev_eye_matrix.k, m_prev_eye_matrix.j, m_prev_eye_matrix.i);
    m_inertion = 1.f;
    m_current_fov = g_creature_eyes->view.x;
}

bool CAlienEffector::ProcessCam(CameraPose& view)
{
    const CreatureEyes& eyes = *g_creature_eyes;

    // set angle
    if (angle_lerp(dangle_current.x, dangle_target.x, eyes.sway_speed, Device.fTimeDelta))
    {
        dangle_target.x = any_sway(eyes.sway.x);
    }

    if (angle_lerp(dangle_current.y, dangle_target.y, eyes.sway_speed, Device.fTimeDelta))
    {
        dangle_target.y = any_sway(eyes.sway.y);
    }

    if (angle_lerp(dangle_current.z, dangle_target.z, eyes.sway_speed, Device.fTimeDelta))
    {
        dangle_target.z = any_sway(eyes.sway.z);
    }

    // update inertion
    Fmatrix cur_matrix;
    cur_matrix.k = monster->Direction();
    cur_matrix.c = get_head_position(monster);

    float rel_dist = m_prev_eye_matrix.c.distance_to(cur_matrix.c) / eyes.lag_distance;
    clamp(rel_dist, 0.f, 1.f);

    def_lerp(m_inertion, 1 - rel_dist, rel_dist, Device.fTimeDelta);

    // set pos and dir with inertion
    const float left = Damp::left_of_share(m_inertion, Device.fTimeDelta);
    m_prev_eye_matrix.c.inertion(cur_matrix.c, left);
    m_prev_eye_matrix.k.inertion(cur_matrix.k, left);
    Fvector::generate_orthonormal_basis_normalized(m_prev_eye_matrix.k, m_prev_eye_matrix.j, m_prev_eye_matrix.i);

    view.look(m_prev_eye_matrix.k, m_prev_eye_matrix.j);
    view.position = m_prev_eye_matrix.c;

    // set fov
    float rel_speed = monster->m_fCurSpeed / eyes.full_speed;
    clamp(rel_speed, 0.f, 1.f);

    float m_target_fov = eyes.view.x + (eyes.view.y - eyes.view.x) * rel_speed;
    def_lerp(m_current_fov, m_target_fov, eyes.view_speed, Device.fTimeDelta);

    view.fov = m_current_fov;
    //////////////////////////////////////////////////////////////////////////

    // Установить углы смещения
    view.turn(dangle_current.x, dangle_current.y, dangle_current.z);

    return TRUE;
}

void AlienView::load(pcstr section) { m_picture = read_picture(pSettings->r_string(section, "vampire_effector")); }

void AlienView::reload()
{
    add_sound("Sound_Alien", g_monster_voice->alien_view, u32(MonsterSound::eCaptureAllChannels), sound_of_view);
}

void AlienView::reinit()
{
    m_player.reinit();
    m_open = false;
}

void AlienView::update()
{
    if (m_open)
        body.sound().play(sound_of_view);
}

void AlienView::open()
{
    // The actor can be gone while the creature is still being updated (death, level change).
    if (m_open || !Actor())
        return;
    m_player.install(Actor());
    m_player.dont_need_turn();

    if (!body.EnemyMan.get_enemy())
        body.EnemyMemory.learn(*Actor(), Perception::Source::script);

    m_hands.take({.owner = hands::Owner::Beast});

    screen::lend_eyes(body.ID(), true);

    CameraRig& cameras = Actor()->Cameras();
    m_picture_id = cameras.RequestPPEffectorId();
    m_effector_pp = xr_new<CAlienEffectorPP>(m_picture, m_picture_id);
    cameras.AddPPEffector(m_effector_pp);

    m_camera_id = cameras.RequestCamEffectorId();
    cameras.AddCamEffector(xr_new<CAlienEffector>(m_camera_id, &body));

    body.state_invisible = true;
    body.setVisible(false);
    m_open = true;
}

void AlienView::close()
{
    if (!m_open)
        return;

    if (m_player.is_controlling())
        m_player.release();
    m_hands.give_back();
    screen::lend_eyes(body.ID(), false);

    // Without the actor the rest is still to be done.
    if (Actor())
    {
        Actor()->Cameras().RemoveCamEffector(m_camera_id);
        Actor()->Cameras().RemovePPEffector(m_picture_id);
    }
    if (m_effector_pp)
        m_effector_pp->Destroy();
    m_effector_pp = nullptr;

    m_open = false;
    body.state_invisible = false;
    body.setVisible(true);
}
