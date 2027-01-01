#include "StdAfx.h"
#include "item/WeaponPistol.h"
#include "item/HudItem.h"
#include "item/Weapon.h"
#include "item/WeaponMagazined.h"

CWeaponPistol::CWeaponPistol()
{
    SetPending(FALSE);
}

CWeaponPistol::~CWeaponPistol() {}
void CWeaponPistol::net_Destroy() { inherited::net_Destroy(); }
bool CWeaponPistol::TakeSounds(const shared_str& section, bool test)
{
    static constexpr SoundLine lines[] = {
        {.key = "snd_close", .alias = "sndClose", .noise = SOUND_TYPE_WEAPON_RECHARGING, .exclusive = false},
    };
    const bool common = inherited::TakeSounds(section, test);
    return ReadSounds(lines, section, test) || common;
}

void CWeaponPistol::OnH_B_Chield() { inherited::OnH_B_Chield(); }
void CWeaponPistol::PlayAnimShow()
{
    VERIFY(GetState() == eShowing);

    if (GetAmmoElapsed() == 0)
        PlayHUDMotion("anm_show_empty", "anim_draw_empty", FALSE, this, GetState());
    else
        inherited::PlayAnimShow();
}

void CWeaponPistol::PlayAnimBore()
{
    if (GetAmmoElapsed() == 0)
        PlayHUDMotion("anm_bore_empty", "anim_empty", TRUE, this, GetState());
    else
        inherited::PlayAnimBore();
}

void CWeaponPistol::PlayAnimIdleSprint()
{
    if (GetAmmoElapsed() == 0)
    {
        PlayHUDMotion("anm_idle_sprint_empty", "anim_empty", TRUE, nullptr, GetState());
    }
    else
    {
        inherited::PlayAnimIdleSprint();
    }
}

shared_str CWeaponPistol::MovingClip(bool crouched) const
{
    if (GetAmmoElapsed())
        return inherited::MovingClip(crouched);
    return crouched ? "anm_idle_moving_crouch_empty" : "anm_idle_moving_empty";
}

void CWeaponPistol::PlayAnimIdle()
{
    if (TryPlayAnimIdle())
        return;

    if (GetAmmoElapsed() == 0)
    {
        PlayHUDMotion("anm_idle_empty", "anim_empty", TRUE, nullptr, GetState());
    }
    else
    {
        inherited::PlayAnimIdle();
    }
}

void CWeaponPistol::PlayAnimAim()
{
    if (GetAmmoElapsed() == 0)
        PlayHUDMotion("anm_idle_aim_empty", "anim_empty", TRUE, nullptr, GetState());
    else
        inherited::PlayAnimAim();
}

void CWeaponPistol::PlayAnimHide()
{
    VERIFY(GetState() == eHiding);
    if (GetAmmoElapsed() == 0)
    {
        PlayHUDMotion("anm_hide_empty", "anim_close", TRUE, this, GetState());
    }
    else
        inherited::PlayAnimHide();
}

void CWeaponPistol::PlayAnimShoot()
{
    VERIFY(GetState() == eFire);
    if (GetAmmoElapsed() > 1)
    {
        PlayHUDMotion("anm_shots", "anim_shoot", TRUE, this, GetState());
    }
    else
    {
        PlayHUDMotion("anm_shot_l", "anim_shot_last", TRUE, this, GetState());
    }
}

void CWeaponPistol::switch2_Reload() { inherited::switch2_Reload(); }
void CWeaponPistol::OnAnimationEnd(u32 state) { inherited::OnAnimationEnd(state); }
