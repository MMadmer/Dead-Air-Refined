#include "pch_script.h"

#include "WeaponMagazined.h"
#include "da_shells.h"
#include "da_ai.h"
#include "Actor.h"
#include "ParticlesObject.h"
#include "Scope.h"
#include "Silencer.h"
#include "GrenadeLauncher.h"
#include "Inventory.h"
#include "InventoryOwner.h"
#include "xrServer_Objects_ALife_Items.h"
#include "ActorEffector.h"
#include "EffectorZoomInertion.h"
#include "xrEngine/xr_level_controller.h"
#include "GameUI.h"
#include "Common/object_broker.h"
#include "ui/UIXmlInit.h"
#include "xrUICore/Static/UIStatic.h"
#include "game_object_space.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "script_game_object.h"
#include "HudSound.h"

#include <bit>

CWeaponMagazined::CWeaponMagazined(ESoundTypes eSoundType)
    : CWeapon(), m_sound_kind(eSoundType), m_bStopedAfterQueueFired(false)
{
    m_sounds_enabled = true;

    m_sSndShotCurrent = nullptr;

    m_bFireSingleShot = false;
    m_iShotNum = 0;
    m_iQueueSize = WEAPON_ININITE_QUEUE;
}

CWeaponMagazined::~CWeaponMagazined()
{
    // sounds
}

void CWeaponMagazined::net_Destroy() { inherited::net_Destroy(); }

bool CWeaponMagazined::ReadSounds(const std::span<const SoundLine> lines, const shared_str& section, const bool test)
{
    const bool own = m_weapon_def->section == section;
    bool names = false;
    for (const SoundLine& line : lines)
    {
        const pcstr named = pSettings->read_if_exists<pcstr>(section, line.key, nullptr);
        const bool here = named && *named;
        names |= here;
        // A sound the weapon cannot do without is there even when nothing names it, a silent one.
        if (test || (!here && (!own || line.optional)))
            continue;

        const int type = line.noise | m_sound_kind;
        if (line.layered)
            m_layered_sounds.LoadSound(section.c_str(), line.key, line.alias, line.exclusive, type);
        else
            m_sounds.LoadSound(section.c_str(), line.key, line.alias, line.exclusive, type);
    }
    return names;
}

bool CWeaponMagazined::TakeSounds(const shared_str& section, const bool test)
{
    static constexpr SoundLine lines[] = {
        {"snd_draw", "sndShow", SOUND_TYPE_ITEM_TAKING},
        {"snd_holster", "sndHide", SOUND_TYPE_ITEM_HIDING},
        {.key = "snd_shoot", .alias = "sndShot", .noise = SOUND_TYPE_WEAPON_SHOOTING, .exclusive = false, .layered = true},
        {"snd_empty", "sndEmptyClick", SOUND_TYPE_WEAPON_EMPTY_CLICKING},
        {"snd_reload", "sndReload", SOUND_TYPE_WEAPON_RECHARGING},
        {.key = "snd_pump", .alias = "sndPump", .noise = SOUND_TYPE_WEAPON_RECHARGING, .optional = true, .exclusive = false},
        {.key = "snd_fire_mode", .alias = "sndFireMode", .noise = SOUND_TYPE_WEAPON_RECHARGING, .optional = true},
        {.key = "snd_reload_empty", .alias = "sndReloadEmpty", .noise = SOUND_TYPE_WEAPON_RECHARGING, .optional = true},
        {.key = "snd_reload_misfire", .alias = "sndReloadMisfire", .noise = SOUND_TYPE_WEAPON_RECHARGING, .optional = true},
        {.key = "snd_silncer_shot", .alias = "sndSilencerShot", .noise = SOUND_TYPE_WEAPON_SHOOTING, .optional = true,
            .exclusive = false, .layered = true},
    };
    return ReadSounds(lines, section, test);
}

void CWeaponMagazined::Load(LPCSTR section)
{
    inherited::Load(section);
    m_iCurFireMode = std::max(int(m_fit.fire_modes.size()) - 1, 0);
    TakeSounds(section, false);
    InitAddons();
}

void CWeaponMagazined::FireStart()
{
    if (HasConditionType(eWeaponConditionChamberCycle) && iAmmoElapsed)
    {
        bMisfire = true;
        SwitchState(eReload);
        return;
    }

    if (!IsMisfire())
    {
        if (IsValid())
        {
            if (!IsWorking() || AllowFireWhileWorking())
            {
                if (GetState() == eReload)
                    return;
                if (GetState() == eShowing)
                    return;
                if (GetState() == eHiding)
                    return;
                if (GetState() == eMisfire)
                    return;

                inherited::FireStart();

                if (iAmmoElapsed == 0)
                    OnMagazineEmpty();
                else
                {
                    R_ASSERT(H_Parent());
                    SwitchState(eFire);
                }
            }
        }
        else
        {
            if (eReload != GetState())
                OnMagazineEmpty();
        }
    }
    else // misfire
    {
        // Alundaio
        if (const auto object = smart_cast<CGameObject*>(H_Parent()))
        {
            object->callback(GameObject::eOnWeaponJammed)(object->lua_game_object(), this->lua_game_object());
        }

        if (smart_cast<CActor*>(this->H_Parent()) && (Level().CurrentViewEntity() == H_Parent()))
            CurrentGameUI()->AddCustomStatic("gun_jammed", true);

        OnEmptyClick();
    }
}

void CWeaponMagazined::FireEnd()
{
    inherited::FireEnd();
}

void CWeaponMagazined::Reload()
{
    inherited::Reload();
    TryReload();
}

bool CWeaponMagazined::TryReload()
{
    if (m_pInventory)
    {
        if (!ParentIsActor())
        {
            SetPending(true);
            SwitchState(eReload);
            return true;
        }

        if (ParentIsActor())
        {
            int AC = GetSuitableAmmoTotal();
            Actor()->callback(GameObject::eWeaponNoAmmoAvailable)(lua_game_object(), AC);
        }

        m_pCurrentAmmo = GetAmmoForReload(m_ammoTypes[m_ammoType]);

        if (IsMisfire() && iAmmoElapsed)
        {
            SetPending(true);
            SwitchState(eReload);
            return true;
        }

        if (m_pCurrentAmmo || unlimited_ammo())
        {
            SetPending(true);
            SwitchState(eReload);
            return true;
        }
        else
            for (u8 i = 0; i < u8(m_ammoTypes.size()); ++i)
            {
                m_pCurrentAmmo = GetAmmoForReload(m_ammoTypes[i]);
                if (m_pCurrentAmmo)
                {
                    m_set_next_ammoType_on_reload = i;
                    SetPending(true);
                    SwitchState(eReload);
                    return true;
                }
            }
    }

    if (GetState() != eIdle)
        SwitchState(eIdle);

    return false;
}

bool CWeaponMagazined::IsAmmoAvailable()
{
    if (GetAmmoForReload(m_ammoTypes[m_ammoType]))
        return true;
    else
        for (u32 i = 0; i < m_ammoTypes.size(); ++i)
            if (GetAmmoForReload(m_ammoTypes[i]))
                return true;
    return false;
}

void CWeaponMagazined::OnMagazineEmpty()
{
    if (ParentIsActor())
    {
        int AC = GetSuitableAmmoTotal();
        Actor()->callback(GameObject::eOnWeaponMagazineEmpty)(lua_game_object(), AC);
    }

    if (ParentIsActor() && HasDetachableMagazine() && !m_weapon_def->bolt_action && !m_weapon_def->always_load)
        SetConditionType(GetConditionType() | eWeaponConditionChamberCycle);

    if (GetState() == eIdle)
    {
        OnEmptyClick();
        return;
    }

    if (GetNextState() != eMagEmpty && GetNextState() != eReload)
    {
        SwitchState(eMagEmpty);
    }

    inherited::OnMagazineEmpty();
}

void CWeaponMagazined::UnloadMagazine(bool spawn_ammo)
{
    const bool detachable_magazine = HasDetachableMagazine();
    if (detachable_magazine)
        SetConditionType(GetConditionType() | eWeaponConditionMagazineRemoved);

    const size_t cartridges_to_keep =
        detachable_magazine && !HasConditionType(eWeaponConditionChamberCycle) &&
            !m_weapon_def->always_load ?
        1 :
        0;
    xr_map<LPCSTR, u16> l_ammo;

    while (m_magazine.size() > cartridges_to_keep)
    {
        CCartridge& l_cartridge = m_magazine.back();
        xr_map<LPCSTR, u16>::iterator l_it;
        for (l_it = l_ammo.begin(); l_ammo.end() != l_it; ++l_it)
        {
            if (!xr_strcmp(l_cartridge.m_ammoSect.c_str(), l_it->first))
            {
                ++(l_it->second);
                break;
            }
        }

        if (l_it == l_ammo.end())
            l_ammo[l_cartridge.m_ammoSect.c_str()] = 1;
        m_magazine.pop_back();
        --iAmmoElapsed;
    }
    WeightChanged();

    VERIFY((u32)iAmmoElapsed == m_magazine.size());

    if (ParentIsActor())
    {
        int AC = GetSuitableAmmoTotal();
        Actor()->callback(GameObject::eOnWeaponMagazineEmpty)(lua_game_object(), AC);
    }

    if (!spawn_ammo)
        return;

    xr_map<LPCSTR, u16>::iterator l_it;
    for (l_it = l_ammo.begin(); l_ammo.end() != l_it; ++l_it)
    {
        if (m_pInventory && !UsesAmmoBelt())
        {
            CWeaponAmmo* l_pA = smart_cast<CWeaponAmmo*>(m_pInventory->GetAny(l_it->first));
            if (l_pA)
            {
                u16 l_free = l_pA->m_boxSize - l_pA->m_boxCurr;
                l_pA->SetRounds(l_pA->m_boxCurr + (l_free < l_it->second ? l_free : l_it->second));
                l_it->second = l_it->second - (l_free < l_it->second ? l_free : l_it->second);
            }
        }
        if (l_it->second && !unlimited_ammo())
            SpawnAmmo(l_it->second, l_it->first);
    }
}

bool CWeaponMagazined::HaveAmmoInMagazine() const
{
    const size_t minimumAmmo =
        HasConditionType(eWeaponConditionChamberCycle) ||
            !HasDetachableMagazine() || m_weapon_def->always_load ?
        0 :
        1;
    return m_magazine.size() > minimumAmmo;
}

void CWeaponMagazined::ReloadMagazine()
{
    m_ammo_revision = 0;

    if (IsMisfire())
    {
        if (!m_weapon_def->bolt_action &&
            !HasConditionType(eWeaponConditionChamberCycle) && !m_magazine.empty())
        {
            m_magazine.pop_back();
            --iAmmoElapsed;
            WeightChanged();
            VERIFY((u32)iAmmoElapsed == m_magazine.size());
        }

        SetConditionType(GetConditionType() & ~u32(eWeaponConditionChamberCycle));
        bMisfire = false;
        return;
    }

    if (!m_ammo_type_locked)
    {
        m_pCurrentAmmo = nullptr;
    }

    if (!m_pInventory)
        return;

    if (m_set_next_ammoType_on_reload != undefined_ammo_type)
    {
        m_ammoType = m_set_next_ammoType_on_reload;
        m_set_next_ammoType_on_reload = undefined_ammo_type;
    }

    if (!unlimited_ammo())
    {
        if (m_ammoTypes.size() <= m_ammoType)
            return;

        LPCSTR tmp_sect_name = m_ammoTypes[m_ammoType].c_str();

        if (!tmp_sect_name)
            return;

        //попытаться найти в инвентаре патроны текущего типа
        m_pCurrentAmmo = GetAmmoForReload(tmp_sect_name);

        if (!m_pCurrentAmmo && !m_ammo_type_locked)
        {
            for (u8 i = 0; i < u8(m_ammoTypes.size()); ++i)
            {
                //проверить патроны всех подходящих типов
                m_pCurrentAmmo = GetAmmoForReload(m_ammoTypes[i]);
                if (m_pCurrentAmmo)
                {
                    m_ammoType = i;
                    break;
                }
            }
        }
    }

    //нет патронов для перезарядки
    if (!m_pCurrentAmmo && !unlimited_ammo())
        return;

    u32 condition_type = GetConditionType() & ~eWeaponConditionMagazineRemoved;
    if (!m_weapon_def->bolt_action || m_weapon_def->always_load)
        condition_type &= ~eWeaponConditionChamberCycle;
    SetConditionType(condition_type);

    //разрядить магазин, если загружаем патронами другого типа
    if (!m_ammo_type_locked && !m_magazine.empty() &&
        (!m_pCurrentAmmo || xr_strcmp(m_pCurrentAmmo->cNameSect(), m_magazine.back().m_ammoSect.c_str())))
        UnloadMagazine();

    VERIFY((u32)iAmmoElapsed == m_magazine.size());

    if (m_DefaultCartridge.m_LocalAmmoType != m_ammoType)
        m_DefaultCartridge.Load(m_ammoTypes[m_ammoType].c_str(), m_ammoType);
    CCartridge l_cartridge = m_DefaultCartridge;
    while (iAmmoElapsed < GetAmmoMagSize())
    {
        if (!unlimited_ammo())
        {
            if (!m_pCurrentAmmo->Get(l_cartridge))
                break;
        }
        ++iAmmoElapsed;
        l_cartridge.m_LocalAmmoType = m_ammoType;
        m_magazine.push_back(l_cartridge);
    }
    WeightChanged();

    VERIFY((u32)iAmmoElapsed == m_magazine.size());
    SetConditionType(GetConditionType() & ~eWeaponConditionMagazineRemoved);

    //выкинуть коробку патронов, если она пустая
    if (m_pCurrentAmmo && !m_pCurrentAmmo->m_boxCurr)
        m_pCurrentAmmo->SetDropManual(true);

    if (GetAmmoMagSize() > iAmmoElapsed)
    {
        m_ammo_type_locked = true;
        ReloadMagazine();
        m_ammo_type_locked = false;
    }

    VERIFY((u32)iAmmoElapsed == m_magazine.size());
}

void CWeaponMagazined::OnStateSwitch(u32 S, u32 oldState)
{
    inherited::OnStateSwitch(S, oldState);
    CInventoryOwner* owner = smart_cast<CInventoryOwner*>(this->H_Parent());
    switch (S)
    {
    case eIdle: switch2_Idle(); break;
    case eFire: switch2_Fire(); break;
    case eMisfire:
        if (smart_cast<CActor*>(this->H_Parent()) && (Level().CurrentViewEntity() == H_Parent()))
            CurrentGameUI()->AddCustomStatic("gun_jammed", true);
        break;
    case eMagEmpty: switch2_Empty(); break;
    case eReload:
        if (owner)
            m_sounds_enabled = owner->CanPlayShHdRldSounds();
        switch2_Reload();
        break;
    case eShowing:
        if (owner)
            m_sounds_enabled = owner->CanPlayShHdRldSounds();
        switch2_Showing();
        break;
    case eHiding:
        if (owner)
            m_sounds_enabled = owner->CanPlayShHdRldSounds();
        if (oldState != eHiding)
            switch2_Hiding();
        break;
    case eHidden: switch2_Hidden(); break;
    }
}

void CWeaponMagazined::UpdateCL()
{
    inherited::UpdateCL();
    float dt = Device.fTimeDelta;

    //когда происходит апдейт состояния оружия
    //ничего другого не делать
    if (GetNextState() == GetState())
    {
        switch (GetState())
        {
        case eShowing:
        case eHiding:
        case eReload:
        case eIdle:
            m_core.advance(dt, false);
            break;
        case eFire: { state_Fire(dt);
        }
        break;
        case eMisfire: state_Misfire(dt); break;
        case eMagEmpty: state_MagEmpty(dt); break;
        case eHidden: break;
        }
    }

    UpdateSounds();
}

void CWeaponMagazined::UpdateSounds()
{
    if (Device.dwFrame == dwUpdateSounds_Frame)
        return;

    dwUpdateSounds_Frame = Device.dwFrame;

    Fvector P = get_LastFP();
    m_sounds.SetPosition("sndShow", P);
    m_sounds.SetPosition("sndHide", P);
    m_sounds.SetPosition("sndReload", P);

    if (m_sounds.FindSoundItem("sndReloadEmpty", false))
        m_sounds.SetPosition("sndReloadEmpty", P);
    if (m_sounds.FindSoundItem("sndPump", false))
        m_sounds.SetPosition("sndPump", P);
    if (m_sounds.FindSoundItem("sndFireMode", false))
        m_sounds.SetPosition("sndFireMode", P);

}

float CWeaponMagazined::IntervalAfterShot()
{
    // The first two rounds of an AN-94 come at the rate of its two-round burst.
    const int mode = GetCurrentFireMode();
    float interval = m_stats.interval;
    if (mode == 2 || mode == 3 || (m_stats.cycle_down && m_iShotNum <= 1))
        interval = m_stats.burst_interval;
    else if (ParentIsActor())
        interval = m_stats.actor_interval;

    float delay_penalty = 0.f;
    if (m_condition_type & 0x4)
        delay_penalty += 0.3f;
    if (m_condition_type & 0x8)
        delay_penalty += 0.6f;
    if (mode == -1)
    {
        if (m_condition_type & 0x10)
            delay_penalty += 0.2f;
        if (m_condition_type & 0x20)
            delay_penalty += 0.4f;
    }
    return interval * (1.f + ::Random.randF(0.5f, 2.5f) * delay_penalty);
}

void CWeaponMagazined::state_Fire(float dt)
{
    const auto fires = [this] {
        return (IsWorking() || m_bFireSingleShot) && (m_iQueueSize < 0 || m_iShotNum < m_iQueueSize);
    };
    m_core.advance(dt, fires());

    if (iAmmoElapsed > 0)
    {
        VERIFY(m_stats.interval > 0.f);

        if (!H_Parent())
        {
            StopShooting();
            return;
        }
        // The single shot a fire state always owes is cancelled too.
        if (combat::IWeaponMount* mount = hands(); mount && !mount->may_fire())
        {
            m_bFireSingleShot = false;
            StopShooting();
        }

        VERIFY(!m_magazine.empty());

        bool jammed = false;
        m_core.fire(LineOfFire(), [&](const combat::Line& line) {
            if (m_magazine.empty() || !fires())
                return 0.f;
            if (m_iShotNum == 0)
                m_first_line = line;

            if (CheckForMisfire())
            {
                jammed = true;
                return 0.f;
            }

            m_bFireSingleShot = false;
            const float interval = IntervalAfterShot();

            ++m_iShotNum;
            TryAddConditionFailure();

            OnShot();
            FireTrace(m_iShotNum > m_stats.steady_rounds ? line : m_first_line);
            return interval;
        });
        if (jammed)
        {
            StopShooting();
            OnEmptyClick();
            return;
        }

        if (m_iShotNum == m_iQueueSize)
            m_bStopedAfterQueueFired = true;

        UpdateSounds();
    }

    if (m_core.due())
    {
        if (iAmmoElapsed == 0)
            OnMagazineEmpty();

        if (m_dwMotionCurrTm >= m_dwMotionEndTm)
            StopShooting();
    }
}

namespace
{
// The fouling interval is drawn once per cleaning cycle, with this much play either way: a
// threshold, not a lottery. The two biases are the additive terms of the stock d2 and d3
// divisors; with them the expected rounds to a deformation and to a breakage stay stock.
constexpr float kFaultFoulingJitter = 0.15f;
constexpr float kFaultDeformBias = 20.f;
constexpr float kFaultBreakBias = 5.f;
constexpr u32 kFaultCandidateLimit = 16;
}

extern int g_wpn_fault_dbg;

bool CWeaponMagazined::AddConditionFault(u32 conditionId)
{
    // The original's pairing, kept on purpose: condition_avail is tested by id, the fault mask
    // stores id - 1. Every stock mask was authored against it.
    if (!conditionId || !(m_weapon_def->faults.possible & (1u << conditionId)))
        return false;

    SetConditionType(m_condition_type | weapon_fault_bit(conditionId));
    return true;
}

bool CWeaponMagazined::FaultCandidate(u32 conditionId) const
{
    return (m_weapon_def->faults.possible & (1u << conditionId)) && !(m_condition_type & weapon_fault_bit(conditionId));
}

bool CWeaponMagazined::FoulingPossible() const
{
    // A weapon whose section allows no dirty fault does not foul: nothing to count toward.
    for (u32 id : kWeaponFoulingFaultIds)
    {
        if (m_weapon_def->faults.possible & (1u << id))
            return true;
    }
    return false;
}

float CWeaponMagazined::FoulingInterval() const
{
    const float base = m_weapon_def->faults.fouling * m_weapon_def->faults.quality / ScaledDeterioration();
    return _max(1.f, base * (m_foulingStage ? m_weapon_def->faults.repeated_fouling : 1.f));
}

u32 CWeaponMagazined::PickFoulingFault() const
{
    u32 candidates[kFaultCandidateLimit];
    u32 count = 0;
    for (u32 id : kWeaponFoulingFaultIds)
    {
        if (FaultCandidate(id))
            candidates[count++] = id;
    }
    return count ? candidates[::Random.randI(count)] : 0;
}

u32 CWeaponMagazined::PickDeformationFault() const
{
    u32 candidates[kFaultCandidateLimit];
    u32 count = 0;
    for (u32 id : kWeaponDeformFaultIds)
    {
        if (FaultCandidate(id))
            candidates[count++] = id;
    }
    // The selector and the mounts only on a weapon that has them - the same gates the loot roll
    // in items_condition.get_break applies.
    const bool mounts[] = {
        HasFireModes(),
        m_fit.scope == ALife::eAddonAttachable,
        m_fit.silencer.status == ALife::eAddonAttachable,
        m_fit.launcher.status == ALife::eAddonAttachable,
    };
    for (size_t i = 0; i < std::size(kWeaponMountFaultIds); ++i)
    {
        if (mounts[i] && FaultCandidate(kWeaponMountFaultIds[i]))
            candidates[count++] = kWeaponMountFaultIds[i];
    }
    return count ? candidates[::Random.randI(count)] : 0;
}

u32 CWeaponMagazined::PickBreakageFault(u32 breakableMask) const
{
    u32 candidates[kFaultCandidateLimit];
    u32 count = 0;
    for (const SWeaponFaultBreakage& breakage : kWeaponFaultBreakages)
    {
        if (breakableMask & weapon_fault_bit(breakage.deformedId))
            candidates[count++] = breakage.brokenId;
    }
    return count ? candidates[::Random.randI(count)] : 0;
}

// Faults come from use and neglect, not from a per-shot lottery. Three accumulators, one per
// stage, all scaled by the section's condition_coeff (higher = more reliable; stock sets 3) and by
// its per-shot wear, exactly as the three divisors of the original were - the expected values are
// the original's, only the distribution changed: the first-magazine fault is gone.
//   1. fouling    - rounds since the last cleaning, a threshold per cleaning cycle;
//   2. deformation - durability only, and only below the reliability ceiling;
//   3. breakage   - a deformed part that keeps being fired, into its own counterpart.
void CWeaponMagazined::TryAddConditionFailure()
{
    if (!ParentIsActor())
        return;

    const float condition = GetCondition();
    const float scaled = ScaledDeterioration();
    u32 faultId = 0;

    if (FoulingPossible())
    {
        if (m_foulingTarget <= 0.f)
        {
            m_foulingTarget =
                FoulingInterval() * ::Random.randF(1.f - kFaultFoulingJitter, 1.f + kFaultFoulingJitter);
        }
        if (m_fouling < u16(-1))
            ++m_fouling;
        if (float(m_fouling) >= m_foulingTarget)
        {
            const u32 id = PickFoulingFault();
            if (id && AddConditionFault(id))
            {
                faultId = id;
                if (m_foulingStage < u16(-1))
                    ++m_foulingStage;
                m_fouling = 0;
                m_foulingTarget = 0.f;
            }
            else
            {
                // Every dirty part is dirty already: the gun stays "heavy" until it is cleaned.
                m_fouling = u16(_min(float(u16(-1)), m_foulingTarget));
            }
        }
    }

    // Above the ceiling nothing bends. Below it the stock d2 rate, scaled by how far below the
    // ceiling the weapon is and by its fouling: a filthy gun wears up to twice as fast.
    const float ceiling = _max(m_stats.misfire.ceiling, 0.01f);
    const float gate = clampr((ceiling - condition) / ceiling, 0.f, 1.f);
    if (gate > 0.f)
    {
        const float d2 = _max(1.f,
            m_weapon_def->faults.deformation * m_weapon_def->faults.quality * _max(condition, 0.01f) / scaled + kFaultDeformBias);
        m_wearProgress += gate * (1.f + GetFoulingRatio()) / d2;
        if (m_wearProgress >= 1.f)
        {
            const u32 id = PickDeformationFault();
            if (id && AddConditionFault(id))
                faultId = id;
            m_wearProgress = 0.f;
        }
    }

    // n deformed parts advance the count n per shot - the stock per-part rate - and the break
    // lands on one of them, never on a healthy part.
    const u32 breakable = weapon_breakable_deformations(m_condition_type, m_weapon_def->faults.possible);
    if (breakable)
    {
        m_stress = u16(_min(u32(u16(-1)), u32(m_stress) + u32(std::popcount(breakable))));
        const float t3 = _max(1.f,
            m_weapon_def->faults.breakage * m_weapon_def->faults.quality * _max(condition, 0.01f) / scaled + kFaultBreakBias);
        if (float(m_stress) >= t3)
        {
            const u32 id = PickBreakageFault(breakable);
            if (id && AddConditionFault(id))
                faultId = id;
            m_stress = 0;
        }
    }
    else
        m_stress = 0;

    if (g_wpn_fault_dbg)
    {
        Msg("~ [wfault] %s cond=%.3f scaled=%.4f foul=%u/%.0f stage=%u wear=%.4f stress=%u breakable=%08x mask=%08x fault=%u",
            cNameSect_str(), condition, scaled, m_fouling, m_foulingTarget, m_foulingStage, m_wearProgress, m_stress,
            breakable, m_condition_type, faultId);
    }
}

void CWeaponMagazined::state_Misfire(float dt)
{
    SwitchState(eIdle);

    bMisfire = true;

    UpdateSounds();
}

void CWeaponMagazined::state_MagEmpty(float dt) {}
void CWeaponMagazined::SetDefaults() { CWeapon::SetDefaults(); }
void CWeaponMagazined::OnShot()
{
    // Sound
    //Alundaio: LAYERED_SND_SHOOT
    m_layered_sounds.PlaySound(m_sSndShotCurrent.c_str(), get_LastFP(), H_Root(), !!GetHUDmode(), false, (u8)-1);
    //-Alundaio

    if (m_sounds.FindSoundItem("sndPump", false))
        PlaySound("sndPump", get_LastFP());

    // Camera
    AddShotEffector();

    // Animation
    PlayAnimShoot();

    // Shell Drop: a case of the calibre where the data has one, else the sprite
    Fvector vel;
    PHGetLinearVell(vel);
    da_shells::Ejection casing;
    casing.shooter = smart_cast<CGameObject*>(H_Parent());
    casing.weapon = cNameSect();
    casing.particles = m_weapon_def->shell_particles;
    casing.ammo = m_ammoTypes.size() > m_ammoType ? m_ammoTypes[m_ammoType] : shared_str();
    casing.position = get_LastSP();
    casing.forward = get_LastFD();
    // A held weapon has no physics of its own: the case leaves with the speed of whoever carries it.
    casing.carrier_velocity = vel;
    if (CEntityAlive* owner = smart_cast<CEntityAlive*>(H_Parent()))
        owner->PHGetLinearVell(casing.carrier_velocity);
    casing.hud = IsHudModeNow();
    if (!m_weapon_def->shell_particles.size() || !da_shells::eject(casing))
        OnShellDrop(get_LastSP(), vel);

    // Огонь из ствола
    StartFlameParticles();

    //дым из ствола
    ForceUpdateFireParticles();
    StartSmokeParticles(get_LastFP(), vel);

    if (m_weapon_def->bolt_action)
    {
        if (ParentIsActor())
            SetConditionType(GetConditionType() | eWeaponConditionChamberCycle);
        else if (m_sounds.FindSoundItem("sndReloadMisfire", false))
            PlaySound("sndReloadMisfire", get_LastFP());
    }

    da_ai_sense_on_shot(*this);
}

void CWeaponMagazined::OnEmptyClick() { PlaySound("sndEmptyClick", get_LastFP()); }
void CWeaponMagazined::OnAnimationEnd(u32 state)
{
    switch (state)
    {
    case eFire:
        SwitchState(eIdle);
        break;
    case eReload:
        ReloadMagazine();
        SwitchState(eIdle);
        break; // End of reload animation
    case eHiding:
        SwitchState(eHidden);
        break; // End of Hide
    case eShowing:
        SwitchState(eIdle);
        break; // End of Show
    case eIdle:
        switch2_Idle();
        break; // Keep showing idle
    }
    inherited::OnAnimationEnd(state);
}

void CWeaponMagazined::switch2_Idle()
{
    m_iShotNum = 0;

    SetPending(false);
    PlayAnimIdle();
}

#ifdef DEBUG
#include "ai/stalker/ai_stalker.h"
#include "object_handler_planner.h"
#endif
void CWeaponMagazined::switch2_Fire()
{
    // Dropping the request while the weapon is still in eFire made the single-shot rate depend
    // on the shot animation instead of rpm, so a slow animation throttled firing well below the
    // configured interval. The shot interval alone paces firing, as in the original game.
    CInventoryOwner* io = smart_cast<CInventoryOwner*>(H_Parent());
    if (!io)
        return;

    CInventoryItem* ii = smart_cast<CInventoryItem*>(this);
    if (ii != io->inventory().ActiveItem())
    {
        Msg("~ WARNING: Not an active item, item %s, owner %s, active item %s",
            cName().c_str(), H_Parent()->cName().c_str(),
            io->inventory().ActiveItem() ? io->inventory().ActiveItem()->object().cName().c_str() : "no_active_item");
        return;
    }

#ifdef DEBUG
    if (ii != io->inventory().ActiveItem())
        Msg("! not an active item, item %s, owner %s, active item %s", cName().c_str(), H_Parent()->cName().c_str(),
            io->inventory().ActiveItem() ? io->inventory().ActiveItem()->object().cName().c_str() : "no_active_item");

    if (!(io && (ii == io->inventory().ActiveItem())))
    {
        if (const auto stalker = smart_cast<CAI_Stalker*>(H_Parent()))
        {
            stalker->planner().show();
            stalker->planner().show_current_world_state();
            stalker->planner().show_target_world_state();
        }
    }
#endif // DEBUG

    m_bStopedAfterQueueFired = false;
    m_bFireSingleShot = true;
    m_iShotNum = 0;

}

void CWeaponMagazined::switch2_Empty()
{
}
void CWeaponMagazined::PlayReloadSound()
{
    if (m_sounds_enabled)
    {
        if (bMisfire)
        {
            //TODO: make sure correct sound is loaded in CWeaponMagazined::Load(LPCSTR section)
            if (m_sounds.FindSoundItem("sndReloadMisfire", false))
                PlaySound("sndReloadMisfire", get_LastFP());
            else if (m_sounds.FindSoundItem("sndReloadEmpty", false))
                PlaySound("sndReloadEmpty", get_LastFP());
            else
                PlaySound("sndReload", get_LastFP());
        }
        else
        {
            if (iAmmoElapsed == 0 || HasConditionType(eWeaponConditionChamberCycle))
            {
                if (m_sounds.FindSoundItem("sndReloadEmpty", false))
                    PlaySound("sndReloadEmpty", get_LastFP());
                else
                    PlaySound("sndReload", get_LastFP());
            }
            else
                PlaySound("sndReload", get_LastFP());
        }
    }
}

void CWeaponMagazined::switch2_Reload()
{
    CWeapon::FireEnd();
    OnZoomOut();

    PlayReloadSound();
    da_ai_sense_on_reload(*this);
    PlayAnimReload();
    SetPending(true);
}
void CWeaponMagazined::switch2_Hiding()
{
    OnZoomOut();
    CWeapon::FireEnd();

    if (m_sounds_enabled)
        PlaySound("sndHide", get_LastFP());

    PlayAnimHide();
    SetPending(true);
}

void CWeaponMagazined::switch2_Hidden()
{
    CWeapon::FireEnd();

    StopCurrentAnimWithoutCallback();

    signal_HideComplete();
    RemoveShotEffector();
}
void CWeaponMagazined::switch2_Showing()
{
    if (m_sounds_enabled)
        PlaySound("sndShow", get_LastFP());

    SetPending(true);
    PlayAnimShow();
}

bool CWeaponMagazined::Action(u16 cmd, u32 flags)
{
    if (inherited::Action(cmd, flags))
        return true;

    //если оружие чем-то занято, то ничего не делать
    if (IsPending())
        return false;

    switch (cmd)
    {
    case kWPN_RELOAD:
    {
        if (flags & CMD_START)
            if (iAmmoElapsed < GetAmmoMagSize() || IsMisfire() ||
                HasConditionType(eWeaponConditionChamberCycle) ||
                HasConditionType(eWeaponConditionMagazineRemoved))
                Reload();
    }
        return true;
    case kWPN_FIREMODE_PREV:
    {
        if (flags & CMD_START)
        {
            OnPrevFireMode();
            return true;
        };
    }
    break;
    case kWPN_FIREMODE_NEXT:
    {
        if (flags & CMD_START)
        {
            OnNextFireMode();
            return true;
        };
    }
    break;
    }
    return false;
}

bool CWeaponMagazined::CanAttach(PIItem pIItem)
{
    const shared_str& section = pIItem->object().cNameSect();
    if (smart_cast<CScope*>(pIItem) && ScopeAttachable() &&
        (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope) == 0 &&
        !HasConditionType(eWeaponConditionScopeMount))
        return ScopePlace(section) < m_fit.scopes.size();
    if (smart_cast<CSilencer*>(pIItem) && SilencerAttachable() &&
        (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonSilencer) == 0 &&
        !HasConditionType(eWeaponConditionSilencerMount) && m_fit.silencer.name == section)
        return true;
    if (smart_cast<CGrenadeLauncher*>(pIItem) && GrenadeLauncherAttachable() &&
        (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) == 0 &&
        !HasConditionType(eWeaponConditionGrenadeLauncherMount) && m_fit.launcher.name == section)
        return true;
    return inherited::CanAttach(pIItem);
}

bool CWeaponMagazined::CanDetach(const char* item_section_name)
{
    if (m_fit.scope == ALife::eAddonAttachable &&
        0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope) &&
        !HasConditionType(eWeaponConditionScopeMount) && ScopePlace(item_section_name) < m_fit.scopes.size())
        return true;
    if (m_fit.silencer.status == ALife::eAddonAttachable &&
        0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonSilencer) &&
        !HasConditionType(eWeaponConditionSilencerMount) && m_fit.silencer.name == item_section_name)
        return true;
    if (m_fit.launcher.status == ALife::eAddonAttachable &&
        0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) &&
        !HasConditionType(eWeaponConditionGrenadeLauncherMount) && m_fit.launcher.name == item_section_name)
        return true;
    return inherited::CanDetach(item_section_name);
}

bool CWeaponMagazined::Attach(PIItem pIItem, bool b_send_event)
{
    const shared_str& section = pIItem->object().cNameSect();
    u8 addon = 0;
    if (smart_cast<CScope*>(pIItem) && ScopeAttachable() && !HasConditionType(eWeaponConditionScopeMount) &&
        (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope) == 0)
    {
        if (const size_t place = ScopePlace(section); place < m_fit.scopes.size())
            m_cur_scope = u8(place);
        addon = CSE_ALifeItemWeapon::eWeaponAddonScope;
    }
    else if (smart_cast<CSilencer*>(pIItem) && SilencerAttachable() &&
        !HasConditionType(eWeaponConditionSilencerMount) &&
        (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonSilencer) == 0 && m_fit.silencer.name == section)
        addon = CSE_ALifeItemWeapon::eWeaponAddonSilencer;
    else if (smart_cast<CGrenadeLauncher*>(pIItem) && GrenadeLauncherAttachable() &&
        !HasConditionType(eWeaponConditionGrenadeLauncherMount) &&
        (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) == 0 &&
        m_fit.launcher.name == section)
        addon = CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher;

    if (!addon)
        return inherited::Attach(pIItem, b_send_event);

    m_flagsAddOnState |= addon;
    if (b_send_event)
        pIItem->object().DestroyObject();
    UpdateAddonsVisibility();
    InitAddons();
    return true;
}

bool CWeaponMagazined::Detach(const char* item_section_name, bool b_spawn_item)
{
    const bool our_scope = ScopePlace(item_section_name) < m_fit.scopes.size();
    const bool our_silencer = m_fit.silencer.name == item_section_name;
    const bool our_launcher = m_fit.launcher.name == item_section_name;

    u8 addon = 0;
    if (our_scope && m_fit.scope == ALife::eAddonAttachable && !HasConditionType(eWeaponConditionScopeMount))
    {
        m_cur_scope = 0;
        addon = CSE_ALifeItemWeapon::eWeaponAddonScope;
    }
    else if (our_silencer && m_fit.silencer.status == ALife::eAddonAttachable &&
        !HasConditionType(eWeaponConditionSilencerMount))
        addon = CSE_ALifeItemWeapon::eWeaponAddonSilencer;
    else if (our_launcher && m_fit.launcher.status == ALife::eAddonAttachable &&
        !HasConditionType(eWeaponConditionGrenadeLauncherMount))
        addon = CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher;

    if (addon)
    {
        if ((m_flagsAddOnState & addon) == 0)
        {
            Msg("ERROR: [%s]: addon [%s] already detached.", cNameSect().c_str(), item_section_name);
            return true;
        }
        m_flagsAddOnState &= ~addon;
        UpdateAddonsVisibility();
        InitAddons();
        return CInventoryItemObject::Detach(item_section_name, b_spawn_item);
    }

    // The base Detach spawns whatever section it is given and clears nothing: an addon of this weapon that may not come
    // off now, for a broken mount or a wrong status, would come off as a free copy and stay on.
    if (our_scope || our_silencer || our_launcher)
    {
        Msg("! [%s]: refused to detach [%s] - the addon branch did not accept it (broken mount?)",
            cNameSect().c_str(), item_section_name);
        return false;
    }
    return inherited::Detach(item_section_name, b_spawn_item);
}

void CWeaponMagazined::InitAddons()
{
    const bool silenced = IsSilencerAttached();
    m_silencing = silenced && m_fit.silencer.status == ALife::eAddonAttachable ?
        def_of<SilencerDef>(m_fit.silencer.name) :
        SilencerDef{};

    if (silenced && m_layered_sounds.FindSoundItem("sndSilencerShot", false))
    {
        m_muzzle = {m_weapon_def->silenced_flash, m_fit.silenced_flame, m_fit.silenced_smoke};
        m_sSndShotCurrent = "sndSilencerShot";
    }
    else
    {
        m_muzzle = m_weapon_def->muzzle;
        m_sSndShotCurrent = "sndShot";
    }

    inherited::InitAddons();
}

void CWeaponMagazined::PlayAnimShow()
{
    VERIFY(GetState() == eShowing);
    PlayHUDMotion("anm_show", "anim_draw", false, this, GetState());
}

void CWeaponMagazined::PlayAnimHide()
{
    VERIFY(GetState() == eHiding);
    PlayHUDMotion("anm_hide", "anim_holster", true, this, GetState());
}

void CWeaponMagazined::PlayAnimReload()
{
    const auto state = GetState();
    VERIFY(state == eReload);
    if (bMisfire)
    {
        if (cpcstr anim_name = WhichHUDAnimationExist("anm_reload_misfire", "anim_reload_misfire"))
            PlayHUDMotion(anim_name, true, this, state);
        else if (cpcstr anim_name = WhichHUDAnimationExist("anm_reload_empty", "anim_reload_empty"))
            PlayHUDMotion(anim_name, true, this, state);
        else
            PlayHUDMotion("anm_reload", "anim_reload", true, this, state);
    }
    else
    {
        if (cpcstr anim_name =
                iAmmoElapsed == 0 || HasConditionType(eWeaponConditionChamberCycle) ?
            WhichHUDAnimationExist("anm_reload_empty", "anim_reload_empty") :
            nullptr)
            PlayHUDMotion(anim_name, true, this, state);
        else
            PlayHUDMotion("anm_reload", "anim_reload", true, this, state);
    }
}

void CWeaponMagazined::PlayAnimAim() { PlayHUDMotion("anm_idle_aim", "anim_idle_aim", true, nullptr, GetState()); }
void CWeaponMagazined::PlayAnimIdle()
{
    if (GetState() != eIdle)
        return;
    if (IsZoomed())
    {
        PlayAnimAim();
    }
    else
        inherited::PlayAnimIdle();
}

void CWeaponMagazined::PlayAnimShoot()
{
    VERIFY(GetState() == eFire);
    PlayHUDMotion("anm_shots", "anim_shoot", true, this, GetState());
}

void CWeaponMagazined::OnZoomIn()
{
    inherited::OnZoomIn();

    if (GetState() == eIdle)
        PlayAnimIdle();

    // Alundaio
    if (const auto object = smart_cast<CGameObject*>(H_Parent()))
    {
        object->callback(GameObject::eOnWeaponZoomIn)(object->lua_game_object(), this->lua_game_object());
    }

    if (CActor* pActor = smart_cast<CActor*>(H_Parent()))
    {
        if (pActor->Cameras().GetCamEffector(eCEActorMoving))
            pActor->Cameras().RemoveCamEffector(eCEActorMoving);

        CEffectorZoomInertion* S = smart_cast<CEffectorZoomInertion*>(pActor->Cameras().GetCamEffector(eCEZoom));
        if (!S)
        {
            S = (CEffectorZoomInertion*)pActor->Cameras().AddCamEffector(xr_new<CEffectorZoomInertion>());
            S->Init(this);
        };
        S->SetRndSeed(pActor->GetZoomRndSeed());
        R_ASSERT(S);
    }
}
void CWeaponMagazined::OnZoomOut()
{
    if (!IsZoomed())
        return;

    inherited::OnZoomOut();

    if (GetState() == eIdle)
        PlayAnimIdle();

    //Alundaio
    if (const auto object = smart_cast<CGameObject*>(H_Parent()))
    {
        object->callback(GameObject::eOnWeaponZoomOut)(object->lua_game_object(), this->lua_game_object());
    }

    if (CActor* pActor = smart_cast<CActor*>(H_Parent()))
        pActor->Cameras().RemoveCamEffector(eCEZoom);
}

//переключение режимов стрельбы одиночными и очередями
bool CWeaponMagazined::SwitchMode()
{
    if (eIdle != GetState() || IsPending())
        return false;

    if (SingleShotMode())
        m_iQueueSize = WEAPON_ININITE_QUEUE;
    else
        m_iQueueSize = 1;

    PlaySound("sndEmptyClick", get_LastFP());

    return true;
}

void CWeaponMagazined::OnNextFireMode()
{
    if (!HasFireModes())
        return;
    if (GetState() != eIdle)
        return;
    if (HasConditionType(eWeaponConditionFireMode))
        return;
    m_iCurFireMode = (m_iCurFireMode + 1 + m_fit.fire_modes.size()) % m_fit.fire_modes.size();
    SetQueueSize(GetCurrentFireMode());
    OnFireModeChanged();
};

void CWeaponMagazined::OnPrevFireMode()
{
    if (!HasFireModes())
        return;
    if (GetState() != eIdle)
        return;
    if (HasConditionType(eWeaponConditionFireMode))
        return;
    m_iCurFireMode = (m_iCurFireMode - 1 + m_fit.fire_modes.size()) % m_fit.fire_modes.size();
    SetQueueSize(GetCurrentFireMode());
    OnFireModeChanged();
};

void CWeaponMagazined::OnFireModeChanged()
{
    if (m_sounds.FindSoundItem("sndFireMode", false))
        PlaySound("sndFireMode", get_LastFP());

    // The selector fault (id 28) used to be rolled here on every switch, 44 % per switch at half
    // condition. It now comes from the deformation stage of TryAddConditionFailure like every
    // other durability fault, on the same gate.
}

void CWeaponMagazined::OnH_A_Chield()
{
    if (HasFireModes())
    {
        CActor* actor = smart_cast<CActor*>(H_Parent());
        if (!actor)
            SetQueueSize(-1);
        else
            SetQueueSize(GetCurrentFireMode());
    }
    else if (!m_fit.fire_modes.empty())
        SetQueueSize(GetCurrentFireMode());
    inherited::OnH_A_Chield();
}

void CWeaponMagazined::SetQueueSize(int size) { m_iQueueSize = size; };
float CWeaponMagazined::GetWeaponDeterioration()
{
    // Floored for the same reason as the base class: stacked reliability upgrades can sum
    // the configured wear below zero.
    return _max(0.f, m_iShotNum == 1 ? m_stats.wear : m_stats.burst_wear);
};

void CWeaponMagazined::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    save_data(m_iQueueSize, output_packet);
    save_data(m_iShotNum, output_packet);
    save_data(m_iCurFireMode, output_packet);
}

void CWeaponMagazined::load(IReader& input_packet)
{
    inherited::load(input_packet);
    load_data(m_iQueueSize, input_packet);
    SetQueueSize(m_iQueueSize);
    load_data(m_iShotNum, input_packet);
    load_data(m_iCurFireMode, input_packet);
    clamp(m_iCurFireMode, 0, std::max(int(m_fit.fire_modes.size()) - 1, 0));
}

void CWeaponMagazined::net_Export(NET_Packet& P)
{
    inherited::net_Export(P);

    P.w_u8(u8(m_iCurFireMode & 0x00ff));
}

bool CWeaponMagazined::GetBriefInfo(II_BriefInfo& info)
{
    // An item on its way out of the inventory (released, or taken by a script) has none any more.
    if (!m_pInventory)
        return false;
    string32 int_str;

    const int ae = GetAmmoElapsed();
    xr_sprintf(int_str, "%d", ae);
    info.cur_ammo = int_str;

    if (HasFireModes())
    {
        if (m_iQueueSize == WEAPON_ININITE_QUEUE)
        {
            info.fire_mode = "A";
        }
        else
        {
            xr_sprintf(int_str, "%d", m_iQueueSize);
            info.fire_mode = int_str;
        }
    }
    else
        info.fire_mode = "";

    if (HasConditionType(eWeaponConditionChamberCycle) || bMisfire)
        info.fire_mode = "X";

    if (m_pInventory->Revision() == m_ammo_revision)
    {
        return false;
    }
    GetSuitableAmmoTotal(); // update m_ammo_revision

    info.grenade = "";

    const u32 at_size = m_ammoTypes.size();
    if (unlimited_ammo() || at_size == 0)
    {
        info.fmj_ammo._set("--");
        info.ap_ammo._set("--");
        info.third_ammo._set("--"); //Alundaio
        info.total_ammo = "--";
    }
    else
    {
        // GetSuitableAmmoTotal(); //mp = all type
        //Alundaio: Added third ammo type and cleanup
        info.fmj_ammo._set("");
        info.ap_ammo._set("");
        info.third_ammo._set("");

        int total = 0;
        if (at_size >= 1)
        {
            const int fmj = GetAmmoCount(0);
            xr_sprintf(int_str, "%d", fmj);
            info.fmj_ammo._set(int_str);
            total += fmj;
        }
        if (at_size >= 2)
        {
            const int ap = GetAmmoCount(1);
            xr_sprintf(int_str, "%d", ap);
            info.ap_ammo._set(int_str);
            total += ap;
        }
        if (at_size >= 3)
        {
            const int third = GetAmmoCount(2);
            xr_sprintf(int_str, "%d", third);
            info.third_ammo._set(int_str);
            total += third;
        }

        xr_sprintf(int_str, "%d", total);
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
    return true;
}

bool CWeaponMagazined::install_upgrade_impl(LPCSTR section, bool test)
{
    const bool changes = inherited::install_upgrade_impl(section, test);
    const bool sounds = TakeSounds(section, test);
    // A sound of a silenced shot decides what the muzzle looks like.
    if (sounds && !test)
        InitAddons();
    return changes || sounds;
}

void CWeaponMagazined::PutOn(const WeaponUpgradeDef& upgrade)
{
    inherited::PutOn(upgrade);
    if (!upgrade.fire_modes().empty())
        m_iCurFireMode = int(m_fit.fire_modes.size()) - 1;
}

//текущая дисперсия (в радианах) оружия с учетом используемого патрона и недисперсионных пуль
float CWeaponMagazined::GetFireDispersion(float cartridge_k, bool for_crosshair)
{
    float fire_disp = GetBaseDispersion(cartridge_k);
    if (for_crosshair || !m_stats.steady_rounds || !m_iShotNum || m_iShotNum > m_stats.steady_rounds)
    {
        fire_disp = inherited::GetFireDispersion(cartridge_k);
    }
    return fire_disp;
}
