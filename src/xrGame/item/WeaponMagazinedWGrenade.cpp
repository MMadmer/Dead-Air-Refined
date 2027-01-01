#include "StdAfx.h"
#include "item/WeaponMagazinedWGrenade.h"
#include "item/hands_offset.h"
#include "level/da_ai.h"
#include "object/Entity.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "xrEngine/xr_level_controller.h"
#include "Common/object_broker.h"
#include "item/player_hud.h"
#include "base/ammo_def.h"
#include "base/combat/WeaponMount.h"
#include "base/combat/WeaponStats.h"
#include "item/da_hud_obstacle.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/HudItem.h"
#include "item/inventory_item.h"
#include "item/item_events.h"
#include "object/IPlayer.h"
#include "object/item_brief.h"
#include "base/section_defs.h"
#include "object/ShootingObject.h"
#include "base/weapon_def.h"
#include "base/alife_space.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "object/entity_alive.h"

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
        {"snd_shoot_grenade", "sndShotG", SOUND_TYPE_WEAPON_SHOOTING, "launch"},
        {"snd_reload_grenade", "sndReloadG", SOUND_TYPE_WEAPON_RECHARGING, "reload"},
        {"snd_switch", "sndSwitch", SOUND_TYPE_WEAPON_RECHARGING, "handling"},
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
        m_DefaultCartridge2.Load(m_ammoTypes2.front(), 0);
}

void MagazineAside::save_state(SaveComponents::Writer& record) const
{
    if (m_rounds.empty() && !m_type)
        return;
    record.write(m_rounds.empty() ? m_type : m_rounds.back().m_LocalAmmoType);
    record.write(u16(m_rounds.size()));
}

void MagazineAside::load_state(SaveComponents::Reader& record, u16 /*version*/)
{
    const u8 type = record.read<u8>();
    const u16 rounds = record.read<u16>();
    if (!record.good())
        return;
    m_type = type;
    m_rounds.resize(rounds);
}

void CWeaponMagazinedWGrenade::net_Destroy()
{
    SaveComponents::detach(m_kept_aside);
    inherited::net_Destroy();
}

// What is loaded is of the list in use, so the launcher is in the hands before the magazines are read.
void CWeaponMagazinedWGrenade::net_Spawn_install_upgrades(CSE_Abstract* DC)
{
    inherited::net_Spawn_install_upgrades(DC);

    const auto* const weapon = smart_cast<CSE_ALifeItemWeaponMagazinedWGL*>(DC);
    if (!weapon || !weapon->m_bGrenadeMode || m_bGrenadeMode)
        return;
    m_flagsAddOnState = weapon->m_addon_flags.get();
    if (IsGrenadeLauncherAttached())
        PerformSwitchGL();
}

bool CWeaponMagazinedWGrenade::net_Spawn(CSE_Abstract* DC)
{
    CSE_ALifeItemWeapon* const weapon = smart_cast<CSE_ALifeItemWeapon*>(DC);
    R_ASSERT(weapon);

    BOOL l_res = inherited::net_Spawn(DC);

    UpdateGrenadeVisibility(!m_magazine.empty());
    SetPending(FALSE);

    m_ammoType2 = m_bGrenadeMode ? u8(0) : u8(weapon->a_elapsed_grenades.grenades_type);
    SaveComponents::attach(SaveComponents::SecondMagazine, ID(), cNameSect().c_str(), m_kept_aside);

    // an unbounded count from a save ran the filling below to OOM
    if (const size_t limit = size_t(std::max(m_stats.magazine, 0)); m_magazine2.size() > limit)
    {
        Msg("! [%s] save carries %zu rounds in the magazine that is not in use with capacity %zu - excess dropped",
            cNameSect().c_str(), m_magazine2.size(), limit);
        m_magazine2.resize(limit);
    }

    // the saved grenade type indexes m_ammoTypes2 unbounded - a config change between
    // saves walked past the vector
    if (m_ammoTypes2.empty())
    {
        Msg("! [%s] has no underbarrel ammo types - cartridge load skipped", cNameSect().c_str());
        m_magazine2.clear();
    }
    else
    {
        if (m_ammoType2 >= m_ammoTypes2.size())
        {
            Msg("! [%s] save carries grenade type %u of %u available - first one taken",
                cNameSect().c_str(), (u32)m_ammoType2, (u32)m_ammoTypes2.size());
            m_ammoType2 = 0;
        }

        m_DefaultCartridge2.Load(m_ammoTypes2[m_ammoType2], m_ammoType2);
        std::ranges::fill(m_magazine2, m_DefaultCartridge2);
    }
    WeightChanged();

    if (const auto& launcher = LauncherMagazine(); !launcher.empty() && !getRocketCount())
        CRocketLauncher::SpawnRocket(def_of<AmmoDef>(launcher.back().m_ammoSect).rocket, this);
    return l_res;
}

void CWeaponMagazinedWGrenade::switch2_Reload()
{
    VERIFY(GetState() == eReload);
    if (m_bGrenadeMode)
    {
        PlaySound("sndReloadG", get_LastFP2());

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

    return true;
}

void CWeaponMagazinedWGrenade::PerformSwitchGL()
{
    m_bGrenadeMode = !m_bGrenadeMode;

    m_ammoTypes.swap(m_ammoTypes2);
    std::swap(m_ammoType, m_ammoType2);
    std::swap(m_DefaultCartridge, m_DefaultCartridge2);

    m_magazine.swap(m_magazine2);
    WeightChanged();
}

bool CWeaponMagazinedWGrenade::Action(u16 cmd, u32 flags)
{
    if (m_bGrenadeMode && cmd == kWPN_FIRE && !IsPending())
    {
        if (flags & CMD_START)
        {
            if (!m_magazine.empty())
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

#include "item/Inventory.h"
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

void CWeaponMagazinedWGrenade::OnEvent(const GameEvent& event)
{
    inherited::OnEvent(event);
    switch (event.type)
    {
    case GE_OWNERSHIP_TAKE: CRocketLauncher::AttachRocket(event.as<GameEvent::Object>().id, this); break;
    case GE_OWNERSHIP_REJECT:
    case GE_LAUNCH_ROCKET:
    {
        bool bLaunch = (event.type == GE_LAUNCH_ROCKET);
        CRocketLauncher::DetachRocket(event.as<GameEvent::Release>().item, bLaunch);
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
    const shared_str ammo = m_magazine.back().m_ammoSect;
    m_magazine.pop_back();
    WeightChanged();

    LaunchRocket(*this, line, H_Parent()->ID());
    item_events::fired(*this, ammo, 1);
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
    if (!m_magazine.empty() && !getRocketCount())
        CRocketLauncher::SpawnRocket(def_of<AmmoDef>(m_ammoTypes[m_ammoType]).rocket, this);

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
    UpdateGrenadeVisibility(!m_magazine.empty() || S == eReload);
    if (S == eSwitch)
        item_events::launcher_switched(*this, m_bGrenadeMode);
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
        m_fLaunchSpeed = Sane(m_weapon_def->launch_speed + m_stats.launch_speed_change);
    else if (GrenadeLauncherAttachable() && IsGrenadeLauncherAttached())
        m_fLaunchSpeed = Sane(def_of<LauncherDef>(m_fit.launcher.name).launch_speed + m_stats.launch_speed_change);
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
            if (m_magazine.empty() || HasConditionType(eWeaponConditionChamberCycle))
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
            if (IPlayer* const player = player_of(H_Parent()))
            {
                CEntity::SEntityState st;
                player->body().g_State(st);
                if (st.bSprint)
                    act_state = state::sprint;
                else if (player->AnyMove())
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

void CWeaponMagazinedWGrenade::UpdateGrenadeVisibility(bool visibility)
{
    if (!GetHUDmode())
        return;
    HudItemData()->set_bone_visible(g_weapon_bones->grenade, visibility, TRUE);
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
    // The entity has said the same by now.
    bool launcher = false;
    load_data(launcher, input_packet);

    // How many rounds are in the magazine that is not in use; net_Spawn says of what kind.
    u32 rounds = 0;
    load_data(rounds, input_packet);
    if (m_ammoTypes2.empty())
        return;
    CCartridge round;
    round.Load(m_ammoTypes2.front(), 0);
    m_magazine2.resize(std::min(rounds, u32(u16(-1))), round);
}

void CWeaponMagazinedWGrenade::net_Export(NET_Packet& P)
{
    P.w_u8(m_bGrenadeMode ? 1 : 0);

    inherited::net_Export(P);
}

void CWeaponMagazinedWGrenade::TellEntity(CSE_Abstract& entity) const
{
    inherited::TellEntity(entity);

    auto* const weapon = smart_cast<CSE_ALifeItemWeapon*>(&entity);
    if (!weapon)
        return;
    const u8 type = m_bGrenadeMode ? LoadedAmmoType() : AsideAmmoType();
    weapon->a_elapsed_grenades.grenades_count = u8(std::min<size_t>(LauncherMagazine().size(), 0x3f)) & 0x3f;
    weapon->a_elapsed_grenades.grenades_type = type & 3;
}

float CWeaponMagazinedWGrenade::OwnWeight() const
{
    float res = inherited::OwnWeight();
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
    const u8 offset = inherited::GetCurrentHudOffsetIdx();
    return offset && m_bGrenadeMode ? u8(hands_offset::launcher) : offset;
}

ItemBrief CWeaponMagazinedWGrenade::Brief() const
{
    ItemBrief brief = inherited::Brief();
    if (!m_pInventory)
        return brief;

    // The two kinds of ammunition change places as the launcher is taken to hand.
    brief.launcher = m_bGrenadeMode;
    if (m_bGrenadeMode)
    {
        brief.kinds = CarriedOf(m_ammoTypes2);
        brief.kind = ItemBrief::NONE;
        brief.jammed = false;
    }
    if (IsGrenadeLauncherAttached())
        brief.grenades = CarriedOf(m_bGrenadeMode ? m_ammoTypes : m_ammoTypes2)[0];
    return brief;
}
