#include "StdAfx.h"
#include "item/weaponBM16.h"
#include "item/HudItem.h"
#include "item/Weapon.h"
#include "item/WeaponMagazined.h"
#include "item/WeaponShellLoaded.h"
#include "xrServices/BugReportService.h"

CWeaponBM16::~CWeaponBM16() {}
bool CWeaponBM16::TakeSounds(const shared_str& section, bool test)
{
    static constexpr SoundLine lines[] = {{"snd_reload_1", "sndReload1", SOUND_TYPE_WEAPON_RECHARGING}};
    const bool common = inherited::TakeSounds(section, test);
    return ReadSounds(lines, section, test) || common;
}

void CWeaponBM16::PlayReloadSound()
{
    if (m_magazine.size() == 1)
        PlaySound("sndReload1", get_LastFP());
    else
        PlaySound("sndReload", get_LastFP());
}

void CWeaponBM16::PlayAnimShoot()
{
    switch (m_magazine.size())
    {
    case 1: PlayHUDMotion("anm_shot_1", "anim_shoot_1", FALSE, this, GetState()); break;
    case 2: PlayHUDMotion("anm_shot_2", "anim_shoot", FALSE, this, GetState()); break;
    }
}

void CWeaponBM16::PlayAnimShow()
{
    switch (m_magazine.size())
    {
    case 0: PlayHUDMotion("anm_show_0", "anim_draw", TRUE, this, GetState()); break;
    case 1: PlayHUDMotion("anm_show_1", "anim_draw", TRUE, this, GetState()); break;
    case 2: PlayHUDMotion("anm_show_2", "anim_draw", TRUE, this, GetState()); break;
    }
}

void CWeaponBM16::PlayAnimHide()
{
    switch (m_magazine.size())
    {
    case 0: PlayHUDMotion("anm_hide_0", "anim_holster", TRUE, this, GetState()); break;
    case 1: PlayHUDMotion("anm_hide_1", "anim_holster", TRUE, this, GetState()); break;
    case 2: PlayHUDMotion("anm_hide_2", "anim_holster", TRUE, this, GetState()); break;
    }
}

void CWeaponBM16::PlayAnimBore()
{
    switch (m_magazine.size())
    {
    case 0: PlayHUDMotion("anm_bore_0", "anim_idle", TRUE, this, GetState()); break;
    case 1: PlayHUDMotion("anm_bore_1", "anim_idle_1", TRUE, this, GetState()); break;
    case 2: PlayHUDMotion("anm_bore_2", "anim_idle_2", TRUE, this, GetState()); break;
    }
}

void CWeaponBM16::PlayAnimReload()
{
    bool b_both = HaveCartridgeInInventory(2);

    VERIFY(GetState() == eReload);

    if ((m_magazine.size() == 1 || !b_both) &&
        (m_set_next_ammoType_on_reload == undefined_ammo_type || m_ammoType == m_set_next_ammoType_on_reload))
        PlayHUDMotion("anm_reload_1", "anim_reload_1", TRUE, this, GetState());
    else
        PlayHUDMotion("anm_reload_2", "anim_reload", TRUE, this, GetState());
}

shared_str CWeaponBM16::MovingClip(bool crouched) const
{
    constexpr pcstr walk[]{ "anm_idle_moving_0", "anm_idle_moving_1", "anm_idle_moving_2" };
    constexpr pcstr crouch[]{ "anm_idle_moving_crouch_0", "anm_idle_moving_crouch_1", "anm_idle_moving_crouch_2" };
    const size_t loaded = std::min<size_t>(m_magazine.size(), 2);
    return crouched ? crouch[loaded] : walk[loaded];
}

void CWeaponBM16::PlayAnimIdleSprint()
{
    switch (m_magazine.size())
    {
    case 0: PlayHUDMotion("anm_idle_sprint_0", "anim_idle", TRUE, this, GetState()); break;
    case 1: PlayHUDMotion("anm_idle_sprint_1", "anim_idle_1", TRUE, this, GetState()); break;
    case 2: PlayHUDMotion("anm_idle_sprint_2", "anim_idle_2", TRUE, this, GetState()); break;
    }
}

void CWeaponBM16::PlayAnimIdle()
{
    if (TryPlayAnimIdle())
        return;

    if (IsZoomed())
    {
        switch (m_magazine.size())
        {
        case 0: { PlayHUDMotion("anm_idle_aim_0", "anim_idle", TRUE, nullptr, GetState());
        }
        break;
        case 1: { PlayHUDMotion("anm_idle_aim_1", "anim_zoomed_idle_1", TRUE, nullptr, GetState());
        }
        break;
        case 2: { PlayHUDMotion("anm_idle_aim_2", "anim_zoomedidle_2", TRUE, nullptr, GetState());
        }
        break;
        };
    }
    else
    {
        switch (m_magazine.size())
        {
        case 0: { PlayHUDMotion("anm_idle_0", "anim_idle", TRUE, nullptr, GetState());
        }
        break;
        case 1: { PlayHUDMotion("anm_idle_1", "anim_idle_1", TRUE, nullptr, GetState());
        }
        break;
        case 2: { PlayHUDMotion("anm_idle_2", "anim_idle_2", TRUE, nullptr, GetState());
        }
        break;
        };
    }
}
