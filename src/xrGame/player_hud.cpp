#include "StdAfx.h"
#include "player_hud.h"
#include "HudItem.h"
#include "xrUICore/ui_base.h"
#include "Actor.h"
#include "physic_item.h"
#include "static_cast_checked.hpp"
#include "ActorEffector.h"
#include "WeaponMagazinedWGrenade.h" // XXX: move somewhere
#include "GamePersistent.h"
#include "xrCore/Animation/Motion.hpp"

player_hud* g_player_hud = nullptr;
extern ENGINE_API shared_str current_player_hud_sect;
extern ENGINE_API xr_vector<shared_str> g_player_hud_extra_omf;
extern ENGINE_API xr_vector<std::pair<shared_str, shared_str>> g_player_hud_extra_omf_variants;
extern ENGINE_API int g_player_hud_model_loading;
extern ENGINE_API xr_vector<std::pair<shared_str, shared_str>> g_player_hud_extra_omf_by_model;

// Scene knobs (console, console_commands.cpp): the scene item seat corrections laid over the
// section values, the seat slide speeds (in slow so the hand does not peck at the start, out
// fast because a finished cycle only has to return to the weapon) and the cycle trace.
Fvector g_hud_scene_item_pos_adj{};
Fvector g_hud_scene_item_rot_adj{};
float g_hud_scene_item_scale_adj = 1.f;
float g_hud_scene_seat_in = 2.5f;
float g_hud_scene_seat_out = 9.f;
int g_hud_scene_dbg = 0;
int g_hud_cycle_match = 1;

// Data-driven lists of extra hand-animation omfs. Loaded once; the render side appends them to
// every hands model created while the loading flag is raised. The 3D PDA set comes from its own
// config, the animation module's per-model sets from [da_hud_animations] in system.ltx.
static void fill_player_hud_extra_omf()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    string_path path;
    FS.update_path(path, "$game_config$", "dead_air_x64_pda3d.ltx");
    if (FS.exist(path))
    {
        CInifile ini(path, TRUE);
        if (ini.section_exist("player_hud_extra_omf"))
            for (const auto& [key, value] : ini.r_section("player_hud_extra_omf").Data)
                if (value.size())
                    g_player_hud_extra_omf.emplace_back(value);
        // Variants: "substring = path". A hands model whose path contains the substring gets
        // the matching file(s) INSTEAD of the base list - the exo rig family carries its own
        // bind pose and needs its own retargeted animations.
        if (ini.section_exist("player_hud_extra_omf_variants"))
            for (const auto& [key, value] : ini.r_section("player_hud_extra_omf_variants").Data)
                if (key.size() && value.size())
                    g_player_hud_extra_omf_variants.emplace_back(key, value);
    }
    if (pSettings->section_exist("da_hud_animations"))
        for (const auto& [key, value] : pSettings->r_section("da_hud_animations").Data)
            if (key.size() && value.size())
                g_player_hud_extra_omf_by_model.emplace_back(key, value);
    if (!g_player_hud_extra_omf.empty() || !g_player_hud_extra_omf_by_model.empty())
        Msg("* [hud-anim] %u extra hud omf(s) registered (+%u variant(s), %u per-model set(s))",
            u32(g_player_hud_extra_omf.size()), u32(g_player_hud_extra_omf_variants.size()),
            u32(g_player_hud_extra_omf_by_model.size()));
}


// --#SM+# Begin--
constexpr float PITCH_OFFSET_R    = 0.0f;   // Насколько сильно ствол смещается вбок (влево) при вертикальных поворотах камеры
constexpr float PITCH_OFFSET_N    = 0.0f;   // Насколько сильно ствол поднимается\опускается при вертикальных поворотах камеры
constexpr float PITCH_OFFSET_D    = 0.02f;  // Насколько сильно ствол приближается\отдаляется при вертикальных поворотах камеры
constexpr float PITCH_LOW_LIMIT   = -PI;    // Минимальное значение pitch при использовании совместно с PITCH_OFFSET_N
constexpr float ORIGIN_OFFSET     = -0.05f; // Фактор влияния инерции на положение ствола (чем меньше, тем масштабней инерция)
constexpr float ORIGIN_OFFSET_AIM = -0.03f; // (Для прицеливания)
constexpr float TENDTO_SPEED      = 5.f;    // Скорость нормализации положения ствола
constexpr float TENDTO_SPEED_AIM  = 8.f;    // (Для прицеливания)
// --#SM+# End--

float CalcMotionSpeed(const shared_str& anim_name, const float anim_speed)
{
    // Apply custom animation speeds / configuration only for singleplayer games.
    // Fast reloading / showing / hiding animation does not seem fair.
    if (IsGameTypeSingle())
        return anim_speed;
    else
        return (anim_name == "anm_show" || anim_name == "anm_hide") ? 2.0f : 1.0f;
}

CBlend* PlayHudCycle(IKinematicsAnimated& model, const u16 part, const MotionID motion, const BOOL mix_in,
    const float speed_scale, const float start_time = 0.f)
{
    CMotionDef* const motion_def = model.LL_GetMotionDef(motion);
    if (!motion_def)
        Msg("! PlayHudCycle: dangling motion id slot=%u idx=%u, hands sect [%s]", u32(motion.slot),
            u32(motion.idx), current_player_hud_sect.c_str());
    R_ASSERT(motion_def);
    CBlend* B = model.LL_PlayCycle(part, motion, mix_in, motion_def->Accrue(), motion_def->Falloff(),
        motion_def->Speed() * speed_scale, motion_def->StopAtEnd(), nullptr, nullptr);
    // Start part way in. A scene that was interrupted half way through picks its opposite up
    // at the matching pose instead of snapping the hands back to the first frame.
    if (B && start_time > 0.f)
        B->timeCurrent = (B->timeTotal > EPS_S) ? _min(start_time, B->timeTotal - EPS_S) : start_time;
    return B;
}

void hud_pose_trail::capture(IKinematics& model)
{
    const u16 n = model.LL_BoneCount();
    // twice in a frame (the fire points update the item again) only refreshes the frame's pose
    if (frame != Device.dwFrame)
    {
        now.swap(before);
        dt = Device.fTimeDelta;
        frame = Device.dwFrame;
    }
    now.resize(n);
    for (u16 i = 0; i < n; ++i)
        now[i] = model.LL_GetTransform(i).c;
}

namespace
{
// Forward kinematics of a motion's own keys, frame by frame, in the model's space.
class motion_pose
{
public:
    motion_pose(IKinematicsAnimated& ka, const MotionID& M)
        : ka(ka), K(*ka.dcast_PKinematics()), M(M), n(K.LL_BoneCount()), order(n), xf(n)
    {
        // parents before children
        xr_vector<u16> depth(n);
        for (u16 b = 0; b < n; ++b)
        {
            order[b] = b;
            for (u16 p = K.LL_GetData(b).GetParentID(); p < n; p = K.LL_GetData(p).GetParentID())
                ++depth[b];
        }
        std::stable_sort(order.begin(), order.end(), [&](u16 a, u16 b) { return depth[a] < depth[b]; });
    }

    u32 frames() const
    {
        const CMotion* root = ka.LL_GetRootMotion(M);
        return root ? root->get_count() : 0;
    }

    void at(u32 f, xr_vector<Fvector>& out)
    {
        out.resize(n);
        for (const u16 b : order)
        {
            CMotion& m = *ka.LL_GetMotion(M, b);
            const CKeyQR& r = m._keysR[m.test_flag(flRKeyAbsent) ? 0 : f];
            Fquaternion q;
            q.set(r.w * KEY_QuantI, r.x * KEY_QuantI, r.y * KEY_QuantI, r.z * KEY_QuantI).normalize();
            Fvector t = m._initT;
            if (m.test_flag(flTKeyPresent))
            {
                if (m.test_flag(flTKey16IsBit))
                {
                    const CKeyQT16& k = m._keysT16[f];
                    t.set(k.x1 * m._sizeT.x + m._initT.x, k.y1 * m._sizeT.y + m._initT.y, k.z1 * m._sizeT.z + m._initT.z);
                }
                else
                {
                    const CKeyQT8& k = m._keysT8[f];
                    t.set(k.x1 * m._sizeT.x + m._initT.x, k.y1 * m._sizeT.y + m._initT.y, k.z1 * m._sizeT.z + m._initT.z);
                }
            }
            Fmatrix local;
            local.mk_xform(q, t);
            const u16 p = K.LL_GetData(b).GetParentID();
            if (p < n)
                xf[b].mul_43(xf[p], local);
            else
                xf[b] = local;
            out[b] = xf[b].c;
        }
    }

private:
    IKinematicsAnimated& ka;
    IKinematics& K;
    MotionID M;
    u16 n;
    xr_vector<u16> order;
    xr_vector<Fmatrix> xf;
};

struct pose_copy
{
    IKinematics* model;
    const hud_pose_trail* trail;
};

// The time a cycle taking over from another cycle starts at: the frame whose pose and motion come
// nearest the bones as they are now, so the crossfade runs between matching phases instead of
// pulling the hands back to the new cycle's first frame. 0 when no other cycle leads now.
// ka plays M and leads; copies are the hud models whose shown bones count (one copy of the hands
// hides the other arm), each with the trail of its own bones.
float match_cycle_start(IKinematicsAnimated& ka, const MotionID& M, float speed, std::initializer_list<pose_copy> copies)
{
    const CMotionDef* def = ka.LL_GetMotionDef(M);
    if (!g_hud_cycle_match || !def || (def->flags & esmStopAtEnd))
        return 0.f;
    struct strongest final : IterateBlendsCallback
    {
        const CBlend* blend{};
        void operator()(CBlend& B) override
        {
            if (B.playing && B.blend_state() != CBlend::eFREE_SLOT && (!blend || B.blendAmount > blend->blendAmount))
                blend = &B;
        }
    } leading;
    ka.LL_IterateBlends(leading);
    if (!leading.blend || leading.blend->stop_at_end || leading.blend->motionID == M)
        return 0.f;

    // a motion set built for another rig may have no track for some bones of this one
    const u16 n = ka.dcast_PKinematics()->LL_BoneCount();
    for (u16 b = 0; b < n; ++b)
        if (!ka.LL_GetMotion(M, b))
            return 0.f;
    motion_pose fk(ka, M);
    const u32 count = fk.frames();
    if (count < 4)
        return 0.f;
    // the bones a copy shows: a hidden arm's matrices are moved out of sight
    struct counted_copy
    {
        const hud_pose_trail* trail;
        xr_vector<u16> bones;
    };
    xr_vector<counted_copy> counted;
    for (const pose_copy& c : copies)
    {
        if (!c.model || !c.trail || c.trail->now.size() != n || c.model->LL_BoneCount() != n)
            continue;
        counted_copy& cc = counted.emplace_back();
        cc.trail = c.trail;
        for (u16 b = 0; b < n; ++b)
            if (c.model->LL_GetBoneVisible(b))
                cc.bones.push_back(b);
    }
    if (counted.empty())
        return 0.f;

    // how far the pose is, and the motion over a tenth of a second
    const float rate = SAMPLE_FPS * def->Speed() * speed;
    constexpr float tau = 0.1f;
    xr_vector<Fvector> cur, next;
    fk.at(0, cur);
    float best = flt_max, first = 0.f;
    u32 best_frame = 0;
    for (u32 f = 0; f + 1 < count; ++f)
    {
        fk.at(f + 1, next);
        float cost = 0.f;
        for (const counted_copy& c : counted)
        {
            const hud_pose_trail& trail = *c.trail;
            const bool moving = trail.before.size() == n && trail.dt > EPS_S;
            for (const u16 b : c.bones)
            {
                cost += cur[b].distance_to_sqr(trail.now[b]);
                if (moving)
                {
                    Fvector v_new, v_now;
                    v_new.sub(next[b], cur[b]).mul(rate);
                    v_now.sub(trail.now[b], trail.before[b]).div(trail.dt);
                    cost += tau * tau * v_new.distance_to_sqr(v_now);
                }
            }
        }
        if (cost < best)
            best = cost, best_frame = f;
        if (!f)
            first = cost;
        cur.swap(next);
    }

    if (g_hud_cycle_match > 1)
        Msg("* [hud-cycle] frame %u of %u, cost %.6f (frame 0: %.6f), %u copies", best_frame, count, best, first,
            u32(counted.size()));
    return float(best_frame) / SAMPLE_FPS;
}
} // namespace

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
                pm.m_anim_speed = xr_strlen(str_item) > 0 ? atof(str_item) : 1.f;
            }

            // and load all motions for it
            for (u32 i = 0; i <= 8; ++i)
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
#ifdef DEBUG
//					Msg(" alias=[%s] base=[%s] name=[%s]",pm.m_alias_name.c_str(), pm.m_base_name.c_str(), buff);
#endif // #ifdef DEBUG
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

Fvector& attachable_hud_item::hands_offset_pos()
{
    const u8 idx = m_parent_hud_item->GetCurrentHudOffsetIdx();
    return m_measures.m_hands_offset[0][idx];
}

Fvector& attachable_hud_item::hands_offset_rot()
{
    u8 idx = m_parent_hud_item->GetCurrentHudOffsetIdx();
    return m_measures.m_hands_offset[1][idx];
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

void attachable_hud_item::update(bool bForce)
{
    if (bForce || m_upd_firedeps_frame != Device.dwFrame)
    {
        const bool is_16x9 = UICore::is_widescreen();

        if (m_measures.m_prop_flags.test(hud_item_measures::e_16x9_mode_now) != is_16x9)
            reload_measures();

        if (GamePersistent().GetHudTuner().is_active())
            m_measures.update(m_attach_offset);

        m_parent->calc_transform(m_attach_place_idx, m_attach_offset, m_item_transform);
        m_upd_firedeps_frame = Device.dwFrame;
    }

    if (IKinematicsAnimated* ka = m_model->dcast_PKinematicsAnimated())
    {
        ka->UpdateTracks();
        // Reference order: the tracks just advanced, a pose published earlier this frame is
        // stale - without the invalidation the attached item lags the hands it hangs on.
        ka->dcast_PKinematics()->CalculateBones_Invalidate();
        ka->dcast_PKinematics()->CalculateBones(TRUE);
        if (m_monolithic)
            m_trail.capture(*ka->dcast_PKinematics());
    }
}

void attachable_hud_item::update_hud_additional(Fmatrix& trans) const
{
    if (!m_parent_hud_item)
        return;
    m_parent_hud_item->UpdateHudAdditonal(trans);

    // Leaning out (lookout): the item's lean offset, in step with the head roll and gone while it
    // is raised to aim, so the sights stay where the aim offset put them.
    const Fvector& lean_pos = m_measures.m_lean_offset[0];
    const Fvector& lean_rot = m_measures.m_lean_offset[1];
    if (lean_pos.square_magnitude() < EPS_S && lean_rot.square_magnitude() < EPS_S)
        return;
    const CActor* actor = smart_cast<const CActor*>(m_parent_hud_item->object().H_Parent());
    if (!actor)
        return;
    // aiming with either hand raises the whole view: an item in the other hand straightens too
    float aim = m_parent_hud_item->GetHudAimFactor();
    if (g_player_hud)
        for (u16 i = 0; i < 2; ++i)
            if (const attachable_hud_item* held = g_player_hud->attached_item(i); held && held->m_parent_hud_item)
                aim = _max(aim, held->m_parent_hud_item->GetHudAimFactor());
    const float lean = actor->LookoutFactor() * (1.f - clampr(aim, 0.f, 1.f));
    if (fis_zero(lean))
        return;
    // the left-handed hud comes in mirrored on x, which turns the side offsets over
    const float side = (lean < 0.f ? -1.f : 1.f) * g_hud_mirror;
    const float k = _abs(lean);

    Fmatrix offset, step;
    offset.rotateX(lean_rot.x * k);
    step.rotateY(lean_rot.y * side * k);
    offset.mulA_43(step);
    step.rotateZ(lean_rot.z * side * k);
    offset.mulA_43(step);
    offset.translate_over(lean_pos.x * side * k, lean_pos.y * k, lean_pos.z * k);
    trans.mulB_43(offset);
}

void attachable_hud_item::setup_firedeps(firedeps& fd)
{
    update(false);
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

bool attachable_hud_item::need_renderable() const { return m_parent_hud_item->need_renderable(); }

void attachable_hud_item::render(u32 context_id, IRenderable* root)
{
    GEnv.Render->add_Visual(context_id, root, m_model->dcast_RenderVisual(), m_item_transform);
    m_parent_hud_item->render_hud_mode();
}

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
static Fvector read_by_shape_or_zero(const shared_str& sect_name, pcstr key, bool is_16x9)
{
    string128 asked, other;
    strconcat(asked, key, is_16x9 ? "_16x9" : "");
    strconcat(other, key, is_16x9 ? "" : "_16x9");
    if (pSettings->line_exist(sect_name, asked))
        return pSettings->r_fvector3(sect_name, asked);
    if (pSettings->line_exist(sect_name, other))
        return pSettings->r_fvector3(sect_name, other);
    return Fvector{0.f, 0.f, 0.f};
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

    m_hands_offset[0][2] = read_by_shape(sect_name, "gl_hud_offset_pos", is_16x9);
    m_hands_offset[1][2] = read_by_shape(sect_name, "gl_hud_offset_rot", is_16x9);

    m_lean_offset[0] = read_by_shape_or_zero(sect_name, "lean_hud_offset_pos", is_16x9);
    m_lean_offset[1] = read_by_shape_or_zero(sect_name, "lean_hud_offset_rot", is_16x9);

    R_ASSERT2(pSettings->line_exist(sect_name, "fire_point") == pSettings->line_exist(sect_name, "fire_bone"),
        sect_name.c_str());
    R_ASSERT2(pSettings->line_exist(sect_name, "fire_point2") == pSettings->line_exist(sect_name, "fire_bone2"),
        sect_name.c_str());
    R_ASSERT2(pSettings->line_exist(sect_name, "shell_point") == pSettings->line_exist(sect_name, "shell_bone"),
        sect_name.c_str());

    load_inertion_params(sect_name);
    m_prop_flags.set(e_16x9_mode_now, is_16x9);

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

    m_lean_offset[0] = read_by_shape_or_zero(sect_name, "lean_hud_offset_pos", UICore::is_widescreen());
    m_lean_offset[1] = read_by_shape_or_zero(sect_name, "lean_hud_offset_rot", UICore::is_widescreen());

    load_inertion_params(sect_name);
    m_prop_flags.set(e_16x9_mode_now, UICore::is_widescreen());

    return attach_offset;
}

void hud_item_measures::load_inertion_params(const shared_str& sect_name)
{
    //Загрузка параметров инерции --#SM+# Begin--
    m_inertion_params.m_pitch_offset_r = READ_IF_EXISTS(pSettings, r_float, sect_name, "pitch_offset_right", PITCH_OFFSET_R);
    m_inertion_params.m_pitch_offset_n = READ_IF_EXISTS(pSettings, r_float, sect_name, "pitch_offset_up", PITCH_OFFSET_N);
    m_inertion_params.m_pitch_offset_d = READ_IF_EXISTS(pSettings, r_float, sect_name, "pitch_offset_forward", PITCH_OFFSET_D);
    m_inertion_params.m_pitch_low_limit = READ_IF_EXISTS(pSettings, r_float, sect_name, "pitch_offset_up_low_limit", PITCH_LOW_LIMIT);

    m_inertion_params.m_origin_offset = READ_IF_EXISTS(pSettings, r_float, sect_name, "inertion_origin_offset", ORIGIN_OFFSET);
    m_inertion_params.m_origin_offset_aim = READ_IF_EXISTS(pSettings, r_float, sect_name, "inertion_origin_aim_offset", ORIGIN_OFFSET_AIM);
    m_inertion_params.m_tendto_speed = READ_IF_EXISTS(pSettings, r_float, sect_name, "inertion_tendto_speed", TENDTO_SPEED);
    m_inertion_params.m_tendto_speed_aim = READ_IF_EXISTS(pSettings, r_float, sect_name, "inertion_tendto_aim_speed", TENDTO_SPEED_AIM);
    //--#SM+# End--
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
        ka->LL_SetBlendMinTimeEnabled(false);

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

bool attachable_hud_item::cycle_missing(const shared_str& anm_name_b) const
{
    // the alias anim_play looks up
    string256 anim_name_r;
    const bool is_16x9 = UICore::is_widescreen();
    xr_sprintf(anim_name_r, "%s%s", anm_name_b.c_str(), m_attach_place_idx == 1 && is_16x9 ? "_16x9" : "");
    return m_hand_motions.m_missing.find(anim_name_r) != m_hand_motions.m_missing.end();
}

void attachable_hud_item::reload_measures()
{
    if (m_monolithic)
        m_attach_offset = m_measures.load_monolithic(m_sect_name, m_model, m_parent_hud_item);
    else
        m_attach_offset = m_measures.load(m_sect_name, m_model);
}

u32 attachable_hud_item::anim_play(const shared_str& anm_name_b, BOOL bMixIn, const CMotionDef*& md, u8& rnd_idx)
{
    string256 anim_name_r;
    const bool is_16x9 = UICore::is_widescreen();
    xr_sprintf(anim_name_r, "%s%s", anm_name_b.c_str(), m_attach_place_idx == 1 && is_16x9 ? "_16x9" : "");

    const player_hud_motion* anm = m_hand_motions.find_motion(anim_name_r);
    // Not an assert any more. The cycles of a non-monolithic item live in the hands rig, and the
    // rig changes: an outfit brings its own, the 3D PDA brings its own. An item still attached
    // while a rig that does not carry its animations is loaded has nothing to play - it says so
    // and plays nothing, where it used to take the game down between two frames of a swap.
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

    rnd_idx = (u8)Random.randI(anm->m_animations.size());
    const motion_descr& M = anm->m_animations[rnd_idx];

    IKinematicsAnimated* ka = smart_cast<IKinematicsAnimated*>(m_model);

    if (g_hud_scene_dbg)
        Msg("~ [hud-scene] item [%s] plays [%s] (place %u, mix %d, scene %s)", m_sect_name.c_str(), anim_name_r,
            u32(m_attach_place_idx), int(bMixIn), m_parent->scene_active() ? "ON" : "off");

    const u32 ret = m_parent->anim_play(m_attach_place_idx, M.mid, bMixIn, md, speed, m_monolithic ? ka : nullptr);

    if (ka)
    {
        shared_str item_anm_name;
        if (anm->m_base_name != anm->m_additional_name)
            item_anm_name = anm->m_additional_name;
        else
            item_anm_name = M.name;

        MotionID M2 = ka->ID_Cycle_Safe(item_anm_name);
        if (!M2.valid())
            M2 = ka->ID_Cycle_Safe("idle");
        else if (bDebug)
            Msg("playing item animation [%s]", item_anm_name.c_str());

        R_ASSERT3(M2.valid(), "model has no motion [idle] ", m_visual_name.c_str());

        if (!m_monolithic)
        {
            const u16 root_id = m_model->LL_GetBoneRoot();
            CBoneInstance& root_binst = m_model->LL_GetBoneInstance(root_id);
            root_binst.set_callback_overwrite(TRUE);
            root_binst.mTransform.identity();
        }

        // the item model keeps in step with the hands, a cycle of its own only, wrapped over its own
        // length; a monolithic one is its own hands
        float start = 0.f;
        if (m_monolithic)
            start = bMixIn ? match_cycle_start(*ka, M2, speed, {{m_model, &m_trail}}) : 0.f;
        else if (const CMotionDef* def2 = ka->LL_GetMotionDef(M2); def2 && !(def2->flags & esmStopAtEnd))
        {
            const CMotion* root2 = ka->LL_GetRootMotion(M2);
            const float period = root2 && root2->get_count() > 1 ? float(root2->get_count() - 1) / SAMPLE_FPS : 0.f;
            start = period > EPS_S ? std::fmod(m_parent->cycle_start(), period) : 0.f;
        }
        const u16 pc = ka->partitions().count();
        for (u16 pid = 0; pid < pc; ++pid)
        {
            CBlend* B = PlayHudCycle(*ka, pid, M2, bMixIn, speed, start);
            R_ASSERT(B);
        }

        m_model->CalculateBones_Invalidate();
    }

    R_ASSERT2(m_parent_hud_item, "parent hud item is NULL");
    CPhysicItem& parent_object = m_parent_hud_item->object();
    // R_ASSERT2		(parent_object, "object has no parent actor");
    // IGameObject*		parent_object = static_cast_checked<IGameObject*>(&m_parent_hud_item->object());

    if (IsGameTypeSingle() && parent_object.H_Parent() == Level().CurrentControlEntity())
    {
        CActor* current_actor = static_cast_checked<CActor*>(Level().CurrentControlEntity());
        VERIFY(current_actor);

        string_path ce_path;
        string_path anm_name;
        strconcat(anm_name, "camera_effects" DELIMITER "weapon" DELIMITER, M.name.c_str(), ".anm");
        if (FS.exist(ce_path, "$game_anims$", anm_name))
        {
            CEffectorCam* ec = current_actor->Cameras().GetCamEffector(eCEWeaponAction);
            if (ec)
                current_actor->Cameras().RemoveCamEffector(eCEWeaponAction);

            CAnimatorCamEffector* e = xr_new<CAnimatorCamEffector>();
            e->SetType(eCEWeaponAction);
            e->SetHudAffect(false);
            e->SetCyclic(false);
            e->Start(anm_name);
            current_actor->Cameras().AddCamEffector(e);
        }
    }
    return ret;
}

player_hud::~player_hud()
{
    scene_item_release();

    if (m_model)
    {
        IRenderVisual* v = m_model->dcast_RenderVisual();
        GEnv.Render->model_Delete(v);
    }

    if (m_model_2)
    {
        IRenderVisual* v = m_model_2->dcast_RenderVisual();
        GEnv.Render->model_Delete(v);
    }

    for (auto& [name, item] : m_pool)
    {
        xr_delete(item);
    }
    m_pool.clear();
}

void player_hud::load(const shared_str& player_hud_sect)
{
    if (player_hud_sect == m_sect_name)
        return;

    m_sect_name = player_hud_sect;

    const bool b_reload = m_model != nullptr;
    if (m_model)
    {
        IRenderVisual* v = m_model->dcast_RenderVisual();
        GEnv.Render->model_Delete(v);
    }

    if (m_model_2)
    {
        IRenderVisual* v = m_model_2->dcast_RenderVisual();
        GEnv.Render->model_Delete(v);
        m_model_2 = nullptr;
    }

    if (!pSettings->section_exist(m_sect_name))
    {
        if (b_reload)
        {
            if (m_attached_items[1])
                m_attached_items[1]->m_parent_hud_item->on_a_hud_attach();

            if (m_attached_items[0])
                m_attached_items[0]->m_parent_hud_item->on_a_hud_attach();
        }

        return;
    }

    const shared_str& model_name = pSettings->r_string(m_sect_name, "visual");
    fill_player_hud_extra_omf();
    // Both copies are created under the loading flag: the extra motion sets must reach the
    // left half as well, or a scene cycle exists on one hand only.
    g_player_hud_model_loading = 1;
    m_model = smart_cast<IKinematicsAnimated*>(GEnv.Render->model_Create(model_name.c_str()));
    m_model_2 = smart_cast<IKinematicsAnimated*>(GEnv.Render->model_Create(model_name.c_str()));
    g_player_hud_model_loading = 0;
    // First-person cycles carry their own blend timing (a shot snaps in at once by design); the
    // world's minimum blend time stretched every shot cycle into a crossfade shorter than itself.
    if (m_model)
        m_model->LL_SetBlendMinTimeEnabled(false);
    if (m_model_2)
        m_model_2->LL_SetBlendMinTimeEnabled(false);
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
            item->rebind_hand_motions(m_model);
    }

    // Same model, same bone and motion ids: a cycle found through one copy plays on the other.
    // The clavicle name differs between rigs (l_clavicle, bip01_l_clavicle) - both are tried,
    // and a miss is said out loud: without the hiding the arms double on screen.
    if (m_model && m_model_2)
    {
        const auto hide_arm = [&](IKinematicsAnimated* model, pcstr n1, pcstr n2, pcstr side)
        {
            IKinematics* k = model->dcast_PKinematics();
            u16 id = k->LL_BoneID(n1);
            if (id == BI_NONE)
                id = k->LL_BoneID(n2);
            if (id == BI_NONE)
            {
                Msg("! [hud-scene] hands [%s]: no %s clavicle bone (%s / %s), the arms will double",
                    model_name.c_str(), side, n1, n2);
                return;
            }
            k->LL_SetBoneVisible(id, FALSE, TRUE);
        };
        hide_arm(m_model, "l_clavicle", "bip01_l_clavicle", "left");
        hide_arm(m_model_2, "r_clavicle", "bip01_r_clavicle", "right");
    }

    load_ancors();
    // Msg("hands visual changed to [%s] [%s] [%s]", model_name.c_str(), b_reload ? "R" : "", m_attached_items[0] ? "Y" : "");

    if (!b_reload)
    {
        m_model->PlayCycle("hand_idle_doun");
        if (m_model_2)
            m_model_2->PlayCycle("hand_idle_doun");
    }
    else
    {
        if (m_attached_items[1])
            m_attached_items[1]->m_parent_hud_item->on_a_hud_attach();

        if (m_attached_items[0])
            m_attached_items[0]->m_parent_hud_item->on_a_hud_attach();
    }
    m_model->dcast_PKinematics()->CalculateBones_Invalidate();
    m_model->dcast_PKinematics()->CalculateBones(TRUE);
    if (m_model_2)
    {
        m_model_2->dcast_PKinematics()->CalculateBones_Invalidate();
        m_model_2->dcast_PKinematics()->CalculateBones(TRUE);
    }

    // The scene's cycle was playing on the models just deleted.
    if (m_scene_on)
        scene_rebind();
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

void player_hud::load_ancors()
{
    const CInifile::Sect& _sect = pSettings->r_section(m_sect_name);
    for (const auto& [name, bone] : _sect.Data)
    {
        if (0 == strncmp(name.c_str(), "ancor_", sizeof("ancor_") - 1))
        {
            m_ancors.emplace_back(m_model->dcast_PKinematics()->LL_BoneID(bone));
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

void player_hud::render_hud(u32 context_id, IRenderable* root)
{
    attachable_hud_item* item0 = m_attached_items[0];
    attachable_hud_item* item1 = m_attached_items[1];

    // A scene draws the hands by itself: it parks the weapon first and then asks for a cycle, so
    // "no item, nothing to draw" would leave a playing scene invisible.
    const bool scene = scene_active();

    if (!item0 && !item1 && !scene)
        return;

    const bool b_r0 = item0 && item0->need_renderable();
    const bool b_r1 = item1 && item1->need_renderable();

    if (!b_r0 && !b_r1 && !scene)
        return;

    if (m_model)
        GEnv.Render->add_Visual(context_id, root, m_model->dcast_RenderVisual(), m_transform);

    if (m_model_2)
        GEnv.Render->add_Visual(context_id, root, m_model_2->dcast_RenderVisual(), m_transform_2);

    // A two-hand scene owns the hands whole: the weapon is put away logically but its hud item
    // stays attached, and drawing it would put the knife over the scene. A one-hand scene keeps
    // the weapon in the other hand, so it is drawn. need_renderable is not the test - it is
    // about the scope zoom, not about a holstered item.
    if (!scene || m_scene_one_hand)
    {
        if (item0)
            item0->render(context_id, root);

        if (item1)
            item1->render(context_id, root);
    }

    if (m_scene_item_visual && scene)
        GEnv.Render->add_Visual(context_id, root, m_scene_item_visual, m_scene_item_transform);
}

void player_hud::render_shadow(u32 context_id, IRenderable* root)
{
    attachable_hud_item* item0 = m_attached_items[0];
    attachable_hud_item* item1 = m_attached_items[1];
    const bool scene = scene_active();

    if (!item0 && !item1 && !scene)
        return;

    const bool b_r0 = item0 && item0->need_renderable();
    const bool b_r1 = item1 && item1->need_renderable();

    if (!b_r0 && !b_r1 && !scene)
        return;

    // Visuals only, with the same transforms the main pass uses. attachable_hud_item::render
    // is deliberately not reused: it also runs render_hud_mode(), which registers the item's
    // light, and that must happen once per frame, not once per pass.
    if (m_model)
        GEnv.Render->add_Visual(context_id, root, m_model->dcast_RenderVisual(), m_transform);

    if (m_model_2)
        GEnv.Render->add_Visual(context_id, root, m_model_2->dcast_RenderVisual(), m_transform_2);

    if (!scene || m_scene_one_hand)
    {
        if (item0 && item0->m_model)
            GEnv.Render->add_Visual(context_id, root, item0->m_model->dcast_RenderVisual(), item0->m_item_transform);

        if (item1 && item1->m_model)
            GEnv.Render->add_Visual(context_id, root, item1->m_model->dcast_RenderVisual(), item1->m_item_transform);
    }

    if (m_scene_item_visual && scene)
        GEnv.Render->add_Visual(context_id, root, m_scene_item_visual, m_scene_item_transform);
}

u32 player_hud::motion_length(const shared_str& anim_name, const shared_str& hud_name, const CMotionDef*& md)
{
    // no definition unless one is found: a stale one kept from the last motion read its marks
    md = nullptr;
    const float speed = CalcMotionSpeed(anim_name, 1.0f);
    attachable_hud_item* pi = create_hud_item(hud_name);
    if (!pi)
        return 100; // ms, the same answer a missing motion gets
    const player_hud_motion* pm = pi->m_hand_motions.find_motion(anim_name);

    if (!pm)
        return 100; // ms TEMPORARY
    R_ASSERT2(pm,
        make_string("hudItem model [%s] has no motion with alias [%s]", hud_name.c_str(), anim_name.c_str()).c_str());
    IKinematicsAnimated* model = pi->m_monolithic ? smart_cast<IKinematicsAnimated*>(pi->m_model) : nullptr;
    return motion_length(pm->m_animations[0].mid, md, speed, model);
}

u32 player_hud::motion_length(const MotionID& M, const CMotionDef*& md, float speed, IKinematicsAnimated* itemModel) const
{
    IKinematicsAnimated* model = itemModel ? itemModel : m_model;
    md = model ? model->LL_GetMotionDef(M) : nullptr;
    // An id the model will not have. VERIFY is nothing in a release build, so this read of a
    // null definition was the crash a player sent in: an item that is not in the hands asks
    // for the length of its own animation through the HANDS rig, and the rig had just been
    // replaced under it. A length of zero is what every caller already reads as "no animation".
    if (!md)
        return 0;
    if (md->flags & esmStopAtEnd)
    {
        CMotion* motion = model->LL_GetRootMotion(M);
        return iFloor(0.5f + 1000.f * motion->GetLength() / (md->Dequantize(md->speed) * speed));
    }
    return 0;
}

void player_hud::update(const Fmatrix& cam_trans)
{
    Fmatrix trans = cam_trans;
    // only while the first-person hud is what is seen: in third person or a vehicle the actor's
    // shadow and everything else stay as they are
    CActor* viewer = smart_cast<CActor*>(Level().CurrentViewEntity());
    g_hud_mirror = psHUD_Flags.test(HUD_LEFT_HANDED) && viewer && viewer->HUDview() ? -1.f : 1.f;
    if (g_hud_mirror < 0.f)
    {
        // faster than multiplication by flip matrix
        trans.m[0][0] = -trans.m[0][0];
        trans.m[0][1] = -trans.m[0][1];
        trans.m[0][2] = -trans.m[0][2];
        trans.m[0][3] = -trans.m[0][3];
    }

    update_inertion(trans);

    attachable_hud_item* item0 = m_attached_items[0];
    attachable_hud_item* item1 = m_attached_items[1];

    // Each item's additions (sway, recoil) go to its own half: the weapon drives the right
    // matrix, the left-hand item the left one. trans_b is the state before any addition - the
    // hand a scene owns returns to it.
    const Fmatrix trans_b = trans;
    m_last_cam_trans = trans_b;
    Fmatrix trans_2 = trans;

    if (item0)
        item0->update_hud_additional(trans);
    if (item1)
        item1->update_hud_additional(trans_2);

    if (item0 && !item1)
        trans_2 = trans;
    else if (item1 && !item0)
        trans = trans_2;

    const bool monolithic = item0 && item0->m_monolithic || item1 && item1->m_monolithic;
    if (!m_model || monolithic)
    {
        m_transform = trans;
        m_transform_2 = trans_2;
    }
    else
    {
        Fvector m1pos = attach_pos(0), m2pos = attach_pos(1);
        Fvector m1rot = attach_rot(0), m2rot = attach_rot(1);

        const bool scene = scene_active();

        if (scene && (m_scene_hand == 2 || (!item0 && !item1)))
        {
            // The scene owns both hands (or nothing is held): the seat is the scene's.
            m1pos = m2pos = m_scene_hands_pos;
            m1rot = m2rot = m_scene_hands_rot;
            trans = trans_b;
            trans_2 = trans_b;
        }
        else if (m_scene_seat_k > 0.f)
        {
            // One-hand scene: the owned hand slides to the scene seat, the other stays on its
            // item. The factor itself is driven at the end of update.
            const bool right = (m_scene_hand_seat == 0);
            Fvector& hp = right ? m1pos : m2pos;
            Fvector& hr = right ? m1rot : m2rot;
            hp.lerp(hp, m_scene_hands_pos, m_scene_seat_k);
            hr.lerp(hr, m_scene_hands_rot, m_scene_seat_k);

            Fmatrix tb = trans_b;
            if (right)
            {
                tb.inertion(trans, m_scene_seat_k);
                trans = tb;
            }
            else
            {
                tb.inertion(trans_2, m_scene_seat_k);
                trans_2 = tb;
            }
        }

        m1rot.mul(PI / 180.f);
        m_attach_offset.setHPB(m1rot.x, m1rot.y, m1rot.z);
        m_attach_offset.translate_over(m1pos);

        m2rot.mul(PI / 180.f);
        m_attach_offset_2.setHPB(m2rot.x, m2rot.y, m2rot.z);
        m_attach_offset_2.translate_over(m2pos);

        m_transform.mul(trans, m_attach_offset);
        m_transform_2.mul(trans_2, m_attach_offset_2);

        m_model->UpdateTracks();
        m_model->dcast_PKinematics()->CalculateBones_Invalidate();
        m_model->dcast_PKinematics()->CalculateBones(TRUE);
        m_trail.capture(*m_model->dcast_PKinematics());

        if (m_model_2)
        {
            m_model_2->UpdateTracks();
            m_model_2->dcast_PKinematics()->CalculateBones_Invalidate();
            m_model_2->dcast_PKinematics()->CalculateBones(TRUE);
            m_trail_2.capture(*m_model_2->dcast_PKinematics());
        }
    }

    // The scene item moves here, once per frame, right after the hands: the grip bone is fresh.
    // Not in render_hud - that runs once per context and the animation would run ahead.
    if (m_scene_item_visual)
    {
        scene_item_calc_transform();

        if (m_scene_item_model)
        {
            m_scene_item_model->UpdateTracks();
            m_scene_item_model->dcast_PKinematics()->CalculateBones_Invalidate();
            m_scene_item_model->dcast_PKinematics()->CalculateBones(TRUE);
        }
    }

    if (item0)
        item0->update(true);

    if (item1)
        item1->update(true);

    // A one-hand scene gives the hand back the moment its own cycle is over, without waiting
    // for the script's stop: between the two the hand hung in the last pose. The scene itself
    // (item, drawing) stays until the stop.
    if (m_scene_hand != u8(-1) && m_scene_one_hand && m_scene_end && Device.dwTimeGlobal >= m_scene_end)
    {
        m_scene_hand = u8(-1);
        for (attachable_hud_item* hi : m_attached_items)
        {
            if (hi && hi->m_parent_hud_item)
                hi->m_parent_hud_item->PlayAnimIdle();
        }
    }

    if (m_scene_hand != u8(-1))
        m_scene_seat_k += Device.fTimeDelta * g_hud_scene_seat_in;
    else
        m_scene_seat_k -= Device.fTimeDelta * g_hud_scene_seat_out;

    clamp(m_scene_seat_k, 0.f, 1.f);
}

// Right copy: partitions 0 and 2 (partition 1 is its hidden left arm). Left copy: 0, 1 and 2.
// The ownership lock: while a scene holds a hand, an item's cycle skips that copy - with one
// model the root partition went to whoever played last, and the weapon's idle overrode the scene.
void player_hud::play_blend(u16 pid, const MotionID& M, BOOL bMixIn, float speed, bool script_anim, float start_time)
{
    switch (pid)
    {
    case 0: // both hands
    {
        if (!script_anim && m_scene_hand == 2)
            return;
        // Down without the scene flag: each half checks its own lock, otherwise a two-hand scene
        // would unlock a hand another scene owns.
        play_blend(1, M, bMixIn, speed, false, start_time);
        play_blend(2, M, bMixIn, speed, false, start_time);
        break;
    }
    case 1: // left
    {
        if (!script_anim && m_scene_hand == 1)
            return;
        if (!m_model_2)
            return;
        const u16 pc = m_model_2->partitions().count();
        for (u16 i = 0; i < pc; ++i)
            PlayHudCycle(*m_model_2, i, M, bMixIn, speed, start_time);
        m_model_2->dcast_PKinematics()->CalculateBones_Invalidate();
        break;
    }
    case 2: // right
    {
        if (!script_anim && m_scene_hand == 0)
            return;
        if (!m_model)
            return;
        const u16 pc = m_model->partitions().count();
        for (u16 i = 0; i < pc; ++i)
        {
            if (i == 1)
                continue;
            PlayHudCycle(*m_model, i, M, bMixIn, speed, start_time);
        }
        m_model->dcast_PKinematics()->CalculateBones_Invalidate();
        break;
    }
    default:
        break;
    }
}

player_hud_motion_container& player_hud::scene_motions(const shared_str& sect)
{
    auto it = m_scene_motions.find(sect);
    if (it == m_scene_motions.end())
    {
        player_hud_motion_container container;
        container.load(m_model, sect);
        it = m_scene_motions.emplace(sect, std::move(container)).first;
    }
    return it->second;
}

u32 player_hud::scene_motion_length(pcstr section, pcstr anim, float speed)
{
    if (!m_model || !section || !anim)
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
    if (!m_scene_item_visual)
        return;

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
        // The item hangs on the same half as the playing hand, or it would follow the right
        // matrix while the hand lives on the left. lh_lead_gun asks for the weapon grip
        // (anchor 0, the right half) whatever hand plays.
        const u16 idx = m_scene_item_lead_gun ? u16(0) : m_scene_item_attach;
        const bool left = !m_scene_item_lead_gun && (m_scene_hand == 1) && m_model_2;
        IKinematicsAnimated* model = left ? m_model_2 : m_model;
        const Fmatrix& base = left ? m_transform_2 : m_transform;

        IKinematics* k = model ? model->dcast_PKinematics() : nullptr;
        if (k && idx < m_ancors.size())
        {
            const Fmatrix ancor = k->LL_GetTransform(m_ancors[idx]);
            m_scene_item_transform.mul(base, ancor);
            m_scene_item_transform.mulB_43(m_scene_item_offset);
        }
        else
            m_scene_item_transform.mul(base, m_scene_item_offset);
    }
    else
        m_scene_item_transform.mul(m_transform, m_scene_item_offset);
}

// A scene is started from a script, and the script phase of the frame runs AFTER the hud update
// of that frame: the frame a scene starts on used to be drawn with the seat of the weapon just
// put away, an item matrix left from the previous scene and bones nobody recalculated after the
// new cycle was laid on - one frame of a pose out of nowhere before the animation began. Doing
// the update's scene work here, once, makes that frame the first frame of the animation.
void player_hud::scene_first_frame()
{
    if (!m_model)
        return;

    // A two-hand scene takes the seat at once (the update does the same); a one-hand seat
    // slides in over the next frames and must not be snapped here.
    if (m_scene_hand == 2)
    {
        Fvector ypr = m_scene_hands_rot;
        ypr.mul(PI / 180.f);
        m_attach_offset.setHPB(ypr.x, ypr.y, ypr.z);
        m_attach_offset.translate_over(m_scene_hands_pos);
        m_attach_offset_2 = m_attach_offset;
        m_transform.mul(m_last_cam_trans, m_attach_offset);
        m_transform_2.mul(m_last_cam_trans, m_attach_offset_2);
    }

    // The cycles were laid on above and the bones only invalidated: without the recalculation
    // the halves are drawn from whatever the pose was. UpdateTracks is not called on purpose -
    // the blends stand at the start of the cycle and the frame update advances them.
    m_model->dcast_PKinematics()->CalculateBones_Invalidate();
    m_model->dcast_PKinematics()->CalculateBones(TRUE);
    if (m_model_2)
    {
        m_model_2->dcast_PKinematics()->CalculateBones_Invalidate();
        m_model_2->dcast_PKinematics()->CalculateBones(TRUE);
    }

    // The item's matrix hangs on the grip bone just recalculated, so this order, not the other.
    scene_item_calc_transform();
    if (m_scene_item_model)
    {
        m_scene_item_model->dcast_PKinematics()->CalculateBones_Invalidate();
        m_scene_item_model->dcast_PKinematics()->CalculateBones(TRUE);
    }
}

// Is the visual this hud section names actually on disk? The model pool answers a miss with
// a fatal, which is right for level geometry and wrong for an item: a mod that ships a knife
// section without its hud model took the whole game down the moment the player drew it. The
// search is the pool's own (Instance_Load): the name as given, then $level$, then
// $game_meshes$, with .ogf appended when there is no extension.
static bool hud_visual_on_disk(const shared_str& sect)
{
    pcstr visual = nullptr;
    if (pSettings->line_exist(sect, "item_visual"))
        visual = pSettings->r_string(sect, "item_visual");
    else if (pSettings->line_exist(sect, "visual"))
        visual = pSettings->r_string(sect, "visual");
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

u32 player_hud::scene_play(u8 hand, pcstr section, pcstr anim, bool mix_in, float speed, u32 target_ms, u32 start_ms)
{
    if (!m_model || !section || !anim)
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

    // a scene's hands sit where its section says, by the form of the screen's shape or, tuned on one
    // kind of screen, by the other; a scene that says neither keeps them where the motion puts them
    m_scene_hands_pos = read_by_shape_or_zero(sect, "hands_position", UICore::is_widescreen());
    m_scene_hands_rot = read_by_shape_or_zero(sect, "hands_orientation", UICore::is_widescreen());

    const motion_descr& M = motion->m_animations[Random.randI(motion->m_animations.size())];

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
            m_scene_item_model->LL_SetBlendMinTimeEnabled(false);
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
            mid = m_scene_item_model->ID_Cycle_Safe("idle");

        if (mid.valid())
        {
            IKinematics* k_item = m_scene_item_model->dcast_PKinematics();
            if (k_item && m_scene_item_root_lock)
            {
                const u16 root_id = k_item->LL_GetBoneRoot();
                CBoneInstance& root = k_item->LL_GetBoneInstance(root_id);
                root.set_callback_overwrite(TRUE);
                root.mTransform.identity();
            }

            const u16 pc = m_scene_item_model->partitions().count();
            for (u16 pid = 0; pid < pc; ++pid)
                PlayHudCycle(*m_scene_item_model, pid, mid, mix_in ? TRUE : FALSE, eff_speed, start_ms * 0.001f);
            m_scene_item_model->dcast_PKinematics()->CalculateBones_Invalidate();
        }
        else if (m_scene_item_model)
            Msg("! [hud-scene] item [%s] has neither cycle [%s] nor idle", pSettings->r_string(sect, "item_visual"),
                item_anim.c_str());
    }

    // hand: 0 right, 1 left, 2 both. A one-hand scene lays its cycle on its hand only; the other
    // keeps holding and drawing the weapon (render_hud, the seat, play_blend all read this).
    m_scene_one_hand = (hand != 2);
    m_scene_hand = hand;
    m_scene_hand_seat = (hand == 0) ? u8(0) : u8(1);
    const u16 part = (hand == 2) ? u16(0) : (hand == 0 ? u16(2) : u16(1));

    if (g_hud_scene_dbg)
        Msg("~ [hud-scene] play: section [%s], cycle [%s] -> motion [%s], hand %u, target %u ms, attached [%s] + [%s]",
            section, anim, M.name.c_str(), u32(hand), target_ms,
            m_attached_items[0] ? m_attached_items[0]->m_sect_name.c_str() : "-",
            m_attached_items[1] ? m_attached_items[1]->m_sect_name.c_str() : "-");

    const CMotionDef* md = nullptr;
    play_blend(part, M.mid, mix_in ? TRUE : FALSE, eff_speed, true, start_ms * 0.001f);
    const u32 length = motion_length(M.mid, md, eff_speed, nullptr);

    // Started part way in, so what is left of it is that much shorter.
    const u32 left = (length > start_ms) ? (length - start_ms) : 0;
    m_scene_end = left ? (Device.dwTimeGlobal + left) : 0;
    m_scene_on = true;

    // Zero is "no scene", so the counter steps over it on wrap.
    if (++m_scene_serial == 0)
        m_scene_serial = 1;
    m_scene_id = m_scene_serial;
    m_scene_sect = sect;
    m_scene_anim = anim;
    m_scene_motion = M.name;
    m_scene_part = part;
    m_scene_speed = eff_speed;
    m_scene_started = Device.dwTimeGlobal - start_ms;

    scene_first_frame();

    return length;
}

void player_hud::scene_item_release()
{
    if (!m_scene_item_visual)
        return;

    IRenderVisual* v = m_scene_item_visual;
    m_scene_item_visual = nullptr;
    m_scene_item_model = nullptr;
    GEnv.Render->model_Delete(v);
}

void player_hud::scene_stop()
{
    scene_item_release();

    // Both hands get their idle back, not only the right one. A scene's cycle owns the
    // partition it sits on and play_blend refuses an item's own cycle while it does, so
    // nothing replays by itself. The weapon comes back anyway - the scripts that run a
    // two-hand scene end it with restore_weapon - but the item in the LEFT hand has no such
    // path: after the backpack scene a lamp stayed unanimated and undrawn while its light
    // went on burning, and only walking brought it back. The scene lets go of the hands first:
    // replayed under its lock, the idle was refused by that same play_blend, and a glowstick drawn
    // while the inventory held the backpack stayed out of sight with its light on. Only an item at
    // rest: one halfway through its draw or holster keeps that cycle's clock, which is what moves its
    // state on - an idle laid over it (the glowstick's is a one-frame pose, no clock at all) left a
    // glowstick shown by the eating scene "showing" for good, and the backpack waited on it forever.
    m_scene_one_hand = false;
    m_scene_hand = u8(-1);
    m_scene_on = false;
    m_scene_end = 0;
    m_scene_id = 0;
    for (attachable_hud_item* hi : m_attached_items)
    {
        if (hi && hi->m_parent_hud_item && hi->m_parent_hud_item->GetState() == CHUDState::eIdle)
            hi->m_parent_hud_item->PlayAnimIdle();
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
    if (m_scene_on)
        m_scene_end = 0;
}

bool player_hud::scene_hold(u32 id)
{
    if (!id || id != scene_id())
        return false;
    scene_hold();
    return true;
}

void player_hud::scene_rebind()
{
    const player_hud_motion* motion = m_model ? scene_motions(m_scene_sect).find_motion(m_scene_anim) : nullptr;
    if (!motion || motion->m_animations.empty())
    {
        // Hands of another rig (the 3D PDA's) know nothing of the cycle. Left standing, the scene
        // had no cycle on the new hands at all: they stood in their bind pose, and the scene item
        // hung on their grip bone right in front of the camera.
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
    // Laid where it left off: an outfit changed under a scene (the backpack held while a suit is
    // put on in the inventory) goes on without a jump.
    play_blend(m_scene_part, M->mid, FALSE, m_scene_speed, true, float(Device.dwTimeGlobal - m_scene_started) * 0.001f);
    scene_first_frame();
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

u32 player_hud::anim_play(u16 part, const MotionID& M, BOOL bMixIn, const CMotionDef*& md, float speed, IKinematicsAnimated* itemModel)
{
    m_cycle_start = 0.f;
    if (!itemModel && m_model)
    {
        // One item drives BOTH hands (it is held with two). Two items - each its own half.
        const u16 pid = (attached_item(0) && attached_item(1)) ? ((part == 0) ? u16(2) : u16(1)) : u16(0);
        // A cycle after a cycle starts where its pose meets the hands. Matched on the left copy,
        // which plays it on every partition; the right one has the other arm hidden.
        if (bMixIn)
        {
            IKinematics* right = m_model->dcast_PKinematics();
            IKinematics* left = m_model_2 ? m_model_2->dcast_PKinematics() : nullptr;
            if (pid == 0)
                m_cycle_start = match_cycle_start(*m_model, M, speed, {{right, &m_trail}, {left, &m_trail_2}});
            else if (pid == 1 && m_model_2)
                m_cycle_start = match_cycle_start(*m_model_2, M, speed, {{left, &m_trail_2}});
            else
                m_cycle_start = match_cycle_start(*m_model, M, speed, {{right, &m_trail}});
        }
        play_blend(pid, M, bMixIn, speed, false, m_cycle_start);
    }

    return motion_length(M, md, speed, itemModel);
}

void player_hud::update_additional(Fmatrix& trans) const
{
    if (m_attached_items[0])
        m_attached_items[0]->update_hud_additional(trans);

    if (m_attached_items[1])
        m_attached_items[1]->update_hud_additional(trans);
}

void player_hud::update_inertion(Fmatrix& trans) const
{
    if (inertion_allowed())
    {
        attachable_hud_item* pMainHud = m_attached_items[0];

        Fmatrix xform;
        Fvector& origin = trans.c;
        xform = trans;

        static Fvector st_last_dir = {0, 0, 0};

        // load params
        hud_item_measures::inertion_params inertion_data;
        if (pMainHud)
        { // Загружаем параметры инерции из основного худа
            inertion_data.m_pitch_offset_r = pMainHud->m_measures.m_inertion_params.m_pitch_offset_r;
            inertion_data.m_pitch_offset_n = pMainHud->m_measures.m_inertion_params.m_pitch_offset_n;
            inertion_data.m_pitch_offset_d = pMainHud->m_measures.m_inertion_params.m_pitch_offset_d;
            inertion_data.m_pitch_low_limit = pMainHud->m_measures.m_inertion_params.m_pitch_low_limit;
            inertion_data.m_origin_offset = pMainHud->m_measures.m_inertion_params.m_origin_offset;
            inertion_data.m_origin_offset_aim = pMainHud->m_measures.m_inertion_params.m_origin_offset_aim;
            inertion_data.m_tendto_speed = pMainHud->m_measures.m_inertion_params.m_tendto_speed;
            inertion_data.m_tendto_speed_aim = pMainHud->m_measures.m_inertion_params.m_tendto_speed_aim;
        }
        else
        { // Загружаем дефолтные параметры инерции
            inertion_data.m_pitch_offset_r = PITCH_OFFSET_R;
            inertion_data.m_pitch_offset_n = PITCH_OFFSET_N;
            inertion_data.m_pitch_offset_d = PITCH_OFFSET_D;
            inertion_data.m_pitch_low_limit = PITCH_LOW_LIMIT;
            inertion_data.m_origin_offset = ORIGIN_OFFSET;
            inertion_data.m_origin_offset_aim = ORIGIN_OFFSET_AIM;
            inertion_data.m_tendto_speed = TENDTO_SPEED;
            inertion_data.m_tendto_speed_aim = TENDTO_SPEED_AIM;
        }

        // calc difference
        Fvector diff_dir;
        diff_dir.sub(xform.k, st_last_dir);

        // clamp by PI_DIV_2
        Fvector last;
        last.normalize_safe(st_last_dir);
        float dot = last.dotproduct(xform.k);
        if (dot < EPS)
        {
            Fvector v0;
            v0.crossproduct(st_last_dir, xform.k);
            st_last_dir.crossproduct(xform.k, v0);
            diff_dir.sub(xform.k, st_last_dir);
        }

        // tend to forward
        float _tendto_speed, _origin_offset;
        if (pMainHud && pMainHud->m_parent_hud_item->GetCurrentHudOffsetIdx() > 0)
        { // Худ в режиме "Прицеливание"
            float factor = pMainHud->m_parent_hud_item->GetInertionFactor();
            _tendto_speed = inertion_data.m_tendto_speed_aim - (inertion_data.m_tendto_speed_aim - inertion_data.m_tendto_speed) * factor;
            _origin_offset =
                inertion_data.m_origin_offset_aim - (inertion_data.m_origin_offset_aim - inertion_data.m_origin_offset) * factor;
        }
        else
        { // Худ в режиме "От бедра"
            _tendto_speed = inertion_data.m_tendto_speed;
            _origin_offset = inertion_data.m_origin_offset;
        }

        // Фактор силы инерции
        if (pMainHud)
        {
            float power_factor = pMainHud->m_parent_hud_item->GetInertionPowerFactor();
            _tendto_speed *= power_factor;
            _origin_offset *= power_factor;
        }

        st_last_dir.mad(diff_dir, _tendto_speed * Device.fTimeDelta);
        origin.mad(diff_dir, _origin_offset);

        // pitch compensation
        float pitch = angle_normalize_signed(xform.k.getP());

        if (pMainHud)
            pitch *= pMainHud->m_parent_hud_item->GetInertionFactor();

        // Отдаление\приближение
        origin.mad(xform.k, -pitch * inertion_data.m_pitch_offset_d);

        // Сдвиг в противоположную часть экрана
        origin.mad(xform.i, -pitch * inertion_data.m_pitch_offset_r);

        // Подьём\опускание
        clamp(pitch, inertion_data.m_pitch_low_limit, PI);
        origin.mad(xform.j, -pitch * inertion_data.m_pitch_offset_n);
    }
}

attachable_hud_item* player_hud::create_hud_item(const shared_str& sect)
{
    current_player_hud_sect = sect;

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

    attachable_hud_item* item = xr_new<attachable_hud_item>(this, sect, m_model);
    m_pool.emplace(sect, item);
    return item;
}

bool player_hud::allow_activation(CHudItem* item) const
{
    if (m_attached_items[1])
        return m_attached_items[1]->m_parent_hud_item->CheckCompatibility(item);
    else
        return true;
}

void player_hud::attach_item(CHudItem* item)
{
    attachable_hud_item* pi = create_hud_item(item->HudSection());
    // No visual, no hud item. CHudItem already treats a null HudItemData() as "not in the
    // hands right now" everywhere it reads it, which is exactly what this is.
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

        if (item_idx == 0 && m_attached_items[1])
            m_attached_items[1]->m_parent_hud_item->CheckCompatibility(item);

        item->on_a_hud_attach();
    }
    pi->m_parent_hud_item = item;
}

void player_hud::detach_item_idx(u16 idx)
{
    if (nullptr == attached_item(idx))
        return;

    m_attached_items[idx]->m_parent_hud_item->on_b_hud_detach();

    m_attached_items[idx]->m_parent_hud_item = nullptr;
    m_attached_items[idx] = nullptr;

    if (idx == 1 && attached_item(0))
    {
        u16 part_idR = m_model->partitions().part_id("right_hand");
        u32 bc = m_model->LL_PartBlendsCount(part_idR);
        for (u32 bidx = 0; bidx < bc; ++bidx)
        {
            CBlend* BR = m_model->LL_PartBlend(part_idR, bidx);
            if (!BR)
                continue;

            MotionID M = BR->motionID;

            u16 pc = m_model->partitions().count();
            for (u16 pid = 0; pid < pc; ++pid)
            {
                if (pid != part_idR)
                {
                    CBlend* B = m_model->PlayCycle(pid, M, TRUE); // this can destroy BR calling UpdateTracks !
                    if (BR->blend_state() != CBlend::eFREE_SLOT)
                    {
                        u16 bop = B->bone_or_part;
                        *B = *BR;
                        B->bone_or_part = bop;
                    }
                }
            }

            // The left copy follows the weapon too, at the same point of the cycle: otherwise
            // it keeps the detached item's last pose until the weapon's next cycle.
            if (m_model_2 && BR->blend_state() != CBlend::eFREE_SLOT)
            {
                const u16 pc2 = m_model_2->partitions().count();
                for (u16 pid = 0; pid < pc2; ++pid)
                {
                    if (CBlend* B2 = m_model_2->PlayCycle(pid, M, TRUE))
                    {
                        u16 bop = B2->bone_or_part;
                        *B2 = *BR;
                        B2->bone_or_part = bop;
                    }
                }
            }
        }
    }
    else if (idx == 0 && attached_item(1))
    {
        // the item left takes both hands now: its idle goes on both again, past the guard that keeps
        // a cycle already playing
        CHudItem* left = attached_item(1)->m_parent_hud_item;
        if (left && left->GetState() == CHUDState::eIdle && !left->HudCycleRunsToEnd())
            left->PlayAnimIdle();
    }
}

void player_hud::detach_item(CHudItem* item)
{
    if (nullptr == item->HudItemData())
        return;

    const u16 item_idx = item->HudItemData()->m_attach_place_idx;

    if (m_attached_items[item_idx] == item->HudItemData())
    {
        detach_item_idx(item_idx);
    }
}

void player_hud::calc_transform(u16 attach_slot_idx, const Fmatrix& offset, Fmatrix& result) const
{
    // An item is placed from ITS half: anchor 0 lives on the right copy, anchor 1 on the left.
    const bool left = (attach_slot_idx != 0) && (m_model_2 != nullptr);
    IKinematicsAnimated* model = left ? m_model_2 : m_model;
    const Fmatrix& base = left ? m_transform_2 : m_transform;

    const attachable_hud_item* item = m_attached_items[attach_slot_idx];
    if (item && !item->m_monolithic && model && attach_slot_idx < m_ancors.size())
    {
        IKinematics* k = model->dcast_PKinematics();
        const Fmatrix ancor_m = k->LL_GetTransform(m_ancors[attach_slot_idx]);
        result.mul(base, ancor_m);
        result.mulB_43(offset);
    }
    else
    {
        result.mul(base, offset);
        VERIFY(!fis_zero(DET(result)));
    }
}

bool player_hud::inertion_allowed() const
{
    if (const attachable_hud_item* hi = m_attached_items[0])
    {
        return hi->m_parent_hud_item->HudInertionEnabled() && hi->m_parent_hud_item->HudInertionAllowed();
    }
    return true;
}

void player_hud::OnMovementChanged(ACTOR_DEFS::EMoveCommand cmd) const
{
    CHudItem* hudItem0 = m_attached_items[0] ? m_attached_items[0]->m_parent_hud_item : nullptr;
    CHudItem* hudItem1 = m_attached_items[1] ? m_attached_items[1]->m_parent_hud_item : nullptr;

    // A stop (cmd 0) picks the idle cycle again like any other change: through the item, so a
    // transition clip running is not cut and a cycle already playing is not started over.
    const ACTOR_DEFS::EMoveCommand move = cmd ? cmd : ACTOR_DEFS::mcAnyMove;
    if (hudItem0)
        hudItem0->OnMovementChanged(move);
    if (hudItem1)
        hudItem1->OnMovementChanged(move);
}
