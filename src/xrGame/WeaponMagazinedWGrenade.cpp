#include "StdAfx.h"
#include "WeaponMagazinedWGrenade.h"
#include "da_ai.h"
#include "Entity.h"
#include "ParticlesObject.h"
#include "xrServer_Objects_ALife_Items.h"
#include "ExplosiveRocket.h"
#include "Actor.h"
#include "xrEngine/xr_level_controller.h"
#include "Level.h"
#include "Common/object_broker.h"
#include "game_base_space.h"
#include "player_hud.h"

CWeaponMagazinedWGrenade::CWeaponMagazinedWGrenade(ESoundTypes eSoundType) : CWeaponMagazined(eSoundType)
{
    m_ammoType2 = 0;
    m_bGrenadeMode = false;
}

CWeaponMagazinedWGrenade::~CWeaponMagazinedWGrenade() {}
void CWeaponMagazinedWGrenade::Load(LPCSTR section)
{
    CRocketLauncher::Load(section);
    inherited::Load(section);
    R_ASSERT3(m_weapon_def->fit.launcher.status != ALife::eAddonPermanent || m_weapon_def->launch_speed > 0.f,
        "A weapon made with a grenade launcher has no grenade_vel", section);
}

bool CWeaponMagazinedWGrenade::TakeSounds(const shared_str& section, bool test)
{
    static constexpr SoundLine lines[] = {
        {"snd_shoot_grenade", "sndShotG", SOUND_TYPE_WEAPON_SHOOTING},
        {"snd_reload_grenade", "sndReloadG", SOUND_TYPE_WEAPON_RECHARGING},
        {"snd_switch", "sndSwitch", SOUND_TYPE_WEAPON_RECHARGING},
    };
    const bool common = inherited::TakeSounds(section, test);
    return ReadSounds(lines, section, test) || common;
}

void CWeaponMagazinedWGrenade::TakeAmmoTypes()
{
    (m_bGrenadeMode ? m_ammoTypes2 : m_ammoTypes) = m_fit.ammo;
    (m_bGrenadeMode ? m_ammoTypes : m_ammoTypes2) = m_fit.grenades;
}

void CWeaponMagazinedWGrenade::TakeFirstAmmoType()
{
    inherited::TakeFirstAmmoType();
    m_ammoType2 = 0;
    if (!m_ammoTypes2.empty())
        m_DefaultCartridge2.Load(m_ammoTypes2.front().c_str(), 0);
}

void CWeaponMagazinedWGrenade::net_Destroy() { inherited::net_Destroy(); }
bool CWeaponMagazinedWGrenade::net_Spawn(CSE_Abstract* DC)
{
    CSE_ALifeItemWeapon* const weapon = smart_cast<CSE_ALifeItemWeapon*>(DC);
    R_ASSERT(weapon);

    BOOL l_res = inherited::net_Spawn(DC);

    UpdateGrenadeVisibility(!!iAmmoElapsed);
    SetPending(FALSE);

    iAmmoElapsed2 = weapon->a_elapsed_grenades.grenades_count;
    m_ammoType2 = weapon->a_elapsed_grenades.grenades_type;

    // the saved grenade type indexes m_ammoTypes2 unbounded - a config change between
    // saves walked past the vector
    if (m_ammoTypes2.empty())
    {
        Msg("! [%s] has no underbarrel ammo types - cartridge load skipped", cNameSect().c_str());
    }
    else
    {
        if (m_ammoType2 >= m_ammoTypes2.size())
        {
            Msg("! [%s] save carries grenade type %u of %u available - first one taken",
                cNameSect().c_str(), (u32)m_ammoType2, (u32)m_ammoTypes2.size());
            m_ammoType2 = 0;
        }

        m_DefaultCartridge2.Load(m_ammoTypes2[m_ammoType2].c_str(), m_ammoType2);
    }

    xr_vector<CCartridge>* pM = nullptr;
    bool b_if_grenade_mode = (m_bGrenadeMode && iAmmoElapsed && !getRocketCount());
    if (b_if_grenade_mode)
        pM = &m_magazine;

    bool b_if_simple_mode = (!m_bGrenadeMode && m_magazine2.size() && !getRocketCount());
    if (b_if_simple_mode)
        pM = &m_magazine2;

    if (b_if_grenade_mode || b_if_simple_mode)
    {
        shared_str fake_grenade_name = pSettings->r_string(pM->back().m_ammoSect, "fake_grenade_name");

        CRocketLauncher::SpawnRocket(fake_grenade_name.c_str(), this);
    }
    return l_res;
}

void CWeaponMagazinedWGrenade::switch2_Reload()
{
    VERIFY(GetState() == eReload);
    if (m_bGrenadeMode)
    {
        PlaySound("sndReloadG", get_LastFP2());
        da_ai_sense_on_reload(*this);

        PlayHUDMotion("anm_reload_g", "anim_reload_g", FALSE, this, GetState());
        SetPending(TRUE);
    }
    else
        inherited::switch2_Reload();
}

void CWeaponMagazinedWGrenade::OnShot()
{
    if (m_bGrenadeMode)
    {
        PlayAnimShoot();
        PlaySound("sndShotG", get_LastFP2());
        AddShotEffector();
        StartFlameParticles2();
        da_ai_sense_on_shot(*this);
    }
    else
        inherited::OnShot();
}

bool CWeaponMagazinedWGrenade::CanSwitchToGL()
{
    bool bUsefulStateToSwitch =
        ((eIdle == GetState()) || (eHidden == GetState()) || (eMisfire == GetState()) || (eMagEmpty == GetState())) &&
        (!IsPending());

    return bUsefulStateToSwitch && IsGrenadeLauncherAttached();
}

bool CWeaponMagazinedWGrenade::SwitchMode()
{
    if (!CanSwitchToGL())
        return false;

    OnZoomOut();

    SetPending(TRUE);

    PerformSwitchGL();

    PlaySound("sndSwitch", get_LastFP());

    PlayAnimModeSwitch();

    m_ammo_revision = 0;

    return true;
}

void CWeaponMagazinedWGrenade::PerformSwitchGL()
{
    m_bGrenadeMode = !m_bGrenadeMode;

    m_ammoTypes.swap(m_ammoTypes2);
    std::swap(m_ammoType, m_ammoType2);
    std::swap(m_DefaultCartridge, m_DefaultCartridge2);

    m_magazine.swap(m_magazine2);
    iAmmoElapsed = (int)m_magazine.size();
    WeightChanged();

    m_ammo_revision = 0;
}

bool CWeaponMagazinedWGrenade::Action(u16 cmd, u32 flags)
{
    if (m_bGrenadeMode && cmd == kWPN_FIRE)
    {
        if (IsPending())
            return false;

        if (flags & CMD_START)
        {
            if (iAmmoElapsed)
                LaunchGrenade();

            if (GetState() == eIdle)
                OnEmptyClick();
        }
        return true;
    }
    if (inherited::Action(cmd, flags))
        return true;

    switch (cmd)
    {
    case kWPN_FUNC:
    {
        if (flags & CMD_START && !IsPending() && CanSwitchToGL())
            SwitchState(eSwitch);
        return true;
    }
    }
    return false;
}

#include "Inventory.h"
#include "InventoryOwner.h"
void CWeaponMagazinedWGrenade::state_Fire(float dt)
{
    VERIFY(m_stats.interval > 0.f);

    //режим стрельбы подствольника
    if (m_bGrenadeMode)
    {
    }
    //режим стрельбы очередями
    else
        inherited::state_Fire(dt);
}

void CWeaponMagazinedWGrenade::OnEvent(NET_Packet& P, u16 type)
{
    inherited::OnEvent(P, type);
    u16 id;
    switch (type)
    {
    case GE_OWNERSHIP_TAKE:
    {
        P.r_u16(id);
        CRocketLauncher::AttachRocket(id, this);
    }
    break;
    case GE_OWNERSHIP_REJECT:
    case GE_LAUNCH_ROCKET:
    {
        bool bLaunch = (type == GE_LAUNCH_ROCKET);
        P.r_u16(id);
        CRocketLauncher::DetachRocket(id, bLaunch);
        if (bLaunch)
        {
            PlayAnimShoot();
            PlaySound("sndShotG", get_LastFP2());
            AddShotEffector();
            StartFlameParticles2();
        }
        break;
    }
    }
}

void CWeaponMagazinedWGrenade::LaunchGrenade()
{
    if (!getRocketCount())
        return;
    R_ASSERT(m_bGrenadeMode);

    combat::Line line = LineOfFire();
    line.position = get_LastFP2();
    // the grenade leaves from where the launcher is held, not from where a wall has turned it
    if (const attachable_hud_item* hud_item = HudItemData())
        hud_item->m_obstacle.undo(line.position);
    if (IsZoomed() && ParentIsActor())
        line.direction = LobbedDirection(line);

    VERIFY(m_magazine.size());
    m_magazine.pop_back();
    --iAmmoElapsed;
    WeightChanged();
    VERIFY((u32)iAmmoElapsed == m_magazine.size());

    LaunchRocket(*this, line, H_Parent()->ID());
}

void CWeaponMagazinedWGrenade::FireEnd()
{
    if (m_bGrenadeMode)
    {
        CWeapon::FireEnd();
    }
    else
        inherited::FireEnd();
}

void CWeaponMagazinedWGrenade::OnMagazineEmpty()
{
    if (m_bGrenadeMode)
    {
        if (GetState() == eIdle)
            OnEmptyClick();
    }
    else
        inherited::OnMagazineEmpty();
}

void CWeaponMagazinedWGrenade::ReloadMagazine()
{
    if (!m_bGrenadeMode)
    {
        inherited::ReloadMagazine();
        return;
    }

    // Grenade mode shares the container but not the rifle's transient magazine state.
    constexpr u32 primary_magazine_conditions =
        eWeaponConditionChamberCycle | eWeaponConditionMagazineRemoved;
    const u32 saved_primary_conditions = GetConditionType() & primary_magazine_conditions;
    SetConditionType(GetConditionType() & ~primary_magazine_conditions);

    inherited::ReloadMagazine();

    //перезарядка подствольного гранатомета
    if (iAmmoElapsed && !getRocketCount())
    {
        shared_str fake_grenade_name = pSettings->r_string(m_ammoTypes[m_ammoType].c_str(), "fake_grenade_name");

        CRocketLauncher::SpawnRocket(fake_grenade_name.c_str(), this);
    }

    SetConditionType((GetConditionType() & ~primary_magazine_conditions) | saved_primary_conditions);
}

void CWeaponMagazinedWGrenade::UnloadMagazine(bool spawn_ammo)
{
    if (!m_bGrenadeMode)
    {
        inherited::UnloadMagazine(spawn_ammo);
        return;
    }

    const u32 condition_type = GetConditionType();
    inherited::UnloadMagazine(spawn_ammo);
    SetConditionType(condition_type);
}

void CWeaponMagazinedWGrenade::OnStateSwitch(u32 S, u32 oldState)
{
    switch (S)
    {
    case eSwitch:
    {
        if (!SwitchMode())
        {
            SwitchState(eIdle);
            return;
        }
    }
    break;
    }

    inherited::OnStateSwitch(S, oldState);
    UpdateGrenadeVisibility(!!iAmmoElapsed || S == eReload);
}

void CWeaponMagazinedWGrenade::OnAnimationEnd(u32 state)
{
    switch (state)
    {
    case eSwitch: { SwitchState(eIdle);
    }
    break;
    }
    inherited::OnAnimationEnd(state);
}

void CWeaponMagazinedWGrenade::OnH_B_Independent(bool just_before_destroy)
{
    inherited::OnH_B_Independent(just_before_destroy);

    SetPending(FALSE);
    if (m_bGrenadeMode)
    {
        SetState(eIdle);
        SetPending(FALSE);
    }
}

bool CWeaponMagazinedWGrenade::Attach(PIItem pIItem, bool b_send_event)
{
    const bool had_launcher = IsGrenadeLauncherAttached();
    const bool attached = inherited::Attach(pIItem, b_send_event);
    // The hands hold a weapon with a launcher in another way.
    if (IsGrenadeLauncherAttached() != had_launcher && GetState() == eIdle)
        PlayAnimIdle();
    return attached;
}

bool CWeaponMagazinedWGrenade::Detach(LPCSTR item_section_name, bool b_spawn_item)
{
    const bool launcher = m_fit.launcher.name == item_section_name && CanDetach(item_section_name);
    if (launcher)
    {
        // The launcher goes without its grenade.
        if (!m_bGrenadeMode)
            PerformSwitchGL();
        UnloadMagazine();
        PerformSwitchGL();
    }

    const bool detached = inherited::Detach(item_section_name, b_spawn_item);
    if (launcher && GetState() == eIdle)
        PlayAnimIdle();
    return detached;
}

void CWeaponMagazinedWGrenade::InitAddons()
{
    inherited::InitAddons();

    if (m_weapon_def->fit.launcher.status == ALife::eAddonPermanent)
        m_fLaunchSpeed = m_weapon_def->launch_speed + m_stats.launch_speed_change;
    else if (GrenadeLauncherAttachable() && IsGrenadeLauncherAttached())
        m_fLaunchSpeed = def_of<LauncherDef>(m_fit.launcher.name).launch_speed + m_stats.launch_speed_change;
}

bool CWeaponMagazinedWGrenade::UseScopeTexture()
{
    if (IsGrenadeLauncherAttached() && m_bGrenadeMode)
        return false;

    return true;
};

float CWeaponMagazinedWGrenade::CurrentZoomFactor()
{
    if (IsGrenadeLauncherAttached() && m_bGrenadeMode)
        return m_zoom_params.m_fIronSightZoomFactor;
    return inherited::CurrentZoomFactor();
}

//виртуальные функции для проигрывания анимации HUD
void CWeaponMagazinedWGrenade::PlayAnimShow()
{
    VERIFY(GetState() == eShowing);
    if (IsGrenadeLauncherAttached())
    {
        if (!m_bGrenadeMode)
            PlayHUDMotion("anm_show_w_gl", "anim_draw_gl", FALSE, this, GetState());
        else
            PlayHUDMotion("anm_show_g", "anim_draw_g", FALSE, this, GetState());
    }
    else
        PlayHUDMotion("anm_show", "anim_draw", FALSE, this, GetState());
}

void CWeaponMagazinedWGrenade::PlayAnimHide()
{
    VERIFY(GetState() == eHiding);

    if (IsGrenadeLauncherAttached())
        if (!m_bGrenadeMode)
            PlayHUDMotion("anm_hide_w_gl", "anim_holster_gl", TRUE, this, GetState());
        else
            PlayHUDMotion("anm_hide_g", "anim_holster_g", TRUE, this, GetState());

    else
        PlayHUDMotion("anm_hide", "anim_holster", TRUE, this, GetState());
}

void CWeaponMagazinedWGrenade::PlayAnimReload()
{
    auto state = GetState();
    VERIFY(state == eReload);

    if (IsGrenadeLauncherAttached())
    {
        if (bMisfire)
        {
            if (isHUDAnimationExist("anm_reload_misfire_w_gl"))
                PlayHUDMotion("anm_reload_misfire_w_gl", true, this, state);
            else if (isHUDAnimationExist("anm_reload_empty_w_gl"))
                PlayHUDMotion("anm_reload_empty_w_gl", true, this, state);
            else
                PlayHUDMotion("anm_reload_w_gl", "anim_reload_gl", true, this, state);
        }
        else
        {
            if (iAmmoElapsed == 0 || HasConditionType(eWeaponConditionChamberCycle))
            {
                if (isHUDAnimationExist("anm_reload_empty_w_gl"))
                    PlayHUDMotion("anm_reload_empty_w_gl", true, this, state);
                else
                    PlayHUDMotion("anm_reload_w_gl", "anim_reload_gl", true, this, state);
            }
            else
                PlayHUDMotion("anm_reload_w_gl", "anim_reload_gl", true, this, state);
        }
    }
    else
        inherited::PlayAnimReload();
}

void CWeaponMagazinedWGrenade::PlayAnimIdle()
{
    if (IsGrenadeLauncherAttached())
    {
        if (IsZoomed())
        {
            if (m_bGrenadeMode)
                PlayHUDMotion("anm_idle_g_aim", "anim_idle_g_aim", /*FALSE*/TRUE, nullptr, GetState()); //AVO: fix fast anim switch
            else
                PlayHUDMotion("anm_idle_w_gl_aim", "anim_idle_gl_aim", TRUE, nullptr, GetState());
        }
        else
        {
            enum class state
            {
                idle,
                sprint,
                moving,
                crouch
            };
            state act_state = state::idle;
            if (const auto actor = smart_cast<CActor*>(H_Parent()))
            {
                CEntity::SEntityState st;
                actor->g_State(st);
                if (st.bSprint)
                    act_state = state::sprint;
                else if (actor->AnyMove())
                {
                    if (st.bCrouch)
                        act_state = state::crouch;
                    else
                        act_state = state::moving;
                }
            }

            if (m_bGrenadeMode)
            {
                switch (act_state)
                {
                case state::idle:
                {
                    PlayHUDMotion("anm_idle_g", "anim_idle_g", true, nullptr, GetState());
                    break;
                }
                case state::sprint:
                {
                    PlayHUDMotion("anm_idle_sprint_g", "anim_idle_g", true, nullptr, GetState());
                    break;
                }
                case state::crouch:
                {
                    if (isHUDAnimationExist("anm_idle_moving_crouch_g"))
                    {
                        PlayHUDMotion("anm_idle_moving_crouch_g", true, nullptr, GetState());
                        break;
                    }
                    [[fallthrough]];
                }
                case state::moving:
                {
                    PlayHUDMotion("anm_idle_moving_g", "anim_idle_g", true, nullptr, GetState());
                    break;
                }
                } // switch (act_state)
            }
            else
            {
                switch (act_state)
                {
                case state::idle:
                {
                    PlayHUDMotion("anm_idle_w_gl", "anim_idle_gl", true, nullptr, GetState());
                    break;
                }
                case state::sprint:
                {
                    PlayHUDMotion("anm_idle_sprint_w_gl", "anim_idle_sprint", true, nullptr, GetState());
                    break;
                }
                case state::crouch:
                {
                    if (isHUDAnimationExist("anm_idle_moving_crouch_w_gl"))
                    {
                        PlayHUDMotion("anm_idle_moving_crouch_w_gl", true, nullptr, GetState());
                        break;
                    }
                    [[fallthrough]];
                }
                case state::moving:
                {
                    PlayHUDMotion("anm_idle_moving_w_gl", "anim_idle_gl", true, nullptr, GetState());
                    break;
                }
                } // switch (act_state)
            }
        }
    }
    else
        inherited::PlayAnimIdle();
}

void CWeaponMagazinedWGrenade::PlayAnimShoot()
{
    if (m_bGrenadeMode)
    {
        PlayHUDMotion("anm_shots_g", "anim_shoot_g", TRUE, this, eFire);
    }
    else
    {
        VERIFY(GetState() == eFire);
        if (IsGrenadeLauncherAttached())
            PlayHUDMotion("anm_shots_w_gl", "anim_shoot_gl", TRUE, this, GetState());
        else
            inherited::PlayAnimShoot();
    }
}

void CWeaponMagazinedWGrenade::PlayAnimModeSwitch()
{
    // Respect SOC/CS/COP animations naming with two possible animation assignments and do not spam in logs on checks.
    // Possible place to inject anm_switch_g_empty / anm_switch_empty logics later with CoC/anomaly-like implementation.
    cpcstr animation = m_bGrenadeMode ? WhichHUDAnimationExist("anm_switch_g", "anim_switch_grenade_on", true) : WhichHUDAnimationExist("anm_switch", "anim_switch_grenade_off", true);

    if (animation)
        PlayHUDMotion(animation, TRUE, this, eSwitch);
    else
        SwitchState(eSwitch);
}

void CWeaponMagazinedWGrenade::PlayAnimBore()
{
    if (IsGrenadeLauncherAttached())
    {
        if (m_bGrenadeMode)
            PlayHUDMotion("anm_bore_g", "anim_idle_g", TRUE, this, GetState());
        else
            PlayHUDMotion("anm_bore_w_gl", "anim_idle_gl", TRUE, this, GetState());
    }
    else
        inherited::PlayAnimBore();
}

void CWeaponMagazinedWGrenade::UpdateSounds()
{
    inherited::UpdateSounds();
    Fvector P = get_LastFP();
    m_sounds.SetPosition("sndShotG", P);
    m_sounds.SetPosition("sndReloadG", P);
    m_sounds.SetPosition("sndSwitch", P);
}

void CWeaponMagazinedWGrenade::UpdateGrenadeVisibility(bool visibility)
{
    if (!GetHUDmode())
        return;
    HudItemData()->set_bone_visible("grenade", visibility, TRUE);
}

void CWeaponMagazinedWGrenade::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    save_data(m_bGrenadeMode, output_packet);
    save_data(m_magazine2.size(), output_packet);
}

void CWeaponMagazinedWGrenade::load(IReader& input_packet)
{
    inherited::load(input_packet);
    bool b = false;
    load_data(b, input_packet);
    if (b != m_bGrenadeMode)
        SwitchMode();

    u32 sz = 0;
    load_data(sz, input_packet);

    // an unbounded count from the packet ran the loop below to OOM
    const u32 limit = u32(std::max(m_stats.magazine, 0));
    if (sz > limit)
    {
        Msg("! [%s] save carries %u underbarrel rounds with capacity %u - excess dropped",
            cNameSect().c_str(), sz, limit);
        sz = limit;
    }

    if (m_ammoTypes2.empty())
        return;
    if (m_ammoType2 >= m_ammoTypes2.size())
        m_ammoType2 = 0;

    CCartridge l_cartridge;
    l_cartridge.Load(m_ammoTypes2[m_ammoType2].c_str(), m_ammoType2);

    while (sz > m_magazine2.size())
        m_magazine2.push_back(l_cartridge);
    WeightChanged();
}

void CWeaponMagazinedWGrenade::net_Export(NET_Packet& P)
{
    P.w_u8(m_bGrenadeMode ? 1 : 0);

    inherited::net_Export(P);
}

float CWeaponMagazinedWGrenade::Weight() const
{
    float res = inherited::Weight();
    res += GetMagazineWeight(m_magazine2);

    return res;
}

bool CWeaponMagazinedWGrenade::IsNecessaryItem(const shared_str& item_sect)
{
    return (std::find(m_ammoTypes.begin(), m_ammoTypes.end(), item_sect) != m_ammoTypes.end() ||
        std::find(m_ammoTypes2.begin(), m_ammoTypes2.end(), item_sect) != m_ammoTypes2.end());
}

u8 CWeaponMagazinedWGrenade::GetCurrentHudOffsetIdx()
{
    bool b_aiming = ((IsZoomed() && m_zoom_params.m_fZoomRotationFactor <= 1.f) ||
        (!IsZoomed() && m_zoom_params.m_fZoomRotationFactor > 0.f));

    if (!b_aiming)
        return 0;
    else if (m_bGrenadeMode)
        return 2;
    else
        return 1;
}

bool CWeaponMagazinedWGrenade::GetBriefInfo(II_BriefInfo& info)
{
    // An item on its way out of the inventory (released, or taken by a script) has none any more.
    if (!m_pInventory)
        return false;
    string32 int_str;
    const int ae = GetAmmoElapsed();
    xr_sprintf(int_str, "%d", ae);
    info.cur_ammo._set(int_str);
    if (HasFireModes())
    {
        if (m_iQueueSize == WEAPON_ININITE_QUEUE)
            info.fire_mode._set("A");
        else
        {
            xr_sprintf(int_str, "%d", m_iQueueSize);
            info.fire_mode._set(int_str);
        }
    }
    else
        info.fire_mode._set("");

    if (!m_bGrenadeMode && (HasConditionType(eWeaponConditionChamberCycle) || bMisfire))
        info.fire_mode._set("X");

    if (m_pInventory->Revision() == m_ammo_revision)
        return false;

    const size_t at_size = m_bGrenadeMode ? m_ammoTypes2.size() : m_ammoTypes.size();
    if (unlimited_ammo() || at_size == 0)
    {
        info.fmj_ammo._set("--");
        info.ap_ammo._set("--");
        info.third_ammo._set("--"); //Alundaio
        info.total_ammo = "--";
    }
    else
    {
        //Alundaio: Added third ammo type and cleanup
        info.fmj_ammo._set("");
        info.ap_ammo._set("");
        info.third_ammo._set("");

        if (at_size >= 1)
        {
            const int fmj = m_bGrenadeMode ? GetAmmoCount2(0) : GetAmmoCount(0);
            xr_sprintf(int_str, "%d", fmj);
            info.fmj_ammo._set(int_str);
        }
        if (at_size >= 2)
        {
            const int ap = m_bGrenadeMode ? GetAmmoCount2(1) : GetAmmoCount(1);
            xr_sprintf(int_str, "%d", ap);
            info.ap_ammo._set(int_str);
        }
        if (at_size >= 3)
        {
            const int third = m_bGrenadeMode ? GetAmmoCount2(2) : GetAmmoCount(2);
            xr_sprintf(int_str, "%d", third);
            info.third_ammo._set(int_str);
        }

        const int ac = GetSuitableAmmoTotal();
        xr_sprintf(int_str, "%d", ac - ae);
        info.total_ammo = int_str;
        //-Alundaio
    }

    if (ae != 0 && m_magazine.size() != 0)
    {
        info.icon = m_ammoTypes[m_magazine.back().m_LocalAmmoType];
        info.name = item_defs()[info.icon].name_short();
    }
    else
    {
        info.icon = m_ammoTypes[m_ammoType];
        info.name = item_defs()[info.icon].name_short();
    }

    if (!IsGrenadeLauncherAttached())
    {
        info.grenade = "";
        return false;
    }

    int total2 = m_bGrenadeMode ? GetAmmoCount(0) : GetAmmoCount2(0);
    if (unlimited_ammo())
        xr_sprintf(int_str, "--");
    else
    {
        if (total2)
            xr_sprintf(int_str, "%d", total2);
        else
            xr_sprintf(int_str, "X");
    }
    info.grenade = int_str;

    return true;
}

int CWeaponMagazinedWGrenade::GetAmmoCount2(u8 ammo2_type) const
{
    VERIFY(m_pInventory);
    R_ASSERT(ammo2_type < m_ammoTypes2.size());

    return GetAmmoCount_forType(m_ammoTypes2[ammo2_type]);
}
