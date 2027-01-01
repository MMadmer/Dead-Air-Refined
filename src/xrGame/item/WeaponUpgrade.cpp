#include "StdAfx.h"
#include "item/Weapon.h"

#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "level/Actor_Flags.h"
#include "base/Cartridge.h"
#include "base/combat/WeaponStats.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/inventory_item_object.h"
#include "base/section_defs.h"
#include "object/ShootingObject.h"
#include "base/weapon_def.h"
#include "xrEngine/IGame_Level.h"
#include "base/alife_space.h"
#include "xrUICore/XML/xrUIXmlParser.h"

static class CUIWpnScopeXmlManager : public pureUIReset
{
    CUIXml m_xml;
    bool m_loaded{};

    void Load()
    {
        m_loaded = m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "scopes.xml");
    }

    void Clear()
    {
        m_xml.ClearInternal();
        m_loaded = false;
    }

public:
    void Init()
    {
        if (m_loaded)
            return;

        Load();
        Device.seqUIReset.Add(this);
    }

    void OnUIReset() override
    {
        Clear();
        if (g_pGameLevel)
            Load();
    }

    CUIXml& operator*()
    {
        return m_xml;
    }
} pWpnScopeXml;

bool CWeapon::install_upgrade_impl(LPCSTR section, bool test)
{
    const bool item_changes = CInventoryItemObject::install_upgrade_impl(section, test);
    const WeaponUpgradeDef& upgrade = def_of<WeaponUpgradeDef>(section);
    if (upgrade.empty())
        return item_changes;

    if (!test)
        PutOn(upgrade);
    return true;
}

void CWeapon::PutOn(const WeaponUpgradeDef& upgrade)
{
    m_installed.push_back(&upgrade);
    Refit();
    if (!upgrade.ammo().empty() || !upgrade.grenades().empty())
        TakeFirstAmmoType();
}

void CWeapon::TakeNumbers()
{
    m_stats = m_weapon_def->stats;
    for (const WeaponUpgradeDef* upgrade : m_installed)
        upgrade->stats().apply(m_stats);
    m_modifiers.apply(m_stats);
}

bool CWeapon::SetModifier(const shared_str& owner, combat::StatModifier modifier)
{
    if (!m_modifiers.put(owner, std::move(modifier)))
        return false;
    TakeNumbers();
    InitAddons();
    return true;
}

bool CWeapon::ClearModifier(const shared_str& owner)
{
    if (!m_modifiers.drop(owner))
        return false;
    TakeNumbers();
    InitAddons();
    return true;
}

void CWeapon::Refit()
{
    TakeNumbers();
    m_fit = m_weapon_def->fit;
    for (const WeaponUpgradeDef* upgrade : m_installed)
        upgrade->apply(m_fit);

    TakeAmmoTypes();
    InitAddons();
    m_scope_bones_target = nullptr;
}

void CWeapon::TakeAmmoTypes() { m_ammoTypes = m_fit.ammo; }

void CWeapon::TakeFirstAmmoType()
{
    m_ammoType = 0;
    if (!m_ammoTypes.empty())
        m_DefaultCartridge.Load(m_ammoTypes.front(), 0);
}

const ScopeMount& CWeapon::ChosenScope() const
{
    static const ScopeMount none;
    const ScopeMount* place = m_fit.scope_place(m_cur_scope);
    return place ? *place : none;
}

size_t CWeapon::ScopePlace(const shared_str& name) const
{
    // Of two places for one scope an upgrade's is the later one.
    for (size_t place = m_fit.scopes.size(); place--;)
    {
        if (m_fit.scopes[place]->name == name)
            return place;
    }
    return m_fit.scopes.size();
}

const ScopeDef* CWeapon::FittedScope() const
{
    if (!IsScopeAttached())
        return nullptr;
    if (m_fit.scope == ALife::eAddonPermanent && m_weapon_def->fit.scope == ALife::eAddonPermanent)
        return &m_weapon_def->own_scope;

    const ScopeMount& mount = ChosenScope();
    // A place without a name of a scope is one itself.
    const shared_str& scope = mount.name.size() ? mount.name : mount.section;
    return scope.size() ? &def_of<ScopeDef>(scope) : nullptr;
}

float CWeapon::ScopeZoom(const ScopeDef& scope) const
{
    if (scope.zoom <= 0.f)
        return m_weapon_def->bare_ironsight_zoom;
    // An upgrade that is itself the scope it builds in has its zoom among the changes already.
    const bool upgrade_is_scope = m_fit.scope == ALife::eAddonPermanent &&
        m_weapon_def->fit.scope != ALife::eAddonPermanent && !GetScopeName().size();
    return upgrade_is_scope ? 0.f : scope.zoom;
}

void CWeapon::InitAddons()
{
    m_optic = FittedScope();
    ResolveSights();
    WeightChanged();
}

void CWeapon::ResolveSights()
{
    static const ScopeDef none;
    const ScopeDef& scope = m_optic ? *m_optic : none;

    // Without a scope the iron sight sees as far as one would.
    m_zoom_params.m_fIronSightZoomFactor = Sane(m_stats.ironsight_zoom_change +
        (!m_optic && IsZoomEnabled() ? m_weapon_def->bare_ironsight_zoom + m_stats.scope_zoom_change :
                                       m_weapon_def->ironsight_zoom));

    const float zoom = m_optic ? Sane(ScopeZoom(scope) + m_stats.scope_zoom_change) : 0.f;
    if (m_zoom_params.m_fScopeZoomFactor != zoom)
        m_zoom_params.m_fScopeZoomFactor = m_fRTZoomFactor = zoom;

    const auto upgraded = [this](const shared_str& by_upgrade, const shared_str& by_scope) {
        return m_optic && by_upgrade.size() ? by_upgrade : by_scope;
    };
    m_zoom_params.m_bUseDynamicZoom = m_optic && m_fit.variable_zoom.value_or(scope.variable_zoom);
    m_zoom_params.m_sUseZoomPostprocess = upgraded(m_fit.night_vision, scope.night_vision);
    m_zoom_params.m_sUseBinocularVision = upgraded(m_fit.detector, scope.detector);
    SetReticle(scope.texture(psActorFlags.test(AF_OPEN_SCOPES)));
}

void CWeapon::SetReticle(const shared_str& reticle)
{
    if (m_reticle == reticle)
        return;
    m_reticle = reticle;
    xr_delete(m_UIScope);
    if (!reticle.size())
        return;

    m_UIScope = xr_new<CUIWindow>("Scope UI");
    pWpnScopeXml.Init();
    // A weapon pack whose configs name a reticle its scopes.xml lacks zooms without one instead of ending the game.
    if (!CUIXmlInitBase::InitWindow(*pWpnScopeXml, reticle.c_str(), 0, m_UIScope, false))
        Msg("! weapon [%s]: scope [%s] is not in scopes.xml, zoomed without a reticle", cNameSect().c_str(), reticle.c_str());
}
