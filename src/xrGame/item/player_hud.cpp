#include "StdAfx.h"
#include "item/player_hud.h"
#include "xrCore/Prof.h"
#include "item/HudItem.h"
#include "xrUICore/ui_base.h"
#include "item/physic_item.h"
#include "item/ActorEffector.h"
#include "item/WeaponMagazinedWGrenade.h" // XXX: move somewhere
#include "level/GamePersistent.h"
#include "xrAssets/Lane.h"
#include "xrCore/Animation/Motion.hpp"
#include "item/CameraEffector.h"
#include "item/firedeps.h"
#include "object/GameObject.h"
#include "item/InHands.h"
#include "object/IPlayer.h"
#include "object/Level.h"
#include "item/Weapon.h"
#include "xrCore/MotionFlags.h"
#include "xrEngine/CustomHUD.h"
#include "xrEngine/IGame_Level.h"
#include "object/entity_alive.h"

player_hud* g_player_hud = nullptr;

// Scene knobs (console, console_commands.cpp): the scene item seat corrections laid over the
// section values, the seat slide speeds (in slow so the hand does not peck at the start, out
// fast because a finished cycle only has to return to the weapon) and the cycle trace.
Fvector g_hud_scene_item_pos_adj{};
Fvector g_hud_scene_item_rot_adj{};
float g_hud_scene_item_scale_adj = 1.f;
float g_hud_scene_seat_in = 2.5f;
float g_hud_scene_seat_out = 9.f;
int g_hud_scene_dbg = 0;

float CalcMotionSpeed(const shared_str& anim_name, const float anim_speed)
{
    // Apply custom animation speeds / configuration only for singleplayer games.
    // Fast reloading / showing / hiding animation does not seem fair.
    return anim_speed;
}

const player_hud_motion* player_hud_motion_container::find_motion(const shared_str& name) const
{
    const auto it = m_anims.find(name);
    return it != m_anims.end() ? &it->second : nullptr;
}

void player_hud_motion_container::load(IKinematicsAnimated* model, const shared_str& sect, u32* missing)
{
    m_anims.clear();
    m_missing.clear();
    const CInifile::Sect& _sect = pSettings->r_section(sect);

    for (const auto& [name, anm] : _sect.Data)
    {
        if (0 == strncmp(name.c_str(), "anm_", sizeof("anm_") - 1))
        {
            player_hud_motion pm;

            if (_GetItemCount(anm.c_str()) == 1)
            {
                pm.m_base_name = anm;
                pm.m_additional_name = anm;
                pm.m_anim_speed = 1.f;
            }
            else
            {
                R_ASSERT2(_GetItemCount(anm.c_str()) <= 3, anm.c_str());
                string512 str_item;
                _GetItem(anm.c_str(), 0, str_item);
                pm.m_base_name = str_item;

                _GetItem(anm.c_str(), 1, str_item);
                pm.m_additional_name = xr_strlen(str_item) > 0 ? str_item : pm.m_base_name;

                _GetItem(anm.c_str(), 2, str_item);
                pm.m_anim_speed = xr_strlen(str_item) > 0 ? float(atof(str_item)) : 1.f;
            }

            // and load all motions for it
            for (u32 i = 0; i <= g_hands_data->motion_variants; ++i)
            {
                string512 buff;
                if (i == 0)
                    xr_strcpy(buff, pm.m_base_name.c_str());
                else
                    xr_sprintf(buff, "%s%d", pm.m_base_name.c_str(), i);

                MotionID motion_ID = model->ID_Cycle_Safe(buff);
                if (motion_ID.valid())
                {
                    pm.m_animations.emplace_back(motion_descr{ std::move(motion_ID), buff });
                }
            }
            if (pm.m_animations.empty())
            {
                if (missing)
                    ++*missing;
                else
                    Msg("! [hud] motion [%s] of [%s] is not in the hands model, skipped", pm.m_base_name.c_str(),
                        sect.c_str());
                m_missing.insert(name);
                continue;
            }

            m_anims.emplace(name, std::move(pm));
        }
    }
}

Fvector& attachable_hud_item::hands_attach_pos() { return m_measures.m_hands_attach[0]; }
Fvector& attachable_hud_item::hands_attach_rot() { return m_measures.m_hands_attach[1]; }

void attachable_hud_item::offset_hands(u8 idx, float share, Fmatrix& hands) const
{
    Fvector place = m_measures.offset(0, idx);
    Fvector turn = m_measures.offset(1, idx);
    place.mul(share);
    turn.mul(share);
    hud_move(hands, {place, turn});
}

void attachable_hud_item::set_bone_visible(const shared_str& bone_name, BOOL bVisibility, BOOL bSilent)
{
    const u16 bone_id = m_model->LL_BoneID(bone_name);
    if (bone_id == BI_NONE)
    {
        if (bSilent)
            return;
        R_ASSERT2(false, make_string("model [%s] has no bone [%s]", m_visual_name.c_str(), bone_name.c_str()).c_str());
    }
    const BOOL bVisibleNow = m_model->LL_GetBoneVisible(bone_id);
    if (bVisibleNow != bVisibility)
        m_model->LL_SetBoneVisible(bone_id, bVisibility, TRUE);
}

void attachable_hud_item::advance()
{
    if (IKinematicsAnimated* animated = m_model->dcast_PKinematicsAnimated())
        animated->UpdateTracks();
}

void attachable_hud_item::pose()
{
    if (GamePersistent().IsTuningHud())
        m_measures.update(m_attach_offset);
    m_parent->calc_transform(m_attach_place_idx, m_attach_offset, m_item_transform);
    m_model->CalculateBones(TRUE);
}

void attachable_hud_item::update_hud_additional(const Fmatrix& view, float aim, Fmatrix& hands)
{
    if (!m_parent_hud_item)
        return;
    m_parent_hud_item->UpdateHudAdditonal(hands);
    // Last of all: it moves the item as every other addition left it.
    m_obstacle.apply(*this, view, aim, hands);
}

hud_offset attachable_hud_item::lean() const
{
    const Fvector& lean_pos = m_measures.m_lean_offset[0];
    const Fvector& lean_rot = m_measures.m_lean_offset[1];
    if (lean_pos.square_magnitude() < EPS_S && lean_rot.square_magnitude() < EPS_S)
        return {};
    const IPlayer* const actor = m_parent_hud_item ? m_parent_hud_item->HoldingActor() : nullptr;
    if (!actor)
        return {};
    const float out = actor->LookoutFactor();
    // the left-handed hud comes in mirrored on x, which turns the side offsets over
    const float side = out * g_hud_mirror, k = _abs(out);
    return {
        .place{lean_pos.x * side, lean_pos.y * k, lean_pos.z * k},
        .turn{lean_rot.x * k, lean_rot.y * side, lean_rot.z * side},
    };
}

void attachable_hud_item::setup_firedeps(firedeps& fd)
{
    m_parent->pose();
    // A bone of the item may have been shown or hidden since.
    m_model->CalculateBones(TRUE);
    // fire point&direction
    if (m_measures.m_prop_flags.test(hud_item_measures::e_fire_point))
    {
        Fmatrix& fire_mat = m_model->LL_GetTransform(m_measures.m_fire_bone);
        fire_mat.transform_tiny(fd.vLastFP, m_measures.m_fire_point_offset);
        m_item_transform.transform_tiny(fd.vLastFP);

        fd.vLastFD.set(0.f, 0.f, 1.f);
        m_item_transform.transform_dir(fd.vLastFD);
        VERIFY(_valid(fd.vLastFD));
        VERIFY(_valid(fd.vLastFD));

        fd.m_FireParticlesXForm.identity();
        fd.m_FireParticlesXForm.k.set(fd.vLastFD);
        Fvector::generate_orthonormal_basis_normalized(
            fd.m_FireParticlesXForm.k, fd.m_FireParticlesXForm.j, fd.m_FireParticlesXForm.i);
        VERIFY(_valid(fd.m_FireParticlesXForm));
    }

    if (m_measures.m_prop_flags.test(hud_item_measures::e_fire_point2))
    {
        Fmatrix& fire_mat = m_model->LL_GetTransform(m_measures.m_fire_bone2);
        fire_mat.transform_tiny(fd.vLastFP2, m_measures.m_fire_point2_offset);
        m_item_transform.transform_tiny(fd.vLastFP2);
        VERIFY(_valid(fd.vLastFP2));
        VERIFY(_valid(fd.vLastFP2));
    }

    if (m_measures.m_prop_flags.test(hud_item_measures::e_shell_point))
    {
        Fmatrix& fire_mat = m_model->LL_GetTransform(m_measures.m_shell_bone);
        fire_mat.transform_tiny(fd.vLastSP, m_measures.m_shell_point_offset);
        m_item_transform.transform_tiny(fd.vLastSP);
        VERIFY(_valid(fd.vLastSP));
        VERIFY(_valid(fd.vLastSP));
    }
}

CHudItem* attachable_hud_item::inventory_item() const
{
    return m_parent_hud_item ? m_parent_hud_item->cast_hud_item() : nullptr;
}

bool attachable_hud_item::need_renderable() const { return m_parent_hud_item->need_renderable(); }

bool attachable_hud_item::render_item_ui_query() const { return m_parent_hud_item->render_item_3d_ui_query(); }
void attachable_hud_item::render_item_ui() const { m_parent_hud_item->render_item_3d_ui(); }

// A placement key has two forms, one per shape of the screen. A section tuned on one kind of screen
// often has that form alone: the form asked for is read, else the other one. With neither the read
// stops the game with its usual words.
static Fvector read_by_shape(const shared_str& sect_name, pcstr key, bool is_16x9)
{
    string128 asked, other;
    strconcat(asked, key, is_16x9 ? "_16x9" : "");
    strconcat(other, key, is_16x9 ? "" : "_16x9");
    if (!pSettings->line_exist(sect_name, asked) && pSettings->line_exist(sect_name, other))
        return pSettings->r_fvector3(sect_name, other);
    return pSettings->r_fvector3(sect_name, asked);
}

// The same for a placement a section may leave out altogether.
static std::optional<Fvector> read_by_shape_if_there(const shared_str& sect_name, pcstr key, bool is_16x9)
{
    string128 asked, other;
    strconcat(asked, key, is_16x9 ? "_16x9" : "");
    strconcat(other, key, is_16x9 ? "" : "_16x9");
    if (pSettings->line_exist(sect_name, asked))
        return pSettings->r_fvector3(sect_name, asked);
    if (pSettings->line_exist(sect_name, other))
        return pSettings->r_fvector3(sect_name, other);
    return std::nullopt;
}

const Fvector& hud_item_measures::offset(size_t part, u8 idx) const
{
    if (idx < hands_offset::scope)
        return m_hands_offset[part][idx];
    const std::optional<Fvector>& own = m_scope_offset[part][idx - hands_offset::scope];
    return own ? *own : m_hands_offset[part][hands_offset::aim];
}

Fmatrix hud_item_measures::load(const shared_str& sect_name, IKinematics* K)
{
    const bool is_16x9 = UICore::is_widescreen();

    m_hands_attach[0] = read_by_shape(sect_name, "hands_position", is_16x9);
    m_hands_attach[1] = read_by_shape(sect_name, "hands_orientation", is_16x9);

    m_item_attach[0] = pSettings->r_fvector3(sect_name, "item_position");
    m_item_attach[1] = pSettings->r_fvector3(sect_name, "item_orientation");

    Fmatrix attach_offset;
    update(attach_offset);

    shared_str bone_name;
    m_prop_flags.set(e_fire_point, pSettings->line_exist(sect_name, "fire_bone"));
    if (m_prop_flags.test(e_fire_point))
    {
        bone_name = pSettings->r_string(sect_name, "fire_bone");
        m_fire_bone = K->LL_BoneID(bone_name);
        m_fire_point_offset = pSettings->r_fvector3(sect_name, "fire_point");
    }
    else
        m_fire_point_offset = {};

    m_prop_flags.set(e_fire_point2, pSettings->line_exist(sect_name, "fire_bone2"));
    if (m_prop_flags.test(e_fire_point2))
    {
        bone_name = pSettings->r_string(sect_name, "fire_bone2");
        m_fire_bone2 = K->LL_BoneID(bone_name);
        m_fire_point2_offset = pSettings->r_fvector3(sect_name, "fire_point2");
    }
    else
        m_fire_point2_offset = {};

    m_prop_flags.set(e_shell_point, pSettings->line_exist(sect_name, "shell_bone"));
    if (m_prop_flags.test(e_shell_point))
    {
        bone_name = pSettings->r_string(sect_name, "shell_bone");
        m_shell_bone = K->LL_BoneID(bone_name);
        m_shell_point_offset = pSettings->r_fvector3(sect_name, "shell_point");
    }
    else
        m_shell_point_offset = {};

    m_hands_offset[0][0] = {};
    m_hands_offset[1][0] = {};

    m_hands_offset[0][1] = read_by_shape(sect_name, "aim_hud_offset_pos", is_16x9);
    m_hands_offset[1][1] = read_by_shape(sect_name, "aim_hud_offset_rot", is_16x9);

    m_hands_offset[0][2] = read_by_shape_if_there(sect_name, "gl_hud_offset_pos", is_16x9).value_or(m_hands_offset[0][1]);
    m_hands_offset[1][2] = read_by_shape_if_there(sect_name, "gl_hud_offset_rot", is_16x9).value_or(m_hands_offset[1][1]);

    for (size_t place = 0; place < hands_offset::scopes; ++place)
    {
        string64 key;
        xr_sprintf(key, "scope%zu_hud_offset_pos", place + 1);
        m_scope_offset[0][place] = read_by_shape_if_there(sect_name, key, is_16x9);
        xr_sprintf(key, "scope%zu_hud_offset_rot", place + 1);
        m_scope_offset[1][place] = read_by_shape_if_there(sect_name, key, is_16x9);
    }

    m_lean_offset[0] = read_by_shape_if_there(sect_name, "lean_hud_offset_pos", is_16x9).value_or(Fvector{});
    m_lean_offset[1] = read_by_shape_if_there(sect_name, "lean_hud_offset_rot", is_16x9).value_or(Fvector{});

    R_ASSERT2(pSettings->line_exist(sect_name, "fire_point") == pSettings->line_exist(sect_name, "fire_bone"),
        sect_name.c_str());
    R_ASSERT2(pSettings->line_exist(sect_name, "fire_point2") == pSettings->line_exist(sect_name, "fire_bone2"),
        sect_name.c_str());
    R_ASSERT2(pSettings->line_exist(sect_name, "shell_point") == pSettings->line_exist(sect_name, "shell_bone"),
        sect_name.c_str());

    load_inertion_params(sect_name);

    return attach_offset;
}

Fmatrix hud_item_measures::load_monolithic(const shared_str& sect_name, IKinematics* K, CHudItem* owner)
{
    m_item_attach[0] = pSettings->r_fvector3(sect_name, "position");
    m_item_attach[1] = pSettings->r_fvector3(sect_name, "orientation");

    Fmatrix attach_offset;
    update(attach_offset);

    // fire bone
    if (auto* wpn = smart_cast<CWeapon*>(owner))
    {
        cpcstr fire_bone = pSettings->r_string(sect_name, "fire_bone");
        m_fire_bone = K->LL_BoneID(fire_bone);
        if (m_fire_bone >= K->LL_BoneCount())
            xrDebug::Fatal(DEBUG_INFO, "There is no '%s' bone for weapon '%s'.", fire_bone, sect_name.c_str());
        m_fire_bone2 = m_fire_bone;
        m_shell_bone = m_fire_bone;

        m_fire_point_offset = pSettings->r_fvector3(sect_name, "fire_point");
        m_fire_point2_offset = pSettings->read_if_exists<Fvector3>(sect_name, "fire_point2", m_fire_point_offset);

        if (pSettings->line_exist(owner->object().cNameSect(), "shell_particles"))
            m_shell_point_offset = pSettings->r_fvector3(sect_name, "shell_point");
        else
            m_shell_point_offset.set(0, 0, 0);

        m_hands_offset[0][0] = {};
        m_hands_offset[1][0] = {};

        if (wpn->IsZoomEnabled())
        {
            const auto load_zoom_offsets = [&](pcstr prefix, Fvector3& position, Fvector3& rotation)
            {
                string256 full_name;
                position = pSettings->r_fvector3(sect_name, strconcat(full_name, prefix, "zoom_offset"));
                rotation.x = pSettings->r_float(sect_name, strconcat(full_name, prefix, "zoom_rotate_x"));
                rotation.y = pSettings->r_float(sect_name, strconcat(full_name, prefix, "zoom_rotate_y"));
                rotation.z = pSettings->read_if_exists<float>(sect_name, strconcat(full_name, prefix, "zoom_rotate_z"), 0.f);
            };
            load_zoom_offsets("", m_hands_offset[0][1], m_hands_offset[1][1]);
            if (smart_cast<CWeaponMagazinedWGrenade*>(wpn))
            {
                load_zoom_offsets("grenade_", m_hands_offset[0][2], m_hands_offset[1][2]);
                if (wpn->GrenadeLauncherAttachable())
                    load_zoom_offsets("grenade_normal_", m_hands_offset[0][1], m_hands_offset[1][1]);
            }
        }
    }
    else
    {
        m_fire_bone  = BI_NONE;
        m_fire_bone2 = BI_NONE;
        m_shell_bone = BI_NONE;

        m_fire_point_offset  = {};
        m_fire_point2_offset = {};
        m_shell_point_offset = {};
    }

    const bool is_16x9 = UICore::is_widescreen();
    m_lean_offset[0] = read_by_shape_if_there(sect_name, "lean_hud_offset_pos", is_16x9).value_or(Fvector{});
    m_lean_offset[1] = read_by_shape_if_there(sect_name, "lean_hud_offset_rot", is_16x9).value_or(Fvector{});

    load_inertion_params(sect_name);

    return attach_offset;
}

hud_item_measures::inertion_params hud_item_measures::inertion_params::usual()
{
    inertion_params params;
    params.m_pitch_offset_d = g_hands_follow_usual->pitch_offset_forward;
    params.m_origin_offset = g_hands_follow_usual->inertion_origin_offset;
    params.m_origin_offset_aim = g_hands_follow_usual->inertion_origin_aim_offset;
    params.m_tendto_speed = g_hands_follow_usual->inertion_tendto_speed;
    params.m_tendto_speed_aim = g_hands_follow_usual->inertion_tendto_aim_speed;
    return params;
}

void hud_item_measures::load_inertion_params(const shared_str& sect_name)
{
    m_inertion_params = inertion_params::usual();
    const auto read = [&](pcstr key, float& value) { value = READ_IF_EXISTS(pSettings, r_float, sect_name, key, value); };
    read("pitch_offset_right", m_inertion_params.m_pitch_offset_r);
    read("pitch_offset_up", m_inertion_params.m_pitch_offset_n);
    read("pitch_offset_forward", m_inertion_params.m_pitch_offset_d);
    read("pitch_offset_up_low_limit", m_inertion_params.m_pitch_low_limit);
    read("inertion_origin_offset", m_inertion_params.m_origin_offset);
    read("inertion_origin_aim_offset", m_inertion_params.m_origin_offset_aim);
    read("inertion_tendto_speed", m_inertion_params.m_tendto_speed);
    read("inertion_tendto_aim_speed", m_inertion_params.m_tendto_speed_aim);
}

void hud_item_measures::update(Fmatrix& attach_offset)
{
    Fvector ypr = m_item_attach[1];
    ypr.mul(PI / 180.f);
    attach_offset.setHPB(ypr.x, ypr.y, ypr.z);
    attach_offset.translate_over(m_item_attach[0]);
}

attachable_hud_item::~attachable_hud_item()
{
    IRenderVisual* v = m_model->dcast_RenderVisual();
    GEnv.Render->model_Delete(v);
}

attachable_hud_item::attachable_hud_item(player_hud* parent, const shared_str& sect_name, IKinematicsAnimated* hands_model)
    : m_parent(parent), m_sect_name(sect_name)
{
    // Visual
    if (pSettings->line_exist(m_sect_name, "item_visual"))
    {
        m_monolithic = false;
        m_visual_name = pSettings->r_string(m_sect_name, "item_visual");
    }
    else if (pSettings->line_exist(m_sect_name, "visual"))
    {
        m_monolithic = true;
        m_visual_name = pSettings->r_string(m_sect_name, "visual");
    }
    R_ASSERT3(!m_visual_name.empty(), "Missing 'item_visual' from weapon hud section.", m_sect_name.c_str());

    m_model = smart_cast<IKinematics*>(GEnv.Render->model_Create(m_visual_name.c_str()));
    if (IKinematicsAnimated* ka = m_model ? m_model->dcast_PKinematicsAnimated() : nullptr)
        ka->LL_KeepAuthoredBlends();

    m_attach_place_idx = pSettings->read_if_exists<u16>(m_sect_name, "attach_place_idx", 0);

    IKinematicsAnimated* animatedHudItem;
    if (!m_monolithic && hands_model)
        animatedHudItem = hands_model;
    else
        animatedHudItem = smart_cast<IKinematicsAnimated*>(m_model);

    m_hand_motions.load(animatedHudItem, m_sect_name);
    reload_measures();
}

// A non-monolithic item plays cycles that belong to the HANDS model, and it binds their ids
// once, when the pool creates it. The pool outlives the hands: an outfit with its own
// player_hud_section replaces the model mid-game, and a set trimmed
// to fewer motion slots than the one the ids came from turns every one of them into an
// out-of-bounds index. Rebound here against the model that is actually loaded; cycles the new
// rig does not have simply go, and come back when the old rig does.
void attachable_hud_item::rebind_hand_motions(IKinematicsAnimated* hands_model)
{
    // A monolithic item carries its own visual and its own motions; the hands are not involved.
    if (m_monolithic || !hands_model)
        return;

    u32 missing = 0;
    m_hand_motions.load(hands_model, m_sect_name, &missing);
    if (missing)
        Msg("* [hud] item [%s]: %u cycle(s) are not in the hands model now, %u left",
            m_sect_name.c_str(), missing, u32(m_hand_motions.m_anims.size()));
}

// The left hand has cycles of its own for a wide screen.
void attachable_hud_item::alias_here(string256& alias, pcstr name) const
{
    xr_sprintf(alias, "%s%s", name, m_attach_place_idx == 1 && UICore::is_widescreen() ? "_16x9" : "");
}

bool attachable_hud_item::has_cycle(pcstr alias) const
{
    string256 here;
    alias_here(here, alias);
    return m_hand_motions.find_motion(here);
}

bool attachable_hud_item::cycle_missing(const shared_str& anm_name_b) const
{
    string256 alias;
    alias_here(alias, anm_name_b.c_str());
    return m_hand_motions.m_missing.find(alias) != m_hand_motions.m_missing.end();
}

float attachable_hud_item::cycle_speed(pcstr alias) const
{
    string256 here;
    alias_here(here, alias);
    const player_hud_motion* const motion = m_hand_motions.find_motion(here);
    return motion ? CalcMotionSpeed(motion->m_base_name, motion->m_anim_speed) : 1.f;
}

float attachable_hud_item::own_cycle_start(IKinematicsAnimated& model, const MotionID& motion, bool carried) const
{
    if (m_monolithic)
        return carried ? hud_cycle_start(model, BI_NONE, motion, m_model->LL_GetBonesVisible()) : 0.f;
    CMotionDef* const def = model.LL_GetMotionDef(motion);
    if (!def || def->StopAtEnd())
        return 0.f;
    // A cycle of its own length may come round while that of the hands does not.
    const u32 frames = model.LL_MotionFrames(motion);
    const float period = frames > 1 ? float(frames - 1) / SAMPLE_FPS : 0.f;
    return period > EPS_S ? std::fmod(m_parent->cycle_start(), period) : 0.f;
}

void attachable_hud_item::reload_measures()
{
    if (m_monolithic)
        m_attach_offset = m_measures.load_monolithic(m_sect_name, m_model, inventory_item());
    else
        m_attach_offset = m_measures.load(m_sect_name, m_model);
    m_obstacle.load(m_sect_name, *m_model);
}

u32 attachable_hud_item::anim_play(
    const shared_str& anm_name_b, BOOL bMixIn, const CMotionDef*& md, u8& rnd_idx, hud_takeover takeover)
{
    string256 anim_name_r;
    alias_here(anim_name_r, anm_name_b.c_str());

    const player_hud_motion* anm = m_hand_motions.find_motion(anim_name_r);
    // The cycles of a non-monolithic item live in the hands' rig, and an outfit brings another one: an item in the hands
    // of a rig that does not carry its cycles plays nothing and says so.
    if (!anm || anm->m_animations.empty())
    {
        Msg("! [hud] item [%s] has no cycle [%s] in the hands model - nothing played",
            m_sect_name.c_str(), anim_name_r);
        md = nullptr;
        rnd_idx = 0;
        return 0;
    }

    // Draw and holster animations run at their configured speed. Scaling them by the item's
    // control inertion made heavy weapons slow to raise and, with that, slow to fire; the
    // balance of that Dead Air 1.0 mechanic does not hold up, so it is not applied here.
    const float speed = CalcMotionSpeed(anm->m_base_name, anm->m_anim_speed);

    rnd_idx = u8(Random.randI(s32(anm->m_animations.size())));
    const motion_descr& M = anm->m_animations[rnd_idx];

    IKinematicsAnimated* ka = smart_cast<IKinematicsAnimated*>(m_model);

    if (g_hud_scene_dbg)
        Msg("~ [hud-scene] item [%s] plays [%s] (place %u, mix %d, scene %s)", m_sect_name.c_str(), anim_name_r,
            u32(m_attach_place_idx), int(bMixIn), m_parent->scene_active() ? "ON" : "off");

    const u32 ret =
        m_parent->anim_play(m_attach_place_idx, M.mid, bMixIn, md, speed, m_monolithic ? ka : nullptr, takeover);

    if (ka)
    {
        shared_str item_anm_name;
        if (anm->m_base_name != anm->m_additional_name)
            item_anm_name = anm->m_additional_name;
        else
            item_anm_name = M.name;

        MotionID M2 = ka->ID_Cycle_Safe(item_anm_name);
        if (!M2.valid())
            M2 = ka->ID_Cycle_Safe(g_hands_data->item_motion.c_str());
        else if (bDebug)
            Msg("playing item animation [%s]", item_anm_name.c_str());

        R_ASSERT4(M2.valid(), "model has no such motion", m_visual_name.c_str(), g_hands_data->item_motion.c_str());

        if (!m_monolithic && !m_still_root)
            m_still_root = m_model->AddLayer({.bone = m_model->LL_GetBoneRoot(), .kind = poses::LayerKind::ModelPlace});

        // Hands and item pass into it together: which way is told by the motion of the hands.
        IKinematicsAnimated* const hands = m_monolithic ? ka : m_parent->hands_model();
        const bool carried = bMixIn && hands && hud_cycle_carried(*hands, M.mid, takeover);
        const float start = own_cycle_start(*ka, M2, carried);
        const float within = carried ? g_hands_data->carry_time : -1.f;
        const u16 pc = ka->partitions().count();
        for (u16 pid = 0; pid < pc; ++pid)
        {
            const BlendRef B = play_hud_cycle(m_sect_name.c_str(), *ka, pid, M2, bMixIn, speed, start, within);
            R_ASSERT(B);
        }
    }

    R_ASSERT2(m_parent_hud_item, "parent hud item is NULL");
    IPlayer* const current_actor = m_parent_hud_item->HoldingActor();
    if (current_actor && &current_actor->body() == Level().CurrentEntity())
    {
        CameraRig& cameras = current_actor->Cameras();
        cameras.RemoveCamEffector(eCEWeaponAction);
        cameras.RemoveCamEffector(eCEWeaponActionHud);
        const auto start = [&](pcstr suffix, ECamEffectorType type, bool with_hands, bool looped)
        {
            string_path file, name;
            strconcat(name, "camera_effects" DELIMITER "weapon" DELIMITER, M.name.c_str(), suffix);
            if (!FS.exist(file, "$game_anims$", name))
                return;
            auto* const motion = xr_new<CAnimatorCamEffector>();
            motion->SetType(type);
            motion->SetHudAffect(with_hands);
            motion->SetCyclic(looped);
            motion->Start(name);
            cameras.AddCamEffector(motion);
        };
        start(".anm", eCEWeaponAction, false, false);
        start("_hud.anm", eCEWeaponActionHud, true, false);
        start("_cyclic.anm", eCEWeaponAction, false, true);
        start("_hud_cyclic.anm", eCEWeaponActionHud, true, true);
    }
    return ret;
}

player_hud::~player_hud()
{
    scene_item_release();
    drop_body_item();
    release_hands();

    for (auto& [name, item] : m_pool)
    {
        xr_delete(item);
    }
    m_pool.clear();
}

void player_hud::release_hands()
{
    for (IKinematicsAnimated* model : { m_hands.model(), m_hands.left_motions() })
    {
        if (model)
        {
            IRenderVisual* v = model->dcast_RenderVisual();
            GEnv.Render->model_Delete(v);
        }
    }
    m_hands = {};
    m_ancors.clear();
}

void player_hud::load(const shared_str& player_hud_sect)
{
    if (player_hud_sect == m_sect_name)
        return;

    m_sect_name = player_hud_sect;

    const bool reloaded = bool(m_hands);
    release_hands();
    if (pSettings->section_exist(m_sect_name))
    {
        const shared_str& model_name = pSettings->r_string(m_sect_name, "visual");
        // The left hand's motions are the same model: a cycle of a scene is there for both hands or for none.
        const xr_vector<shared_str> motions = hands_motions(model_name.c_str());
        const auto create = [&]
        { return smart_cast<IKinematicsAnimated*>(GEnv.Render->model_Create(model_name.c_str(), motions)); };
        IKinematicsAnimated* const model = create();
        m_hands.take(model_name.c_str(), model, create());
        R_ASSERT3(m_hands, "The hands have no motions", model_name.c_str());
        load_ancors();
    }
    else
        Msg("! [hud] there is no section [%s], the player is left without hands", m_sect_name.c_str());

    // A hands model change invalidates every cached motion id bound against the hands: the
    // scene cycles, and every item the pool is holding. The pool is keyed by section and lives
    // as long as the hud does, so without this an item met after the swap plays ids that index
    // the model that has just been deleted.
    m_scene_motions.clear();
    for (auto& [name, item] : m_pool)
    {
        // A section the pool refused (no visual on disk) is remembered as a null so it is
        // not looked for again.
        if (item)
            item->rebind_hand_motions(m_hands.model());
    }

    m_pose_due = true;
    if (!reloaded && m_hands)
    {
        m_hands.model()->PlayCycle(g_hands_data->first_motion.c_str());
        m_hands.left_motions()->PlayCycle(g_hands_data->first_motion.c_str());
    }
    if (m_attached_items[1])
        m_attached_items[1]->m_parent_hud_item->on_a_hud_attach();
    if (m_attached_items[0])
        m_attached_items[0]->m_parent_hud_item->on_a_hud_attach();

    // The scene's cycle was playing on the models just deleted.
    if (m_scene_hand != hud_hands::none)
        hands_given();
    if (m_body_cycle)
        lay_body_cycle();
}

Fvector player_hud::attach_pos(u8 part) const
{
    if (m_attached_items[part])
        return m_attached_items[part]->hands_attach_pos();
    if (m_attached_items[part ? 0 : 1])
        return m_attached_items[part ? 0 : 1]->hands_attach_pos();
    return m_scene_hands_pos;
}

Fvector player_hud::attach_rot(u8 part) const
{
    if (m_attached_items[part])
        return m_attached_items[part]->hands_attach_rot();
    if (m_attached_items[part ? 0 : 1])
        return m_attached_items[part ? 0 : 1]->hands_attach_rot();
    return m_scene_hands_rot;
}

// The places are written for one shape of the screen or the other.
void player_hud::OnUIReset()
{
    for (attachable_hud_item* item : m_attached_items)
    {
        if (item)
            item->reload_measures();
    }
    if (m_scene_on)
        read_scene_seat();
    if (m_body_cycle)
        read_body_seat();
    m_pose_due = true;
}

void player_hud::load_ancors()
{
    const CInifile::Sect& _sect = pSettings->r_section(m_sect_name);
    for (const auto& [name, bone] : _sect.Data)
    {
        if (0 == strncmp(name.c_str(), "ancor_", sizeof("ancor_") - 1))
        {
            m_ancors.emplace_back(m_hands.model()->dcast_PKinematics()->LL_BoneID(bone));
        }
    }
}

bool player_hud::render_item_ui_query() const
{
    bool res = false;
    if (m_attached_items[0])
        res |= m_attached_items[0]->render_item_ui_query();

    if (m_attached_items[1])
        res |= m_attached_items[1]->render_item_ui_query();

    return res;
}

void player_hud::render_item_ui() const
{
    if (m_attached_items[0])
        m_attached_items[0]->render_item_ui();

    if (m_attached_items[1])
        m_attached_items[1]->render_item_ui();
}

void player_hud::scene_parts(IRenderable& owner, SceneParts& hands) const
{
    const attachable_hud_item* item0 = m_attached_items[0];
    const attachable_hud_item* item1 = m_attached_items[1];

    // A scene draws the hands by itself: it parks the weapon first and then asks for a cycle, so
    // "no item, nothing to draw" would leave a playing scene invisible.
    const bool scene = scene_shown();
    if (!scene && !m_body_cycle && !(item0 && item0->need_renderable()) && !(item1 && item1->need_renderable()))
        return;

    if (m_hands)
        hands.add(owner, m_hands.model()->dcast_RenderVisual(), m_hands.place(hud_hands::right), ScenePart::Hands);
    if (m_body_cycle)
    {
        if (m_body_item.visual)
            hands.add(owner, m_body_item.visual, m_body_item.place, ScenePart::Hands);
        return;
    }

    // A two-hand scene owns the hands whole: the weapon is put away logically but its hud item
    // stays attached, and drawing it would put the knife over the scene. A one-hand scene keeps
    // the weapon in the other hand, so it is drawn. need_renderable is not the test - it is
    // about the scope zoom, not about a holstered item.
    if (!scene || m_scene_plays != hud_hands::both)
    {
        for (const attachable_hud_item* item : { item0, item1 })
        {
            if (item && item->m_model)
                hands.add(item->m_parent_hud_item->DrawnAs(owner), item->m_model->dcast_RenderVisual(),
                    item->m_item_transform, ScenePart::Hands);
        }
    }

    if (scene)
        hands.add(owner, m_scene_item_visual, m_scene_item_transform, ScenePart::Hands);
}

u32 player_hud::motion_length(const shared_str& anim_name, const shared_str& hud_name, const CMotionDef*& md)
{
    // no definition unless one is found: a stale one kept from the last motion read its marks
    md = nullptr;
    const float speed = CalcMotionSpeed(anim_name, 1.0f);
    attachable_hud_item* pi = create_hud_item(hud_name);
    if (!pi)
        return g_hands_data->missing_motion;
    const player_hud_motion* pm = pi->m_hand_motions.find_motion(anim_name);

    if (!pm)
        return g_hands_data->missing_motion;
    R_ASSERT2(pm,
        make_string("hudItem model [%s] has no motion with alias [%s]", hud_name.c_str(), anim_name.c_str()).c_str());
    IKinematicsAnimated* model = pi->m_monolithic ? smart_cast<IKinematicsAnimated*>(pi->m_model) : nullptr;
    return motion_length(pm->m_animations[0].mid, md, speed, model);
}

u32 player_hud::motion_length(const MotionID& M, const CMotionDef*& md, float speed, IKinematicsAnimated* itemModel) const
{
    IKinematicsAnimated* model = itemModel ? itemModel : m_hands.model();
    md = model ? model->LL_GetMotionDef(M) : nullptr;
    // An id the model will not have. VERIFY is nothing in a release build, so this read of a
    // null definition was the crash a player sent in: an item that is not in the hands asks
    // for the length of its own animation through the HANDS rig, and the rig had just been
    // replaced under it. A length of zero is what every caller already reads as "no animation".
    if (!md)
        return 0;
    if (md->flags & esmStopAtEnd)
    {
        const float length = float(model->LL_MotionFrames(M)) * SAMPLE_SPF;
        return iFloor(0.5f + 1000.f * length / (md->Dequantize(md->speed) * speed));
    }
    return 0;
}

void player_hud::update(const Fmatrix& cam_trans, const hud_body& body)
{
    const Prof::Zone zone("hands");

    // In slow, so the hand does not peck at the start; out fast, for it only has to return to the item.
    if (m_scene_hand != hud_hands::none)
        m_scene_seat_k += Device.fTimeDelta * g_hud_scene_seat_in;
    else
        m_scene_seat_k -= Device.fTimeDelta * g_hud_scene_seat_out;
    clamp(m_scene_seat_k, 0.f, 1.f);

    Fmatrix trans = cam_trans;
    // only while the first-person hud is what is seen: in third person or a vehicle the actor's
    // shadow and everything else stay as they are
    const IPlayer* const viewer = player_of(Level().CurrentViewEntity());
    g_hud_mirror = psHUD_Flags.test(HUD_LEFT_HANDED) && viewer && viewer->HUDview() ? -1.f : 1.f;
    if (g_hud_mirror < 0.f)
    {
        // faster than multiplication by flip matrix
        trans.i.x = -trans.i.x;
        trans.i.y = -trans.i.y;
        trans.i.z = -trans.i.z;
        trans._14_ = -trans._14_;
    }

    // Aiming with either hand raises the whole view: an item in the other hand straightens too.
    float aim = 0.f;
    for (const attachable_hud_item* item : m_attached_items)
    {
        if (item && item->m_parent_hud_item)
            aim = _max(aim, item->m_parent_hud_item->GetHudAimFactor());
    }
    const hud_offset rest = feel(trans, body, aim);
    m_free_sway.step(m_sources, rest);
    m_view = trans;
    // The hands of a body cycle keep to what the body does: a palm on the ground does not sway.
    if (m_body_cycle && m_body_cycle.placed)
        m_view = m_body_cycle.place;
    else if (!m_body_cycle)
        hud_move(m_view, m_free_sway.offset(aim));

    // Each item's additions go to its own hand; one item is held with both.
    for (const u8 hand : { hud_hands::right, hud_hands::left })
    {
        attachable_hud_item* const item = m_attached_items[hand];
        m_hand_view[hand] = m_view;
        if (!item)
        {
            m_sway[hand] = m_free_sway;
            continue;
        }
        hud_offset stands = item->lean();
        stands.place.add(rest.place);
        m_sway[hand].step(m_sources, stands);
        m_hand_view[hand] = trans;
        hud_move(m_hand_view[hand], m_sway[hand].offset(aim));
        item->update_hud_additional(trans, aim, m_hand_view[hand]);
    }
    attachable_hud_item* const item0 = m_attached_items[0];
    attachable_hud_item* const item1 = m_attached_items[1];
    if (item0 && !item1)
        m_hand_view[hud_hands::left] = m_hand_view[hud_hands::right];
    else if (item1 && !item0)
        m_hand_view[hud_hands::right] = m_hand_view[hud_hands::left];

    // The motions come to this moment before the items start the ones of this frame.
    if (m_hands)
        m_hands.advance();
    if (m_scene_item_model)
        m_scene_item_model->UpdateTracks();
    for (attachable_hud_item* item : { item0, item1 })
    {
        if (item)
            item->advance();
    }
    m_pose_due = true;
}

void player_hud::settle()
{
    // Without waiting for the script's stop: between the two the hands would hang in the last pose.
    if (m_scene_on && !scene_active())
        scene_leave_hands();
    m_director.settle();
}

void player_hud::pose()
{
    if (!m_pose_due)
        return;
    const Prof::Zone zone("hands' pose");
    m_pose_due = false;

    const attachable_hud_item* item0 = m_attached_items[0];
    const attachable_hud_item* item1 = m_attached_items[1];
    const bool monolithic = (item0 && item0->m_monolithic) || (item1 && item1->m_monolithic);
    if (!m_hands || monolithic)
        m_hands.stand(m_hand_view[hud_hands::right], m_hand_view[hud_hands::left]);
    else
    {
        m_hands.stand(hand_place(hud_hands::right), hand_place(hud_hands::left));
        m_hands.pose();
    }

    // What hangs on the hands comes after them.
    if (m_body_item.visual)
    {
        const bool anchored = m_body_item.anchor < m_ancors.size();
        m_body_item.place.mul(
            anchored ? m_hands.bone_place(hud_hands::right, m_ancors[m_body_item.anchor]) : m_hands.place(hud_hands::right),
            m_body_item.seat);
        if (IKinematics* const bones = m_body_item.visual->dcast_PKinematics())
            bones->CalculateBones(TRUE);
    }
    if (m_scene_item_visual)
    {
        scene_item_calc_transform();
        if (m_scene_item_model)
            m_scene_item_model->dcast_PKinematics()->CalculateBones(TRUE);
    }
    for (attachable_hud_item* item : m_attached_items)
    {
        if (item)
            item->pose();
    }
}

// Where the space of a hand stands: the view as the hand's item has moved it, and the seat its section gives.
Fmatrix player_hud::hand_place(u8 hand) const
{
    Fvector pos = attach_pos(hand), rot = attach_rot(hand);
    Fmatrix view = m_hand_view[hand];
    if (m_body_cycle)
    {
        pos = m_body_cycle.pos;
        rot = m_body_cycle.rot;
        view = m_view;
    }
    else if (scene_shown() && (m_scene_hand == hud_hands::both || (!m_attached_items[0] && !m_attached_items[1])))
    {
        // The scene owns both hands (or nothing is held): the seat is the scene's.
        pos = m_scene_hands_pos;
        rot = m_scene_hands_rot;
        view = m_view;
    }
    else if (m_scene_seat_k > 0.f && hand == (m_scene_plays == hud_hands::right ? hud_hands::right : hud_hands::left))
    {
        // One-hand scene: the hand it plays on slides to the scene's seat, the other stays on its item.
        pos.lerp(pos, m_scene_hands_pos, m_scene_seat_k);
        rot.lerp(rot, m_scene_hands_rot, m_scene_seat_k);
        view = m_view;
        view.inertion(m_hand_view[hand], m_scene_seat_k);
    }

    rot.mul(PI / 180.f);
    Fmatrix seat, place;
    seat.setHPB(rot.x, rot.y, rot.z);
    seat.translate_over(pos);
    place.mul(view, seat);
    return place;
}

// A hand a scene plays on is not the items' to take.
void player_hud::play_on_hands(u8 hand, const MotionID& motion, bool mix, float speed, float start, float within)
{
    if (m_body_cycle || m_scene_hand == hud_hands::both || m_scene_hand == hand)
        return;
    if (hand == hud_hands::both && m_scene_hand != hud_hands::none)
        hand = m_scene_hand == hud_hands::left ? hud_hands::right : hud_hands::left;
    m_hands.play(hand, motion, mix, speed, start, within);
}

player_hud_motion_container& player_hud::scene_motions(const shared_str& sect)
{
    auto it = m_scene_motions.find(sect);
    if (it == m_scene_motions.end())
    {
        player_hud_motion_container container;
        container.load(m_hands.model(), sect);
        it = m_scene_motions.emplace(sect, std::move(container)).first;
    }
    return it->second;
}

u32 player_hud::scene_motion_length(pcstr section, pcstr anim, float speed)
{
    if (!m_hands || !section || !anim)
        return 0;

    const shared_str sect(section);
    if (!pSettings->section_exist(sect))
        return 0;

    const player_hud_motion* motion = scene_motions(sect).find_motion(anim);
    if (!motion || motion->m_animations.empty())
        return 0;

    const CMotionDef* md = nullptr;
    return motion_length(motion->m_animations[0].mid, md, speed > 0.f ? speed : 1.f, nullptr);
}

void player_hud::scene_item_calc_transform()
{
    // The seat matrix is rebuilt every frame so the console corrections lie on top of the
    // section values while tuning.
    {
        Fvector ypr = m_scene_item_rot;
        ypr.add(g_hud_scene_item_rot_adj);
        ypr.mul(PI / 180.f);
        m_scene_item_offset.setHPB(ypr.x, ypr.y, ypr.z);

        Fvector pos = m_scene_item_pos;
        pos.add(g_hud_scene_item_pos_adj);
        m_scene_item_offset.translate_over(pos);

        const float sc = m_scene_item_scale * g_hud_scene_item_scale_adj;
        if (!fsimilar(sc, 1.f))
        {
            Fmatrix S;
            S.scale(sc, sc, sc);
            m_scene_item_offset.mulB_43(S);
        }
    }

    if (m_scene_item_attached)
    {
        // The item hangs on the hand that plays. lh_lead_gun asks for the weapon grip
        // (anchor 0, the right hand) whatever hand plays.
        const u16 idx = m_scene_item_lead_gun ? u16(0) : m_scene_item_attach;
        const u8 hand = !m_scene_item_lead_gun && m_scene_hand == hud_hands::left ? hud_hands::left : hud_hands::right;
        const bool anchored = m_hands && idx < m_ancors.size();
        m_scene_item_transform.mul(anchored ? m_hands.bone_place(hand, m_ancors[idx]) : m_hands.place(hand), m_scene_item_offset);
    }
    else
        m_scene_item_transform.mul(m_hands.place(hud_hands::right), m_scene_item_offset);
}

// Is the visual this hud section names actually on disk? The model pool answers a miss with
// a fatal, which is right for level geometry and wrong for an item: a mod that ships a knife
// section without its hud model took the whole game down the moment the player drew it. The
// search is the pool's own: the name as given, then $level$, then $game_meshes$, with .ogf
// appended when there is no extension.
static pcstr hud_visual(const shared_str& sect)
{
    if (pSettings->line_exist(sect, "item_visual"))
        return pSettings->r_string(sect, "item_visual");
    return pSettings->line_exist(sect, "visual") ? pSettings->r_string(sect, "visual") : nullptr;
}

static bool hud_visual_on_disk(const shared_str& sect)
{
    pcstr visual = hud_visual(sect);
    if (!visual || !visual[0])
        return false;

    string_path name;
    if (!strext(visual))
        strconcat(sizeof(name), name, visual, ".ogf");
    else
        xr_strcpy(name, sizeof(name), visual);

    string_path found;
    return FS.exist(visual) || FS.exist(found, "$level$", name) || FS.exist(found, "$game_meshes$", name);
}

bool player_hud::installed_item(const shared_str& sect) { return hud_visual_on_disk(sect); }

void player_hud::announce_item(const shared_str& sect)
{
    if (hud_visual_on_disk(sect))
        GEnv.Render->model_Announce(hud_visual(sect), {});
}

void player_hud::announce_hands(const shared_str& sect)
{
    if (!pSettings->section_exist(sect))
        return;
    const pcstr visual = pSettings->r_string(sect, "visual");
    GEnv.Render->model_Announce(visual, {}, hands_motions(visual));
}

// A scene's hands sit where its section says, by the form of the screen's shape or, tuned on one kind of screen, by the
// other; a scene that says neither keeps them where the motion puts them.
void player_hud::read_scene_seat()
{
    const bool is_16x9 = UICore::is_widescreen();
    m_scene_hands_pos = read_by_shape_if_there(m_scene_sect, "hands_position", is_16x9).value_or(Fvector{});
    m_scene_hands_rot = read_by_shape_if_there(m_scene_sect, "hands_orientation", is_16x9).value_or(Fvector{});
}

void player_hud::read_body_seat()
{
    const bool is_16x9 = UICore::is_widescreen();
    m_body_cycle.pos = read_by_shape_if_there(m_body_cycle.section, "hands_position", is_16x9).value_or(Fvector{});
    m_body_cycle.rot = read_by_shape_if_there(m_body_cycle.section, "hands_orientation", is_16x9).value_or(Fvector{});
}

void player_hud::take_body_item(const shared_str& sect)
{
    drop_body_item();
    if (!sect || !hud_visual_on_disk(sect))
        return;
    const u16 anchor = pSettings->read_if_exists<u16>(sect, "attach_place_idx", 0);
    if (anchor >= m_ancors.size())
        return;
    m_body_item.anchor = anchor;
    m_body_item.visual = GEnv.Render->model_Create(hud_visual(sect));
    Fvector turn = pSettings->read_if_exists<Fvector>(sect, "item_orientation", Fvector{0.f, 0.f, 0.f});
    turn.mul(PI / 180.f);
    m_body_item.seat.setHPB(turn.x, turn.y, turn.z);
    m_body_item.seat.translate_over(pSettings->read_if_exists<Fvector>(sect, "item_position", Fvector{0.f, 0.f, 0.f}));
    IKinematicsAnimated* const model = m_body_item.visual->dcast_PKinematicsAnimated();
    if (!model)
        return;
    // It is held still, whatever its own motions do to its root.
    if (const MotionID idle = model->ID_Cycle_Safe(g_hands_data->item_motion.c_str()); idle.valid())
        model->PlayCycle(idle, FALSE);
    IKinematics* const bones = model->dcast_PKinematics();
    bones->AddLayer({.bone = bones->LL_GetBoneRoot(), .kind = poses::LayerKind::ModelPlace});
}

void player_hud::drop_body_item()
{
    if (IRenderVisual* visual = std::exchange(m_body_item.visual, nullptr))
        GEnv.Render->model_Delete(visual);
}

void player_hud::body_play(pcstr section, pcstr anim, float seconds, float passed, const shared_str& item)
{
    if (!m_hands || !pSettings->section_exist(section))
        return;
    take_body_item(item);
    m_body_cycle = {.section = section, .anim = anim, .seconds = seconds,
        .started = Device.dwTimeGlobal - u32(passed * 1000.f)};
    read_body_seat();
    lay_body_cycle();
}

// From where its clock stands.
void player_hud::lay_body_cycle()
{
    const player_hud_motion* const motion = scene_motions(m_body_cycle.section).find_motion(m_body_cycle.anim);
    if (!motion || motion->m_animations.empty())
    {
        Msg("! [hud] the hands [%s] have no cycle [%s] of [%s]", m_sect_name.c_str(), m_body_cycle.anim.c_str(),
            m_body_cycle.section.c_str());
        body_stop();
        return;
    }
    const MotionID& cycle = motion->m_animations.front().mid;
    // From its first key to the last, whether it stops there or goes round.
    const CMotionDef* const def = m_hands.model()->LL_GetMotionDef(cycle);
    const u32 frames = m_hands.model()->LL_MotionFrames(cycle);
    const float length = def && frames > 1 ? float(frames - 1) * SAMPLE_SPF / def->Dequantize(def->speed) : 0.f;
    const float speed = length > 0.f ? length / _max(m_body_cycle.seconds, 0.1f) : 1.f;
    m_hands.play(hud_hands::both, cycle, false, speed, float(Device.dwTimeGlobal - m_body_cycle.started) * 0.001f);
    m_pose_due = true;
}

void player_hud::body_place(const Fmatrix& place, const Fvector& right_way, const Fvector& left_way)
{
    if (!m_body_cycle)
        return;
    m_body_cycle.placed = true;
    m_body_cycle.place = place;
    m_hands.reach(right_way, left_way);
}

void player_hud::body_stop()
{
    if (!m_body_cycle)
        return;
    m_body_cycle = {};
    drop_body_item();
    m_hands.reach_no_more();
    rest_items();
    m_pose_due = true;
}

u32 player_hud::scene_play(u8 hand, pcstr section, pcstr anim, bool mix_in, float speed, u32 target_ms, u32 start_ms)
{
    if (!m_hands || !section || !anim)
        return 0;

    const shared_str sect = section;
    if (!pSettings->section_exist(sect))
    {
        Msg("! [hud-scene] section [%s] does not exist", section);
        return 0;
    }

    const player_hud_motion* motion = scene_motions(sect).find_motion(anim);
    if (!motion || motion->m_animations.empty())
    {
        // The usual case with a ported addon: the cycle sits in an omf for another rig and the
        // hands model knows nothing of it. Said out loud, or it looks like a broken scene.
        Msg("! [hud-scene] cycle [%s] of [%s] is not in the hands model", anim, section);
        return 0;
    }

    m_scene_sect = sect;
    read_scene_seat();

    const motion_descr& M = Random.pick(motion->m_animations);

    // A cycle longer than the scene is hurried to fit it. A shorter one plays at its own pace and
    // the scene ends with it: stretched, a 4.5 s medkit dragged over its 7 s scene.
    float eff_speed = speed;
    if (target_ms > 0)
    {
        const CMotionDef* base_md = nullptr;
        const u32 base = motion_length(M.mid, base_md, 1.f, nullptr);
        if (base > 0)
            eff_speed = _max(speed, float(base) / float(target_ms));
    }

    scene_item_release();
    if (pSettings->line_exist(sect, "item_visual") && !hud_visual_on_disk(sect))
        Msg("! [hud-scene] no model [%s] named by [%s], the hands play without it",
            pSettings->r_string(sect, "item_visual"), section);
    else if (pSettings->line_exist(sect, "item_visual"))
    {
        pcstr visual = pSettings->r_string(sect, "item_visual");
        m_scene_item_visual = GEnv.Render->model_Create(visual);
        m_scene_item_model = smart_cast<IKinematicsAnimated*>(m_scene_item_visual);
        if (m_scene_item_model)
            m_scene_item_model->LL_KeepAuthoredBlends();
        // A static model is the norm for things not drawn for a scene (a backpack that was
        // made to hang on the back): it is held still.
        if (m_scene_item_visual && !m_scene_item_model && g_hud_scene_dbg)
            Msg("~ [hud-scene] model [%s] has no motions, held still", visual);
    }

    if (m_scene_item_visual)
    {
        const Fvector zero{ 0.f, 0.f, 0.f };
        m_scene_item_pos = pSettings->read_if_exists<Fvector>(sect, "item_position", zero);
        m_scene_item_rot = pSettings->read_if_exists<Fvector>(sect, "item_orientation", zero);
        m_scene_item_scale = pSettings->read_if_exists<float>(sect, "item_scale", 1.f);
        m_scene_item_attach = pSettings->read_if_exists<u16>(sect, "attach_place_idx", 0);
        // item_attached: on the grip bone (default) or by its own matrix before the camera.
        // item_root_lock: the root of a bottle carries a world-space travel that has to be
        // dropped, while a harvest bag carries its whole staging in the root and needs it.
        m_scene_item_attached = pSettings->read_if_exists<bool>(sect, "item_attached", true);
        m_scene_item_root_lock = pSettings->read_if_exists<bool>(sect, "item_root_lock", true);
        m_scene_item_lead_gun = pSettings->read_if_exists<bool>(sect, "lh_lead_gun", false);

        // The item's cycle is the second name of `anm_xxx = hands, item`; with one name the
        // item takes the hands' name.
        const shared_str item_anim =
            (motion->m_base_name != motion->m_additional_name) ? motion->m_additional_name : M.name;

        MotionID mid;
        if (m_scene_item_model)
            mid = m_scene_item_model->ID_Cycle_Safe(item_anim);
        if (m_scene_item_model && !mid.valid())
            mid = m_scene_item_model->ID_Cycle_Safe(g_hands_data->item_motion.c_str());

        if (mid.valid())
        {
            IKinematics* k_item = m_scene_item_model->dcast_PKinematics();
            k_item->RemoveLayer(m_scene_item_still_root);
            if (m_scene_item_root_lock)
            {
                m_scene_item_still_root =
                    k_item->AddLayer({.bone = k_item->LL_GetBoneRoot(), .kind = poses::LayerKind::ModelPlace});
            }

            const u16 pc = m_scene_item_model->partitions().count();
            for (u16 pid = 0; pid < pc; ++pid)
                play_hud_cycle(section, *m_scene_item_model, pid, mid, mix_in, eff_speed, start_ms * 0.001f);
        }
        else if (m_scene_item_model)
            Msg("! [hud-scene] item [%s] has neither cycle [%s] nor idle", pSettings->r_string(sect, "item_visual"),
                item_anim.c_str());
    }

    // A one-hand scene lays its cycle on its hand only; the other keeps holding and drawing the item.
    m_scene_plays = hand == 0 ? hud_hands::right : hand == 2 ? hud_hands::both : hud_hands::left;

    if (g_hud_scene_dbg)
        Msg("~ [hud-scene] play: section [%s], cycle [%s] -> motion [%s], hand %u, target %u ms, attached [%s] + [%s]",
            section, anim, M.name.c_str(), u32(hand), target_ms,
            m_attached_items[0] ? m_attached_items[0]->m_sect_name.c_str() : "-",
            m_attached_items[1] ? m_attached_items[1]->m_sect_name.c_str() : "-");

    const CMotionDef* md = nullptr;
    const u32 length = motion_length(M.mid, md, eff_speed, nullptr);

    // Started part way in, so what is left of it is that much shorter.
    const u32 left = (length > start_ms) ? (length - start_ms) : 0;
    m_scene_end = left ? (Device.dwTimeGlobal + left) : 0;
    m_scene_on = true;

    m_scene_anim = anim;
    m_scene_motion = M.name;
    m_scene_speed = eff_speed;
    m_scene_started = Device.dwTimeGlobal - start_ms;
    m_scene_mix = mix_in;
    m_pose_due = true;

    // The hands may be somebody else's still: then its clock runs and it is laid on them once they are free. A cycle
    // without an end stands until it is told to go.
    m_director.yield(m_scene_id);
    m_scene_hand = hud_hands::none;
    m_scene_id = m_director.ask({
        .owner = left ? hands::Owner::Scene : hands::Owner::Held,
        .hands = m_scene_plays == hud_hands::both ? hands::Both :
            m_scene_plays == hud_hands::right     ? hands::Right :
                                                    hands::Left,
        .slots = 0,
        .guest = this,
    });
    m_director.settle();

    return length;
}

void player_hud::scene_item_release()
{
    if (!m_scene_item_visual)
        return;

    IRenderVisual* v = m_scene_item_visual;
    m_scene_item_visual = nullptr;
    m_scene_item_model = nullptr;
    m_scene_item_still_root = 0;
    GEnv.Render->model_Delete(v);
}

void player_hud::scene_stop()
{
    scene_item_release();
    scene_leave_hands();
    m_scene_on = false;
    m_scene_end = 0;
    m_scene_id = 0;
    m_pose_due = true;
}

void player_hud::scene_leave_hands()
{
    m_director.yield(m_scene_id);
    hands_taken();
}

void player_hud::hands_taken()
{
    if (std::exchange(m_scene_hand, hud_hands::none) != hud_hands::none)
        rest_items();
}

// Both hands get their idle back once a scene has left them: while it played, the items' own cycles were refused, and
// nothing replays them by itself. Only an item at rest: one halfway through its draw or holster keeps that cycle's clock,
// which is what moves its state on.
void player_hud::rest_items()
{
    for (attachable_hud_item* hi : m_attached_items)
    {
        if (hi && hi->m_parent_hud_item)
            hi->m_parent_hud_item->RestHands(true);
    }
}

bool player_hud::scene_stop(u32 id)
{
    if (!id || id != scene_id())
        return false;
    scene_stop();
    return true;
}

// Keep the scene standing once its cycle is over. A looping cycle goes on looping by itself;
// what ends a scene is this clock, and a scene that has to sit there for as long as a window is
// open - the backpack held in the hands while the inventory is up - has no length to give.
void player_hud::scene_hold()
{
    if (!scene_active())
        return;
    m_scene_end = 0;
    m_director.change(m_scene_id, hands::Owner::Held);
}

bool player_hud::scene_hold(u32 id)
{
    if (!id || id != scene_id())
        return false;
    scene_hold();
    return true;
}

// The scene's cycle is laid on the hands where its clock stands: at its start, after somebody stronger had them, or when
// an outfit has changed the hands themselves.
void player_hud::hands_given()
{
    const player_hud_motion* motion = m_hands ? scene_motions(m_scene_sect).find_motion(m_scene_anim) : nullptr;
    if (!motion || motion->m_animations.empty())
    {
        // Hands of another rig know nothing of the cycle: without one they would stand in their bind pose, with the
        // scene item on their grip bone right in front of the camera.
        Msg("~ [hud-scene] [%s] %s is not on the new hands [%s], the scene ends", m_scene_sect.c_str(),
            m_scene_anim.c_str(), m_sect_name.c_str());
        scene_stop();
        return;
    }

    const motion_descr* M = &motion->m_animations[0];
    for (const motion_descr& d : motion->m_animations)
    {
        if (d.name == m_scene_motion)
        {
            M = &d;
            break;
        }
    }
    m_scene_hand = m_scene_plays;
    m_hands.play(m_scene_plays, M->mid, std::exchange(m_scene_mix, false), m_scene_speed,
        float(Device.dwTimeGlobal - m_scene_started) * 0.001f);
    m_pose_due = true;
}

bool player_hud::scene_active() const
{
    if (!m_scene_on)
        return false;
    // A scene ends by time as well as by the script's stop: the addons rely on the engine
    // closing it when the cycle is over, and a flag alone kept the scene item in the hands
    // forever with the real weapon undrawn.
    if (m_scene_end && Device.dwTimeGlobal >= m_scene_end)
        return false;
    return true;
}

u32 player_hud::anim_play(u16 part, const MotionID& M, BOOL bMixIn, const CMotionDef*& md, float speed,
    IKinematicsAnimated* itemModel, hud_takeover takeover)
{
    m_cycle_start = 0.f;
    if (!itemModel && m_hands)
    {
        // One item drives BOTH hands (it is held with two). Two items - each its own hand.
        const bool two_items = attached_item(0) && attached_item(1);
        const u8 hand = !two_items ? hud_hands::both : part == 0 ? hud_hands::right : hud_hands::left;
        const bool carried = bMixIn && hud_cycle_carried(*m_hands.model(), M, takeover);
        if (carried)
            m_cycle_start = m_hands.cycle_start(hand, M);
        play_on_hands(hand, M, bMixIn, speed, m_cycle_start, carried ? g_hands_data->carry_time : -1.f);
    }
    m_pose_due = true;

    return motion_length(M, md, speed, itemModel);
}

hud_offset player_hud::feel(const Fmatrix& view, const hud_body& body, float aim)
{
    // Time went by that the hands were not seen in.
    const bool missed = Device.dwTimeGlobal - m_updated > Device.dwTimeDelta;
    m_updated = Device.dwTimeGlobal;
    const bool allowed = inertion_allowed();
    if (missed || !allowed)
        m_sources.forget();

    const attachable_hud_item* const main = m_attached_items[0];
    const hud_item_measures::inertion_params params = main ? main->m_measures.m_inertion_params :
                                                             hud_item_measures::inertion_params::usual();
    hud_follow follow{params.m_tendto_speed, params.m_origin_offset};
    if (main && main->m_parent_hud_item)
    {
        InHands& held = *main->m_parent_hud_item;
        const float hip = held.GetInertionFactor(), power = held.GetInertionPowerFactor();
        if (held.GetCurrentHudOffsetIdx() > 0)
        {
            follow.speed = params.m_tendto_speed_aim - (params.m_tendto_speed_aim - follow.speed) * hip;
            follow.reach = params.m_origin_offset_aim - (params.m_origin_offset_aim - follow.reach) * hip;
        }
        follow.speed *= power;
        follow.reach *= power;
    }
    m_sources.take(view, body, follow, aim, Device.fTimeDelta);

    hud_offset rest;
    if (!allowed)
        return rest;
    // Looking up and down brings the hands nearer, aside and higher.
    const float pitch = angle_normalize_signed(view.k.getP());
    const float low = clampr(pitch, params.m_pitch_low_limit, PI);
    rest.place.set(-pitch * params.m_pitch_offset_r, -low * params.m_pitch_offset_n, -pitch * params.m_pitch_offset_d);
    return rest;
}

attachable_hud_item* player_hud::create_hud_item(const shared_str& sect)
{
    const auto it = m_pool.find(sect);
    if (it != m_pool.end())
        return it->second;

    if (!hud_visual_on_disk(sect))
    {
        // Said once per section: the pool is asked for the same one every time the item is
        // drawn, and a log line per frame would be its own bug.
        Msg("! [hud] section [%s]: its visual is not installed, the item will be carried but not drawn",
            sect.c_str());
        m_pool.emplace(sect, nullptr);
        return nullptr;
    }

    attachable_hud_item* item = xr_new<attachable_hud_item>(this, sect, m_hands.model());
    m_pool.emplace(sect, item);
    return item;
}

bool player_hud::allow_activation(CHudItem* item) const
{
    CHudItem* const left = m_attached_items[1] ? m_attached_items[1]->inventory_item() : nullptr;
    return !left || left->CheckCompatibility(item);
}

attachable_hud_item* player_hud::attached(const InHands& item) const
{
    for (attachable_hud_item* one : m_attached_items)
    {
        if (one && one->m_parent_hud_item == &item)
            return one;
    }
    return nullptr;
}

void player_hud::attach_item(InHands* item)
{
    attachable_hud_item* pi = create_hud_item(item->HudSection());
    // No visual, nothing in the hands: whoever holds it asks attached() before he counts on it.
    if (!pi)
        return;
    const int item_idx = pi->m_attach_place_idx;

    if (m_attached_items[item_idx] != pi || pi->m_parent_hud_item != item)
    {
        if (m_attached_items[item_idx])
            m_attached_items[item_idx]->m_parent_hud_item->on_b_hud_detach();

        m_attached_items[item_idx] = pi;
        pi->m_parent_hud_item = item;
        pi->reload_measures();
        pi->m_obstacle.reset();
        m_pose_due = true;

        if (CHudItem* const coming = item_idx == 0 ? item->cast_hud_item() : nullptr)
            allow_activation(coming);

        item->on_a_hud_attach();
    }
    pi->m_parent_hud_item = item;
}

// A looping motion of the camera ends with the next motion of the hands, and empty hands have none.
static void stop_looping_camera()
{
    IPlayer* const player = g_pGameLevel ? player_of(Level().CurrentEntity()) : nullptr;
    if (!player)
        return;
    for (const ECamEffectorType type : {eCEWeaponAction, eCEWeaponActionHud})
    {
        const auto* const motion = smart_cast<CAnimatorCamEffector*>(player->Cameras().GetCamEffector(type));
        if (motion && motion->Cyclic())
            player->Cameras().RemoveCamEffector(type);
    }
}

void player_hud::detach_item_idx(u16 idx)
{
    if (nullptr == attached_item(idx))
        return;

    m_attached_items[idx]->m_parent_hud_item->on_b_hud_detach();
    stop_looping_camera();

    m_attached_items[idx]->m_parent_hud_item = nullptr;
    m_attached_items[idx] = nullptr;

    m_pose_due = true;

    if (idx == 1 && attached_item(0))
    {
        // The left hand joins the weapon at the same point of its cycle: otherwise it keeps the
        // detached item's last pose until the weapon's next cycle.
        if (m_hands)
            m_hands.follow_right();
    }
    else if (idx == 0 && attached_item(1))
    {
        // the item left takes both hands now: its idle goes on both again, past the guard that keeps
        // a cycle already playing
        if (InHands* const left = attached_item(1)->m_parent_hud_item)
            left->RestHands(false);
    }
}

void player_hud::detach_item(const InHands* item)
{
    if (const attachable_hud_item* const held = attached(*item))
        detach_item_idx(held->m_attach_place_idx);
}

void player_hud::calc_transform(u16 attach_slot_idx, const Fmatrix& offset, Fmatrix& result) const
{
    // An item is placed from ITS hand: anchor 0 is on the right one, anchor 1 on the left.
    const u8 hand = attach_slot_idx ? hud_hands::left : hud_hands::right;
    const attachable_hud_item* item = m_attached_items[attach_slot_idx];
    const bool anchored = item && !item->m_monolithic && m_hands && attach_slot_idx < m_ancors.size();
    result.mul(anchored ? m_hands.bone_place(hand, m_ancors[attach_slot_idx]) : m_hands.place(hand), offset);
    VERIFY(!fis_zero(DET(result)));
}

bool player_hud::inertion_allowed() const
{
    const attachable_hud_item* const main = m_attached_items[0];
    return !main || main->m_parent_hud_item->HudInertion();
}

void player_hud::OnMovementChanged(ACTOR_DEFS::EMoveCommand cmd) const
{
    // A stop (cmd 0) picks the idle cycle again like any other change: through the item, so a
    // transition clip running is not cut and a cycle already playing is not started over.
    const ACTOR_DEFS::EMoveCommand move = cmd ? cmd : ACTOR_DEFS::mcAnyMove;
    for (const attachable_hud_item* held : m_attached_items)
    {
        if (held)
            held->m_parent_hud_item->OnMovementChanged(move);
    }
}
