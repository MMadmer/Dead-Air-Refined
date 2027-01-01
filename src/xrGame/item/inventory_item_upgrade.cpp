////////////////////////////////////////////////////////////////////////////
//	Module 		: inventory_item_upgrade.cpp
//	Created 	: 27.11.2007
//  Modified 	: 27.11.2007
//	Author		: Sokolov Evgeniy
//	Description : Inventory item upgrades class impl
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "item/inventory_item.h"
#include "item/inventory_item_impl.h"

#include "xrAICore/Navigation/ai_object_location.h"
#include "Common/object_broker.h"

#include "base/ai_space.h"
#include "item/upgrade_rules.h"
#include "object/Level.h"
#include "item/WeaponMagazinedWGrenade.h"
#include "base/game_event.h"
#include "base/hit_immunity.h"
#include "base/upgrade_graph.h"
#include "item/Weapon.h"
#include "item/WeaponMagazined.h"
#include "base/inventory_space.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "xrCore/Tuning.h"

namespace
{
// Upgrades that make the turns of the view slower, where their sums are evened out.
struct TurnUpgrades
{
    Fvector2 strong, middle, weak; // what one takes, and what it is divided by
    float least;

    void Read(const Tuning::Section& in)
    {
        in(strong, "strong");
        in(middle, "middle");
        in(weak, "weak");
        in(least, "least", 0.f, 1.f);
    }
};
const Tuning::Table<TurnUpgrades> g_turn_upgrades{"engine_turn_upgrades"};
} // namespace

extern int g_normalize_mouse_sens;
extern int g_normalize_upgrade_mouse_sens;

bool CInventoryItem::has_upgrade_group(const shared_str& upgrade_group_id) const
{
    const UpgradeGraph& graph = *upgrade_graph();
    return std::ranges::any_of(m_upgrades, [&](const shared_str& id)
    {
        const UpgradeGraph::Upgrade* upgrade = graph.find(id);
        return upgrade && graph.group(upgrade->group).id == upgrade_group_id;
    });
}

bool CInventoryItem::has_upgrade_group_by_upgrade_id(const shared_str& upgrade_id) const
{
    const UpgradeGraph::Upgrade* upgrade = upgrade_graph()->find(upgrade_id);
    return upgrade && upgrade_graph()->has_group(m_upgrades, upgrade->group);
}

bool CInventoryItem::has_upgrade(const shared_str& upgrade_id) const
{
    return m_section_id == upgrade_id || std::ranges::find(m_upgrades, upgrade_id) != m_upgrades.end();
}

void CInventoryItem::add_upgrade(const shared_str& upgrade_id, bool loading)
{
    if (!has_upgrade(upgrade_id))
    {
        m_upgrades.push_back(upgrade_id);

        if (!loading)
        {
            Level().Post({ GE_INSTALL_UPGRADE, object_id(), GameEvent::Name{ upgrade_id } });
        }
    }
}

bool CInventoryItem::get_upgrades_str(string2048& res) const
{
    res[0] = 0;
    for (const shared_str& id : m_upgrades)
    {
        const UpgradeGraph::Upgrade* upgrade = upgrade_graph()->find(id);
        if (!upgrade)
            continue;
        if (res[0])
            xr_strcat(res, ", ");
        xr_strcat(res, upgrade->section.c_str());
    }
    return res[0] != 0;
}

bool CInventoryItem::equal_upgrades(Upgrades_type const& other_upgrades) const
{
    if (m_upgrades.size() != other_upgrades.size())
    {
        return false;
    }

    auto ib = m_upgrades.cbegin();
    auto ie = m_upgrades.cend();
    for (; ib != ie; ++ib)
    {
        shared_str const& name1 = (*ib);
        bool upg_equal = false;
        auto ib2 = other_upgrades.cbegin();
        auto ie2 = other_upgrades.cend();
        for (; ib2 != ie2; ++ib2)
        {
            if (name1.equal((*ib2)))
            {
                upg_equal = true;
                break; // from for2, in for1
            }
        }
        if (!upg_equal)
        {
            return false;
        }
    }
    return true;
}

void CInventoryItem::net_Spawn_install_upgrades(CSE_Abstract* DC) // net_Spawn
{
    if (!ai().get_alife())
    {
        return;
    }

    CSE_ALifeInventoryItem* pSE_InventoryItem = smart_cast<CSE_ALifeInventoryItem*>(DC);
    if (!pSE_InventoryItem)
    {
        return;
    }

    const Upgrades_type saved_upgrades = pSE_InventoryItem->m_upgrades;
    m_upgrades.clear();
    upgrades::restore(*this, saved_upgrades);
}

bool CInventoryItem::install_upgrade(LPCSTR section)
{
    const bool installed = install_upgrade_impl(section, false);
    WeightChanged();
    return installed;
}

bool CInventoryItem::verify_upgrade(LPCSTR section) { return install_upgrade_impl(section, true); }

bool CInventoryItem::install_upgrade_impl(LPCSTR section, bool test)
{
    bool result = process_if_exists(section, "cost", &CInifile::r_u32, m_cost, test);
    result |= process_if_exists(section, "inv_weight", &CInifile::r_float, m_weight, test);

    bool result2 = false;
    if (BaseSlot() != NO_ACTIVE_SLOT)
    {
        bool value = m_flags.test(FRuckDefault);
        result2 = process_if_exists_set(section, "default_to_ruck", &CInifile::r_bool, value, test);
        if (result2 && !test)
        {
            m_flags.set(FRuckDefault, value);
        }
        result |= result2;

        value = m_flags.test(FAllowSprint);
        result2 = process_if_exists_set(section, "sprint_allowed", &CInifile::r_bool, value, test);
        if (result2 && !test)
        {
            m_flags.set(FAllowSprint, value);
        }
        result |= result2;

        if (!g_normalize_upgrade_mouse_sens)
        {
            result |= process_if_exists(section, "control_inertion_factor", &CInifile::r_float, m_fControlInertionFactor, test);
        }

        const bool needsNormalizedUpgradeSens = g_normalize_mouse_sens && !g_normalize_upgrade_mouse_sens;
        if (needsNormalizedUpgradeSens)
        {
            if (m_fControlInertionFactor < 0.f)
            {
                float upgr_factor = pSettings->read_if_exists<float>(section, "control_inertion_factor", 1.0f);
                const float takes = _abs(upgr_factor);
                if (takes > g_turn_upgrades->strong.x)
                    upgr_factor /= g_turn_upgrades->strong.y;
                else if (takes >= g_turn_upgrades->middle.x)
                    upgr_factor /= g_turn_upgrades->middle.y;
                else if (takes >= g_turn_upgrades->weak.x)
                    upgr_factor /= g_turn_upgrades->weak.y;

                m_fControlInertionFactor = 1.f + upgr_factor;
                clamp(m_fControlInertionFactor, g_turn_upgrades->least, 1.f);
            }
        }
    }

    pcstr str = nullptr;
    result2 = process_if_exists_set(section, "immunities_sect", &CInifile::r_string, str, test);
    if (result2 && !test)
        CHitImmunity::LoadImmunities(str, pSettings);
    result |= result2;

    result2 = process_if_exists_set(section, "immunities_sect_add", &CInifile::r_string, str, test);
    if (result2 && !test)
        CHitImmunity::AddImmunities(str, pSettings);
    result |= result2;

    return result;
}

void CInventoryItem::pre_install_upgrade(LPCSTR section)
{
    CWeaponMagazined* wm = smart_cast<CWeaponMagazined*>(this);
    if (wm)
    {
        const bool changesAmmoClass = section && pSettings->line_exist(section, "ammo_class");
        const bool shrinksMagazine = section && pSettings->line_exist(section, "ammo_mag_size") &&
            pSettings->r_s32(section, "ammo_mag_size") < 0;
        if (!section || changesAmmoClass || shrinksMagazine)
            wm->UnloadMagazine();

        CWeaponMagazinedWGrenade* wg = smart_cast<CWeaponMagazinedWGrenade*>(this);
        if (wg)
        {
            if (wg->IsGrenadeLauncherAttached())
            {
                wg->PerformSwitchGL();
                wg->UnloadMagazine();
                wg->PerformSwitchGL(); // restore state
            }
        }
    }

    CWeapon* weapon = smart_cast<CWeapon*>(this);
    if (weapon)
    {
        if (weapon->ScopeAttachable() && weapon->IsScopeAttached())
        {
            weapon->Detach(weapon->GetScopeName().c_str(), true);
        }
        if (weapon->SilencerAttachable() && weapon->IsSilencerAttached())
        {
            weapon->Detach(weapon->GetSilencerName().c_str(), true);
        }
        if (weapon->GrenadeLauncherAttachable() && weapon->IsGrenadeLauncherAttached())
        {
            weapon->Detach(weapon->GetGrenadeLauncherName().c_str(), true);
        }
    }
}
