#include "StdAfx.h"
#include "Weapon.h"
#include "game_cl_base.h"
#include "ParticlesObject.h"
#include "entity_alive.h"
#include "inventory_item_impl.h"
#include "Inventory.h"
#include "xrServer_Objects_ALife_Items.h"
#include "Actor.h"
#include "ActorEffector.h"
#include "HUDManager.h"
#include "Level.h"
#include "xrEngine/xr_level_controller.h"
#include "Include/xrRender/Kinematics.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrPhysics/MathUtils.h"
#include "player_hud.h"
#include "GamePersistent.h"
#include "EffectorFall.h"
#include "debug_renderer.h"
#include "static_cast_checked.hpp"
#include "clsid_game.h"
#include "WeaponKnife.h"
#include "WeaponBinocularsVision.h"
#include "Scope.h"
#include "Silencer.h"
#include "GrenadeLauncher.h"
#include "xrUICore/Windows/UIWindow.h"
#include "Torch.h"
#include "xrCore/xr_token.h"
#include "GamePersistent.h"
#include "xrCommon/xr_hash_map.h"
#include "ai_space.h"
#include "alife_simulator.h"
#include "alife_object_registry.h"

#include <bit>

constexpr pcstr WPN_SCOPE = "wpn_scope";
constexpr pcstr WPN_SILENCER = "wpn_silencer";
constexpr pcstr WPN_GRENADE_LAUNCHER = "wpn_launcher";
constexpr pcstr WPN_GRENADE_LAUNCHER_SOC = "wpn_grenade_launcher";

// wpn_fault_dbg: the fault rework trace (one line per shot, restore/park/clear events).
int g_wpn_fault_dbg = 0;

namespace
{
constexpr size_t weaponExtendedSaveHeaderSize = sizeof(u32);
constexpr size_t weaponExtendedSaveRecordSize = 2 * sizeof(u16) + 2 * sizeof(u32);

struct WeaponExtendedRuntimeState
{
    const CWeapon* weapon{};
    CSE_ALifeItemWeapon* serverEntity{};
    u32 sectionChecksum{};
    u32 legacyCompatibilityMask{};
    shared_str ammoSection;
    float ammoMisfireChance{};
};

xr_flat_hash_map<u16, WeaponExtendedRuntimeState> liveWeaponExtendedStates;
xr_flat_hash_map<u16, SWeaponExtendedSaveState> stagedWeaponExtendedStates;
// WFL1: the fault accumulators of weapons that are offline or not spawned yet, keyed by ALife
// id. Seeded from the sidecar at load, refilled by net_Destroy, drained by net_Spawn and
// erased with the object, like the WEX1 records.
xr_flat_hash_map<u16, SWeaponFoulingSaveState> weaponFoulingStates;
CWeapon* scopeDofPublisher{};

u32 weapon_section_checksum(pcstr section)
{
    return section ? crc32(section, static_cast<u32>(xr_strlen(section))) : 0;
}

CSE_ALifeItemWeapon* persistent_weapon_entity(u16 objectId)
{
    if (!ai().get_alife())
        return nullptr;

    return smart_cast<CSE_ALifeItemWeapon*>(ai().alife().objects().object(objectId, true));
}

float weapon_ammo_misfire_chance(CWeapon& weapon)
{
    if (weapon.m_ammoType >= weapon.m_ammoTypes.size())
        return 0.f;

    const shared_str& ammoSection = weapon.m_ammoTypes[weapon.m_ammoType];
    const auto state = liveWeaponExtendedStates.find(weapon.ID());
    if (state != liveWeaponExtendedStates.end() && state->second.weapon == &weapon)
    {
        WeaponExtendedRuntimeState& runtime = state->second;
        if (runtime.ammoSection != ammoSection)
        {
            runtime.ammoSection = ammoSection;
            runtime.ammoMisfireChance = clampr(
                pSettings->read_if_exists<float>(ammoSection, "misfire_chance", 0.f), 0.f, 0.99f);
        }
        return runtime.ammoMisfireChance;
    }

    return clampr(pSettings->read_if_exists<float>(ammoSection, "misfire_chance", 0.f), 0.f, 0.99f);
}

bool valid_weapon_extended_record(const SWeaponExtendedSaveState& record)
{
    return record.objectId != u16(-1) && !record.reserved && record.extendedMask &&
        !(record.extendedMask & ~u32(eWeaponConditionExtendedSaveMask));
}

bool weapon_fouling_record_empty(const SWeaponFoulingSaveState& record)
{
    return !record.fouling && !record.stress && !record.wear && !record.foulingStage;
}

bool valid_weapon_fouling_record(const SWeaponFoulingSaveState& record)
{
    return record.objectId != u16(-1) && !record.reserved && !weapon_fouling_record_empty(record);
}

void write_weapon_extended_u16(u8*& cursor, const u16 value)
{
    cursor[0] = static_cast<u8>(value);
    cursor[1] = static_cast<u8>(value >> 8);
    cursor += sizeof(value);
}

void write_weapon_extended_u32(u8*& cursor, const u32 value)
{
    cursor[0] = static_cast<u8>(value);
    cursor[1] = static_cast<u8>(value >> 8);
    cursor[2] = static_cast<u8>(value >> 16);
    cursor[3] = static_cast<u8>(value >> 24);
    cursor += sizeof(value);
}

u16 read_weapon_extended_u16(const u8*& cursor)
{
    const u16 value = static_cast<u16>(cursor[0]) |
        static_cast<u16>(static_cast<u16>(cursor[1]) << 8);
    cursor += sizeof(value);
    return value;
}

u32 read_weapon_extended_u32(const u8*& cursor)
{
    const u32 value = static_cast<u32>(cursor[0]) |
        (static_cast<u32>(cursor[1]) << 8) |
        (static_cast<u32>(cursor[2]) << 16) |
        (static_cast<u32>(cursor[3]) << 24);
    cursor += sizeof(value);
    return value;
}
}

BOOL b_toggle_weapon_aim = FALSE;

CWeapon::CWeapon()
{
    SetState(eHidden);
    SetNextState(eHidden);
    m_sub_state = eSubstateReloadBegin;
    m_condition_type = 0;
    m_nearwall_last_hud_fov = psHUD_FOV;
    SetDefaults();

    m_iAmmoCurrentTotal = 0;
    m_ammo_revision = 0;

    iAmmoElapsed = -1;
    m_ammoType = 0;

    m_zoom_params.m_fCurrentZoomFactor = g_fov;
    m_zoom_params.m_fZoomRotationFactor = 0.f;
    m_zoom_params.m_pVision = nullptr;
    m_zoom_params.m_pNight_vision = nullptr;

    m_pCurrentAmmo = nullptr;

    m_pFlameParticles2 = nullptr;

    m_fCurrentCartirdgeDisp = 1.f;

    m_strapped_mode = false;
    m_ef_main_weapon_type = u32(-1);
    m_ef_weapon_type = u32(-1);
    m_UIScope = nullptr;
    m_set_next_ammoType_on_reload = undefined_ammo_type;
    m_activation_speed_is_overriden = false;
    m_cur_scope = 0;
    m_bRememberActorNVisnStatus = false;
}

CWeapon::~CWeapon()
{
    ResetScopeDofRadius();

    const auto state = liveWeaponExtendedStates.find(ID());
    if (state != liveWeaponExtendedStates.end() && state->second.weapon == this)
        liveWeaponExtendedStates.erase(state);

    xr_delete(m_UIScope);
}

void CWeapon::Hit(SHit* pHDS)
{
    const float condition = GetCondition();
    inherited::Hit(pHDS);
    SetCondition(condition);
}
void CWeapon::UpdateXForm()
{
    if (Device.dwFrame == dwXF_Frame)
        return;

    dwXF_Frame = Device.dwFrame;

    if (!H_Parent())
        return;

    // Get access to entity and its visual
    CEntityAlive* E = smart_cast<CEntityAlive*>(H_Parent());

    if (!E)
    {
        return;
    }

    const CInventoryOwner* parent = smart_cast<const CInventoryOwner*>(E);
    if (!parent || parent->attached(this))
        return;

    IKinematics* V = smart_cast<IKinematics*>(E->Visual());
    VERIFY(V);

    // Get matrices
    int boneL = -1, boneR = -1, boneR2 = -1;

    // this ugly case is possible in case of a CustomMonster, not a Stalker, nor an Actor
    E->g_WeaponBones(boneL, boneR, boneR2);

    if (boneR == -1)
        return;

    if ((HandDependence() == hd1Hand) || (GetState() == eReload) || (!E->g_Alive()))
        boneL = boneR2;

    V->CalculateBones();
    Fmatrix& mL = V->LL_GetTransform(u16(boneL));
    Fmatrix& mR = V->LL_GetTransform(u16(boneR));
    // Calculate
    Fmatrix mRes;
    Fvector R, D, N;
    D.sub(mL.c, mR.c);

    if (fis_zero(D.magnitude()))
    {
        mRes.set(E->XFORM());
        mRes.c.set(mR.c);
    }
    else
    {
        D.normalize();
        R.crossproduct(mR.j, D);

        N.crossproduct(D, R);
        N.normalize();

        mRes.set(R, N, D, mR.c);
        mRes.mulA_43(E->XFORM());
    }

    UpdatePosition(mRes);
}

void CWeapon::UpdateFireDependencies_internal()
{
    if (Device.dwFrame != dwFP_Frame)
    {
        dwFP_Frame = Device.dwFrame;

        UpdateXForm();

        if (GetHUDmode())
        {
            HudItemData()->setup_firedeps(m_current_firedeps);
            VERIFY(_valid(m_current_firedeps.m_FireParticlesXForm));
        }
        else
        {
            // 3rd person or no parent
            Fmatrix& parent = XFORM();

            parent.transform_tiny(m_current_firedeps.vLastFP, m_weapon_def->fire_point);
            parent.transform_tiny(m_current_firedeps.vLastFP2, m_weapon_def->second_fire_point);
            parent.transform_tiny(m_current_firedeps.vLastSP, m_weapon_def->shell_point);

            m_current_firedeps.vLastFD.set(0.f, 0.f, 1.f);
            parent.transform_dir(m_current_firedeps.vLastFD);

            m_current_firedeps.m_FireParticlesXForm.set(parent);
            VERIFY(_valid(m_current_firedeps.m_FireParticlesXForm));
        }
    }
}

combat::IWeaponMount* CWeapon::hands()
{
    CEntity* holder = smart_cast<CEntity*>(H_Parent());
    return holder ? holder->weapon_mount() : nullptr;
}

combat::Line CWeapon::LineOfFire()
{
    if (combat::IWeaponMount* mount = hands())
        return mount->aim();
    return {get_LastFP(), get_LastFD()};
}

void CWeapon::ForceUpdateFireParticles()
{
    if (!GetHUDmode())
    { // update particlesXFORM real bullet direction

        combat::IWeaponMount* mount = hands();
        if (!mount)
            return;

        Fmatrix _pxf = Fidentity;
        _pxf.k = mount->aim().direction;
        Fvector::generate_orthonormal_basis_normalized(_pxf.k, _pxf.j, _pxf.i);
        _pxf.c = XFORM().c;

        m_current_firedeps.m_FireParticlesXForm.set(_pxf);
    }
}

void CWeapon::Load(LPCSTR section)
{
    inherited::Load(section);
    m_weapon_def = &def_of<WeaponDef>(section);
    CShootingObject::Load(*m_weapon_def);

    iAmmoElapsed = m_weapon_def->loaded;
    m_flags.set(FUsingCondition, m_weapon_def->uses_condition);
    m_ef_main_weapon_type = m_weapon_def->main_kind;
    m_ef_weapon_type = m_weapon_def->kind;
    Refit();
}

bool CWeapon::net_Spawn(CSE_Abstract* DC)
{
    const bool bResult = inherited::net_Spawn(DC);
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeItemWeapon* E = smart_cast<CSE_ALifeItemWeapon*>(e);

    iAmmoElapsed = E->a_elapsed;
    m_flagsAddOnState = E->m_addon_flags.get();
    m_ammoType = E->ammo_type;
    const u32 sectionChecksum = weapon_section_checksum(E->s_name.c_str());
    m_condition_type = E->m_condition_type;
    u32 legacyCompatibilityMask{};
    // The mask as the original streams carried it, before the sidecar adds its two bits: the
    // proof that .scop never holds them is this line staying free of bits 25 and 26.
    if (g_wpn_fault_dbg && E->m_condition_type)
        Msg("~ [wfault] spawn id=%u sect=%s legacy_mask=%08x", DC->ID, E->s_name.c_str(), E->m_condition_type);

    const auto staged = stagedWeaponExtendedStates.find(DC->ID);
    if (staged != stagedWeaponExtendedStates.end())
    {
        if (staged->second.sectionChecksum == sectionChecksum)
        {
            // Legacy WEX1 bits are additive because fixed saves keep their authoritative value in legacy streams.
            legacyCompatibilityMask = staged->second.extendedMask & u32(eWeaponConditionLegacySaveMask);
            m_condition_type = (m_condition_type & ~u32(eWeaponConditionSidecarSaveMask)) |
                (staged->second.extendedMask & u32(eWeaponConditionSidecarSaveMask)) |
                legacyCompatibilityMask;
        }
        else
        {
            m_condition_type &= ~u32(eWeaponConditionSidecarSaveMask);
            Msg("! Ignoring mismatched extended weapon state for '%s'[%u]", E->s_name.c_str(), DC->ID);
        }
        stagedWeaponExtendedStates.erase(staged);
    }

    // WFL1: the fault accumulators parked for this id come back on the same section guard.
    RestoreFoulingState(DC->ID, sectionChecksum, E->s_name.c_str());

    E->m_condition_type = m_condition_type;
    CSE_ALifeItemWeapon* serverEntity = persistent_weapon_entity(DC->ID);
    if (serverEntity)
        serverEntity->m_condition_type = m_condition_type;
    liveWeaponExtendedStates.insert_or_assign(
        DC->ID, WeaponExtendedRuntimeState{ this, serverEntity, sectionChecksum, legacyCompatibilityMask });
    SetState(E->wpn_state);
    SetNextState(E->wpn_state);

    if (m_ammoType >= m_ammoTypes.size())
    {
        Msg("! Weapon '%s' has invalid saved ammo type %u; using type 0", cNameSect().c_str(), m_ammoType);
        m_ammoType = 0;
    }

    m_DefaultCartridge.Load(m_ammoTypes[m_ammoType].c_str(), m_ammoType);
    if (iAmmoElapsed)
    {
        m_fCurrentCartirdgeDisp = m_DefaultCartridge.param_s.kDisp;
        for (int i = 0; i < iAmmoElapsed; ++i)
            m_magazine.push_back(m_DefaultCartridge);
    }

    UpdateAddonsVisibility();
    InitAddons();

    m_dwWeaponIndependencyTime = 0;

    VERIFY((u32)iAmmoElapsed == m_magazine.size());
    m_bAmmoWasSpawned = false;

    if (m_weapon_def->flashes)
        Light_Create();

    return bResult;
}

void CWeapon::net_Destroy()
{
    ResetScopeDofRadius();

    ParkFoulingState();

    const auto state = liveWeaponExtendedStates.find(ID());
    if (state != liveWeaponExtendedStates.end() && state->second.weapon == this)
        liveWeaponExtendedStates.erase(state);

    inherited::net_Destroy();

    //удалить объекты партиклов
    StopFlameParticles();
    StopFlameParticles2();
    StopLight();
    Light_Destroy();

    while (m_magazine.size())
        m_magazine.pop_back();
}

BOOL CWeapon::IsUpdating()
{
    bool bIsActiveItem = m_pInventory && m_pInventory->ActiveItem() == this;
    return bIsActiveItem || IsWorking(); // || IsPending() || getVisible();
}

void CWeapon::net_Export(NET_Packet& P)
{
    inherited::net_Export(P);

    P.w_float_q8(GetCondition(), 0.0f, 1.0f);

    u8 need_upd = IsUpdating() ? 1 : 0;
    P.w_u8(need_upd);
    P.w_u16(u16(iAmmoElapsed));
    P.w_u8(m_flagsAddOnState);
    P.w_u8(m_ammoType);
    P.w_u8((u8)GetState());
    P.w_u8((u8)IsZoomed());
    P.w_u32(m_condition_type);
}

void CWeapon::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    save_data(iAmmoElapsed, output_packet);
    save_data(m_cur_scope, output_packet);
    save_data(m_flagsAddOnState, output_packet);
    save_data(m_ammoType, output_packet);
    save_data(m_zoom_params.m_bIsZoomModeNow, output_packet);
    save_data(m_bRememberActorNVisnStatus, output_packet);
    const u32 legacyConditionType = m_condition_type & ~u32(eWeaponConditionSidecarSaveMask);
    save_data(legacyConditionType, output_packet);
}

void CWeapon::load(IReader& input_packet)
{
    inherited::load(input_packet);
    load_data(iAmmoElapsed, input_packet);
    load_data(m_cur_scope, input_packet);
    load_data(m_flagsAddOnState, input_packet);
    UpdateAddonsVisibility();
    load_data(m_ammoType, input_packet);
    load_data(m_zoom_params.m_bIsZoomModeNow, input_packet);

    if (m_zoom_params.m_bIsZoomModeNow)
        OnZoomIn();
    else
        OnZoomOut();

    load_data(m_bRememberActorNVisnStatus, input_packet);
    u32 legacyConditionType{};
    load_data(legacyConditionType, input_packet);

    const auto state = liveWeaponExtendedStates.find(ID());
    const u32 legacyCompatibilityMask = state != liveWeaponExtendedStates.end() && state->second.weapon == this ?
        state->second.legacyCompatibilityMask : 0;
    SetConditionType((legacyConditionType & ~u32(eWeaponConditionSidecarSaveMask)) |
        (m_condition_type & u32(eWeaponConditionSidecarSaveMask)) | legacyCompatibilityMask);

    if (state != liveWeaponExtendedStates.end() && state->second.weapon == this)
    {
        state->second.legacyCompatibilityMask = 0;
        if (state->second.serverEntity)
            state->second.serverEntity->m_condition_type = m_condition_type;
    }
}

void CWeapon::CollectExtendedSaveState(
    xr_vector<SWeaponExtendedSaveState>& records, xr_vector<SWeaponFoulingSaveState>& foulingRecords)
{
    records.clear();
    foulingRecords.clear();
    if (!ai().get_alife())
        return;

    u32 nextId = 0;
    while (CSE_ALifeDynamicObject* object =
               ai().alife().objects().next_save_extension_object(ESaveExtensionObjectType::Weapon, nextId))
    {
        CSE_ALifeItemWeapon* serverEntity = static_cast<CSE_ALifeItemWeapon*>(object);
        const u16 objectId = serverEntity->ID;
        if (objectId == u16(-1))
            continue;

        const u32 sectionChecksum = weapon_section_checksum(serverEntity->s_name.c_str());
        u32 extendedMask = serverEntity->m_condition_type & u32(eWeaponConditionSidecarSaveMask);

        const auto staged = stagedWeaponExtendedStates.find(objectId);
        if (staged != stagedWeaponExtendedStates.end())
        {
            if (staged->second.sectionChecksum == sectionChecksum)
            {
                // Keep legacy duplicates until the offline object is spawned and can migrate them safely.
                extendedMask = staged->second.extendedMask;
                serverEntity->m_condition_type |=
                    staged->second.extendedMask & u32(eWeaponConditionLegacySaveMask);
            }
            else
                stagedWeaponExtendedStates.erase(staged);
        }

        const auto live = liveWeaponExtendedStates.find(objectId);
        if (live != liveWeaponExtendedStates.end() && live->second.weapon &&
            live->second.serverEntity == serverEntity && live->second.sectionChecksum == sectionChecksum &&
            live->second.weapon->ID() == objectId)
        {
            extendedMask = live->second.weapon->GetConditionType() & u32(eWeaponConditionSidecarSaveMask);
            serverEntity->m_condition_type =
                (serverEntity->m_condition_type & ~u32(eWeaponConditionSidecarSaveMask)) | extendedMask;
        }

        if (extendedMask)
            records.push_back({ objectId, 0, sectionChecksum, extendedMask });

        // The live weapon while it is online, the parked record otherwise.
        SWeaponFoulingSaveState fouling;
        if (live != liveWeaponExtendedStates.end() && live->second.weapon &&
            live->second.serverEntity == serverEntity && live->second.sectionChecksum == sectionChecksum &&
            live->second.weapon->ID() == objectId)
        {
            live->second.weapon->PackFoulingState(fouling);
        }
        else if (const auto parked = weaponFoulingStates.find(objectId);
                 parked != weaponFoulingStates.end() && parked->second.sectionChecksum == sectionChecksum)
        {
            fouling = parked->second;
        }
        if (!weapon_fouling_record_empty(fouling))
        {
            fouling.objectId = objectId;
            fouling.reserved = 0;
            fouling.sectionChecksum = sectionChecksum;
            foulingRecords.push_back(fouling);
        }
    }
}

bool CWeapon::EncodeExtendedSaveState(
    const xr_vector<SWeaponExtendedSaveState>& state, xr_vector<u8>& payload)
{
    payload.clear();
    if (state.size() > std::numeric_limits<u16>::max())
        return false;

    u16 previousId{};
    for (size_t i = 0; i < state.size(); ++i)
    {
        if (!valid_weapon_extended_record(state[i]) || (i && state[i].objectId <= previousId))
            return false;
        previousId = state[i].objectId;
    }

    payload.resize(weaponExtendedSaveHeaderSize + state.size() * weaponExtendedSaveRecordSize);
    u8* cursor = payload.data();
    const u32 count = static_cast<u32>(state.size());
    write_weapon_extended_u32(cursor, count);
    for (const SWeaponExtendedSaveState& record : state)
    {
        write_weapon_extended_u16(cursor, record.objectId);
        write_weapon_extended_u16(cursor, record.reserved);
        write_weapon_extended_u32(cursor, record.sectionChecksum);
        write_weapon_extended_u32(cursor, record.extendedMask);
    }
    return true;
}

bool CWeapon::DecodeExtendedSaveState(
    const xr_vector<u8>& payload, xr_vector<SWeaponExtendedSaveState>& state)
{
    state.clear();
    if (payload.size() < weaponExtendedSaveHeaderSize)
        return false;

    const u8* cursor = payload.data();
    const u32 count = read_weapon_extended_u32(cursor);
    if (count > std::numeric_limits<u16>::max() ||
        static_cast<size_t>(count) != (payload.size() - weaponExtendedSaveHeaderSize) / weaponExtendedSaveRecordSize ||
        payload.size() != weaponExtendedSaveHeaderSize + static_cast<size_t>(count) * weaponExtendedSaveRecordSize)
    {
        return false;
    }

    xr_vector<SWeaponExtendedSaveState> decoded;
    decoded.reserve(count);
    xr_flat_hash_map<u16, bool> decodedIds;
    decodedIds.reserve(count);
    for (u32 i = 0; i < count; ++i)
    {
        SWeaponExtendedSaveState record;
        record.objectId = read_weapon_extended_u16(cursor);
        record.reserved = read_weapon_extended_u16(cursor);
        record.sectionChecksum = read_weapon_extended_u32(cursor);
        record.extendedMask = read_weapon_extended_u32(cursor);
        if (!valid_weapon_extended_record(record) || !decodedIds.emplace(record.objectId, true).second)
            continue;

        decoded.push_back(record);
    }

    std::sort(decoded.begin(), decoded.end(), [](const SWeaponExtendedSaveState& left,
        const SWeaponExtendedSaveState& right) { return left.objectId < right.objectId; });

    state = std::move(decoded);
    return true;
}

bool CWeapon::StageExtendedSaveState(const xr_vector<SWeaponExtendedSaveState>& state)
{
    u16 previousId{};
    for (size_t i = 0; i < state.size(); ++i)
    {
        if (!valid_weapon_extended_record(state[i]) || (i && state[i].objectId <= previousId))
        {
            stagedWeaponExtendedStates.clear();
            return false;
        }
        previousId = state[i].objectId;
    }

    stagedWeaponExtendedStates.clear();
    stagedWeaponExtendedStates.reserve(state.size());
    for (const SWeaponExtendedSaveState& record : state)
        stagedWeaponExtendedStates.emplace(record.objectId, record);
    return true;
}

bool CWeapon::StageFoulingSaveState(const xr_vector<SWeaponFoulingSaveState>& state)
{
    u16 previousId{};
    for (size_t i = 0; i < state.size(); ++i)
    {
        if (!valid_weapon_fouling_record(state[i]) || (i && state[i].objectId <= previousId))
        {
            weaponFoulingStates.clear();
            return false;
        }
        previousId = state[i].objectId;
    }

    weaponFoulingStates.clear();
    weaponFoulingStates.reserve(state.size());
    for (const SWeaponFoulingSaveState& record : state)
        weaponFoulingStates.emplace(record.objectId, record);
    return true;
}

void CWeapon::ClearExtendedSaveState()
{
    liveWeaponExtendedStates.clear();
    stagedWeaponExtendedStates.clear();
    weaponFoulingStates.clear();
}

void CWeapon::ForgetExtendedSaveState(const CSE_Abstract& serverObject)
{
    liveWeaponExtendedStates.erase(serverObject.ID);
    stagedWeaponExtendedStates.erase(serverObject.ID);
    weaponFoulingStates.erase(serverObject.ID);
}

// ---- fault rework accumulators -----------------------------------------------------------------
float CWeapon::GetFoulingRatio() const
{
    if (!m_fouling)
        return 0.f;
    // Before the first shot after a load the interval is not drawn yet: the nominal one serves.
    const float target = m_foulingTarget > 0.f ? m_foulingTarget : FoulingInterval();
    return target > 0.f ? clampr(float(m_fouling) / target, 0.f, 1.f) : 0.f;
}

void CWeapon::OnConditionFaultsCleared(u32 clearedMask)
{
    // A mask wiped clean is the mechanic's full repair (set_weapon_condition_type(0)): the
    // weapon comes back as new, whatever stages the cleared bits belonged to.
    const bool fullRepair = !(m_condition_type & kWeaponDisplayableFaultMask);
    if (fullRepair || (clearedMask & kWeaponFoulingFaultMask))
    {
        // Cleaned: a fresh cycle, at the full interval again.
        m_fouling = 0;
        m_foulingStage = 0;
        m_foulingTarget = 0.f;
    }
    if (fullRepair || (clearedMask & kWeaponDeformFaultMask))
    {
        // A part was straightened or replaced: the progress toward the next deformation goes
        // with it, and the stress too unless another deformed part is still in the gun.
        m_wearProgress = 0.f;
        if (fullRepair || !weapon_breakable_deformations(m_condition_type, ~0u))
            m_stress = 0;
    }
    if (g_wpn_fault_dbg)
        Msg("~ [wfault] cleared id=%u sect=%s bits=%08x foul=%u stage=%u stress=%u wear=%.4f", ID(), cNameSect_str(),
            clearedMask, m_fouling, m_foulingStage, m_stress, m_wearProgress);
}

void CWeapon::PackFoulingState(SWeaponFoulingSaveState& record) const
{
    record.fouling = m_fouling;
    record.stress = m_stress;
    record.wear = u16(clampr(m_wearProgress, 0.f, 1.f) * 65535.f + 0.5f);
    record.foulingStage = m_foulingStage;
}

void CWeapon::ApplyFoulingState(const SWeaponFoulingSaveState& record)
{
    m_fouling = record.fouling;
    m_stress = record.stress;
    m_wearProgress = float(record.wear) / 65535.f;
    m_foulingStage = record.foulingStage;
    m_foulingTarget = 0.f;
}

void CWeapon::RestoreFoulingState(u16 objectId, u32 sectionChecksum, pcstr sectionName)
{
    m_fouling = 0;
    m_stress = 0;
    m_foulingStage = 0;
    m_wearProgress = 0.f;
    m_foulingTarget = 0.f;

    const auto parked = weaponFoulingStates.find(objectId);
    if (parked != weaponFoulingStates.end())
    {
        if (parked->second.sectionChecksum == sectionChecksum)
            ApplyFoulingState(parked->second);
        else
            Msg("! Ignoring mismatched weapon fouling state for '%s'[%u]", sectionName, objectId);
        weaponFoulingStates.erase(parked);
    }
    else if (m_condition_type & kWeaponFoulingFaultMask)
    {
        // No record but dirty parts already - a looted rifle, an original 0.98b save: one
        // cleaning cycle in, so the next dirty fault comes at the short interval.
        m_foulingStage = u16(std::popcount(m_condition_type & kWeaponFoulingFaultMask));
    }

    if (g_wpn_fault_dbg && (m_fouling || m_stress || m_foulingStage || m_wearProgress > 0.f))
        Msg("~ [wfault] restore id=%u sect=%s foul=%u stage=%u stress=%u wear=%.4f", objectId, sectionName,
            m_fouling, m_foulingStage, m_stress, m_wearProgress);
}

void CWeapon::ParkFoulingState()
{
    // A weapon released for good was forgotten already (forget_object): parking it back would
    // hand its counters to whoever reuses the id.
    if (!persistent_weapon_entity(ID()))
    {
        weaponFoulingStates.erase(ID());
        return;
    }

    SWeaponFoulingSaveState record;
    PackFoulingState(record);
    if (weapon_fouling_record_empty(record))
    {
        weaponFoulingStates.erase(ID());
        return;
    }

    record.objectId = ID();
    record.reserved = 0;
    record.sectionChecksum = weapon_section_checksum(cNameSect_str());
    weaponFoulingStates.insert_or_assign(ID(), record);
    if (g_wpn_fault_dbg)
        Msg("~ [wfault] park id=%u sect=%s foul=%u stage=%u stress=%u wear=%u", ID(), cNameSect_str(), record.fouling,
            record.foulingStage, record.stress, record.wear);
}

void CWeapon::OnEvent(NET_Packet& P, u16 type)
{
    switch (type)
    {
    case GE_ADDON_CHANGE:
    {
        P.r_u8(m_flagsAddOnState);
        InitAddons();
        UpdateAddonsVisibility();
    }
    break;

    case GE_WPN_STATE_CHANGE:
    {
        u8 state;
        P.r_u8(state);
        P.r_u8(m_sub_state);
        //			u8 NewAmmoType =
        P.r_u8();
        u8 AmmoElapsed = P.r_u8();
        u8 NextAmmo = P.r_u8();
        if (NextAmmo == undefined_ammo_type)
            m_set_next_ammoType_on_reload = undefined_ammo_type;
        else
            m_set_next_ammoType_on_reload = NextAmmo;

        OnStateSwitch(u32(state), GetState());
    }
    break;
    default: { inherited::OnEvent(P, type);
    }
    break;
    }
};

void CWeapon::shedule_Update(u32 dT)
{

    // Inherited
    inherited::shedule_Update(dT);
}

void CWeapon::OnH_B_Independent(bool just_before_destroy)
{
    ResetScopeDofRadius();
    RemoveShotEffector();

    inherited::OnH_B_Independent(just_before_destroy);

    FireEnd();
    SetPending(FALSE);
    SwitchState(eHidden);

    m_strapped_mode = false;
    m_zoom_params.m_bIsZoomModeNow = false;
    UpdateXForm();
}

void CWeapon::OnH_A_Independent()
{
    m_dwWeaponIndependencyTime = Level().timeServer();
    inherited::OnH_A_Independent();
    Light_Destroy();
    UpdateAddonsVisibility();
};

void CWeapon::OnH_A_Chield()
{
    inherited::OnH_A_Chield();
    UpdateAddonsVisibility();
};

void CWeapon::OnActiveItem()
{
    //. from Activate
    UpdateAddonsVisibility();
    m_ammo_revision = 0;

    //. Show
    SwitchState(eShowing);
    //-

    inherited::OnActiveItem();
}

void CWeapon::OnHiddenItem()
{
    m_ammo_revision = 0;

    SwitchState(eHiding);

    OnZoomOut();
    inherited::OnHiddenItem();

    m_set_next_ammoType_on_reload = undefined_ammo_type;
}

void CWeapon::SendHiddenItem()
{
    if (!CHudItem::object().getDestroy() && m_pInventory)
    {
        // !!! Just single entry for given state !!!
        NET_Packet P;
        CHudItem::object().u_EventGen(P, GE_WPN_STATE_CHANGE, CHudItem::object().ID());
        P.w_u8(u8(eHiding));
        P.w_u8(u8(m_sub_state));
        P.w_u8(m_ammoType);
        P.w_u8(u8(iAmmoElapsed & 0xff));
        P.w_u8(m_set_next_ammoType_on_reload);
        CHudItem::object().u_EventSend(P);
        SetPending(TRUE);
    }
}

void CWeapon::OnH_B_Chield()
{
    m_dwWeaponIndependencyTime = 0;
    inherited::OnH_B_Chield();

    OnZoomOut();
    m_set_next_ammoType_on_reload = undefined_ammo_type;
}

bool CWeapon::AllowBore() { return true; }
void CWeapon::UpdateCL()
{
    inherited::UpdateCL();
    UpdateScopeDofRadius();
    UpdateHUDAddonsVisibility();
    //подсветка от выстрела
    UpdateLight();

    //нарисовать партиклы
    UpdateFlameParticles();
    UpdateFlameParticles2();

    if ((GetNextState() == GetState()) && H_Parent() == Level().CurrentEntity())
    {
        CActor* pActor = smart_cast<CActor*>(H_Parent());
        if (pActor && !pActor->AnyMove() && this == pActor->inventory().ActiveItem())
        {
            if (!GamePersistent().GetHudTuner().is_active() && GetState() == eIdle && (Device.dwTimeGlobal - m_dw_curr_substate_time > 20000) &&
                !IsZoomed() && g_player_hud->attached_item(1) == nullptr)
            {
                if (AllowBore())
                    SwitchState(eBore);

                ResetSubStateTime();
            }
        }
    }

    if (m_zoom_params.m_pNight_vision && !need_renderable())
    {
        CActor* pA = smart_cast<CActor*>(H_Parent());
        if (pA && !m_zoom_params.m_pNight_vision->IsActive())
        {
            if (pA->GetNightVisionStatus())
            {
                m_bRememberActorNVisnStatus = true;
                pA->SwitchNightVision(false, false);
            }
            m_zoom_params.m_pNight_vision->Start(m_zoom_params.m_sUseZoomPostprocess, pA, false);
        }

    }
    else if (m_bRememberActorNVisnStatus)
    {
        m_bRememberActorNVisnStatus = false;
        EnableActorNVisnAfterZoom();
    }

    if (m_zoom_params.m_pVision)
        m_zoom_params.m_pVision->Update();
}
void CWeapon::EnableActorNVisnAfterZoom()
{
    CActor* pA = smart_cast<CActor*>(H_Parent());
    if (!pA)
        pA = g_actor;

    if (pA)
        pA->RestoreNightVision();
}

bool CWeapon::need_renderable() { return !(IsZoomed() && ZoomTexture() && !IsRotatingToZoom()); }
void CWeapon::renderable_Render(u32 context_id, IRenderable* root)
{
    ScopeLock lock{ &render_lock };

    UpdateXForm();

    //нарисовать подсветку

    RenderLight();

    //если мы в режиме снайперки, то сам HUD рисовать не надо
    if (IsZoomed() && !IsRotatingToZoom() && ZoomTexture())
        RenderHud(FALSE);
    else
        RenderHud(TRUE);

    inherited::renderable_Render(context_id, root);
}

void CWeapon::signal_HideComplete()
{
    if (H_Parent())
        setVisible(FALSE);
    SetPending(FALSE);
}

void CWeapon::SetDefaults()
{
    SetPending(FALSE);

    m_flags.set(FUsingCondition, TRUE);
    bMisfire = false;
    m_flagsAddOnState = 0;
    m_zoom_params.m_bIsZoomModeNow = false;
}

void CWeapon::UpdatePosition(const Fmatrix& trans)
{
    Position().set(trans.c);
    XFORM().mul(trans, m_strapped_mode ? m_weapon_def->strapped_place : m_weapon_def->place);
    VERIFY(!fis_zero(DET(renderable.xform)));
}

bool CWeapon::Action(u16 cmd, u32 flags)
{
    if (inherited::Action(cmd, flags))
        return true;

    switch (cmd)
    {
    case kWPN_FIRE:
    {
        //если оружие чем-то занято, то ничего не делать
        {
            if (IsPending())
                return false;

            if (flags & CMD_START)
            {
                FireStart();
            }
            else
            {
                FireEnd();
            }
            return true;
        };
        return false;
    }

    case kWPN_NEXT: { return SwitchAmmoType(flags);
    }

    case kWPN_ZOOM:
        if (IsZoomEnabled())
        {
            if (b_toggle_weapon_aim)
            {
                if (flags & CMD_START)
                {
                    if (!IsZoomed())
                    {
                        if (!IsPending())
                        {
                            if (GetState() != eIdle)
                                SwitchState(eIdle);
                            OnZoomIn();
                        }
                    }
                    else
                        OnZoomOut();
                }
            }
            else
            {
                if (flags & CMD_START)
                {
                    if (!IsZoomed() && !IsPending())
                    {
                        if (GetState() != eIdle)
                            SwitchState(eIdle);
                        OnZoomIn();
                    }
                }
                else if (IsZoomed())
                    OnZoomOut();
            }
            return true;
        }
        else
            return false;

    case kWPN_ZOOM_INC:
    case kWPN_ZOOM_DEC:
        if (IsZoomEnabled() && IsZoomed() && (flags&CMD_START) )
        {
            if (cmd == kWPN_ZOOM_INC)
                ZoomInc();
            else
                ZoomDec();
            return true;
        }
        else
            return false;
    }
    return false;
}

bool CWeapon::SwitchAmmoType(u32 flags)
{
    if (IsPending())
        return false;

    if (!(flags & CMD_START))
        return false;

    u8 l_newType = m_ammoType;
    bool b1, b2;
    do
    {
        l_newType = u8((u32(l_newType + 1)) % m_ammoTypes.size());
        b1 = (l_newType != m_ammoType);
        b2 = unlimited_ammo() ? false : !GetAmmoForReload(m_ammoTypes[l_newType]);
    } while (b1 && b2);

    if (l_newType != m_ammoType)
    {
        m_set_next_ammoType_on_reload = l_newType;
        Reload();
    }
    return true;
}

void CWeapon::SpawnAmmo(u32 boxCurr, LPCSTR ammoSect, u32 ParentID)
{
    if (!m_ammoTypes.size())
        return;
    m_bAmmoWasSpawned = true;

    int l_type = 0;
    l_type %= m_ammoTypes.size();

    if (!ammoSect)
        ammoSect = m_ammoTypes[l_type].c_str();

    ++l_type;
    l_type %= m_ammoTypes.size();

    CSE_Abstract* D = F_entity_Create(ammoSect);

    {
        CSE_ALifeItemAmmo* l_pA = smart_cast<CSE_ALifeItemAmmo*>(D);
        R_ASSERT(l_pA);
        l_pA->m_boxSize = (u16)pSettings->r_s32(ammoSect, "box_size");
        D->s_name = ammoSect;
        D->set_name_replace("");
        D->s_RP = 0xff;
        D->ID = 0xffff;
        if (ParentID == 0xffffffff)
            D->ID_Parent = (u16)H_Parent()->ID();
        else
            D->ID_Parent = (u16)ParentID;

        D->ID_Phantom = 0xffff;
        D->s_flags.assign(M_SPAWN_OBJECT_LOCAL);
        D->RespawnTime = 0;
        l_pA->m_tNodeID = ai_location().level_vertex_id();

        if (boxCurr == 0xffffffff)
            boxCurr = l_pA->m_boxSize;

        while (boxCurr)
        {
            l_pA->a_elapsed = (u16)(boxCurr > l_pA->m_boxSize ? l_pA->m_boxSize : boxCurr);
            NET_Packet P;
            D->Spawn_Write(P, TRUE);
            Level().Send(P);

            if (boxCurr > l_pA->m_boxSize)
                boxCurr -= l_pA->m_boxSize;
            else
                boxCurr = 0;
        }
    }
    F_entity_Destroy(D);
}

int CWeapon::GetSuitableAmmoTotal(bool use_item_to_spawn) const
{
    int ae_count = iAmmoElapsed;
    if (!m_pInventory)
    {
        return ae_count;
    }

    //чтоб не делать лишних пересчетов
    if (m_pInventory->Revision() == m_ammo_revision)
    {
        return ae_count + m_iAmmoCurrentTotal;
    }
    m_ammo_revision = m_pInventory->Revision();

    m_iAmmoCurrentTotal = 0;
    for (u8 i = 0; i < u8(m_ammoTypes.size()); ++i)
    {
        m_iAmmoCurrentTotal += GetAmmoCount_forType(m_ammoTypes[i]);

        if (!use_item_to_spawn)
        {
            continue;
        }
        if (const CInventoryOwner* owner = inventory_owner(); owner && owner->item_to_spawn())
            m_iAmmoCurrentTotal += owner->ammo_in_box_to_spawn();
    }
    return ae_count + m_iAmmoCurrentTotal;
}

int CWeapon::GetAmmoCount(u8 ammo_type) const
{
    VERIFY(m_pInventory);
    R_ASSERT(ammo_type < m_ammoTypes.size());

    return GetAmmoCount_forType(m_ammoTypes[ammo_type]);
}

int CWeapon::GetAmmoCount_forType(shared_str const& ammo_type) const
{
    int res = 0;

    const auto count = [&res](const CInventoryItem* item) {
        if (const auto* box = smart_cast<const CWeaponAmmo*>(item))
            res += box->m_boxCurr;
    };
    m_pInventory->m_belt.for_each(ammo_type, count);
    if (!UsesAmmoBelt())
        m_pInventory->m_ruck.for_each(ammo_type, count);
    return res;
}

bool CWeapon::UsesAmmoBelt() const
{
    return smart_cast<const CActor*>(H_Parent()) && CInventory::AmmoBeltUsed();
}

CWeaponAmmo* CWeapon::GetAmmoForReload(const shared_str& ammo_section) const
{
    const PIItem ammo = UsesAmmoBelt() ? m_pInventory->Get(ammo_section, false) : m_pInventory->GetAny(ammo_section);
    return smart_cast<CWeaponAmmo*>(ammo);
}

CWeapon::SCompareStats CWeapon::CompareStats() const
{
    SCompareStats stats;
    // the first ammunition, as the hint's damage bar counts it: a loaded special round would
    // otherwise make the same rifle better than its twin
    const float k_hit = m_ammoTypes.empty() ? 1.0f : pSettings->read_if_exists<float>(m_ammoTypes[0], "k_hit", 1.0f);
    stats.damage = m_stats.hit_power[combat::master] * k_hit;
    stats.rpm = m_stats.actor_interval > EPS ? 60.0f / m_stats.actor_interval : 0.0f;
    stats.dispersion = m_stats.dispersion;
    stats.recoil = m_stats.recoil.Dispersion;
    stats.aim_time = m_weapon_def->zoom_time;
    stats.bullet_speed = m_stats.bullet_speed;
    stats.wear = m_stats.wear;
    stats.magazine = m_stats.magazine;
    return stats;
}

float CWeapon::GetConditionMisfireProbability() const { return m_stats.misfire.chance(GetCondition()); }

BOOL CWeapon::CheckForMisfire()
{
    float probability = weapon_ammo_misfire_chance(*this);
    if (m_condition_type & 0x8000)
        probability += 0.01f;
    if (m_condition_type & 0x10000)
        probability += 0.02f;
    if (m_condition_type & 0x40000)
        probability += 0.01f;
    if (m_condition_type & 0x80000)
        probability += 0.02f;
    if (m_condition_type & 0x200000)
        probability += 0.03f;
    if (m_condition_type & 0x400000)
        probability += 0.07f;
    if (m_condition_type & 0x800000)
        probability += 0.10f;
    if (m_condition_type & 0x200)
        probability += 0.99f;
    if (m_condition_type & 0x4000)
        probability += 0.99f;
    if (m_condition_type & 0x20000)
        probability += 0.99f;
    if (m_condition_type & 0x100000)
        probability += 0.99f;

    clamp(probability, 0.f, 0.99f);
    if (::Random.randF(0.f, 1.f) < probability && GetAmmoElapsed() > 1)
    {
        FireEnd();

        bMisfire = true;
        SwitchState(eMisfire);

        return TRUE;
    }
    else
    {
        return FALSE;
    }
}

BOOL CWeapon::IsMisfire() const { return bMisfire; }
void CWeapon::Reload() { OnZoomOut(); }
bool CWeapon::IsGrenadeLauncherAttached() const
{
    return (ALife::eAddonAttachable == m_fit.launcher.status &&
               0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher)) ||
        ALife::eAddonPermanent == m_fit.launcher.status;
}

bool CWeapon::IsScopeAttached() const
{
    return (ALife::eAddonAttachable == m_fit.scope &&
               0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope)) ||
        ALife::eAddonPermanent == m_fit.scope;
}

bool CWeapon::IsSilencerAttached() const
{
    return (ALife::eAddonAttachable == m_fit.silencer.status &&
               0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonSilencer)) ||
        ALife::eAddonPermanent == m_fit.silencer.status;
}

ALife::EWeaponAddonStatus CWeapon::get_GrenadeLauncherStatus() const
{
    if (m_fit.launcher.status != ALife::eAddonPermanent && !IsGrenadeLauncherAttached() &&
        HasConditionType(eWeaponConditionGrenadeLauncherMount))
        return ALife::eAddonDisabled;

    return m_fit.launcher.status;
}

ALife::EWeaponAddonStatus CWeapon::get_ScopeStatus() const
{
    if (m_fit.scope != ALife::eAddonPermanent && !IsScopeAttached() &&
        HasConditionType(eWeaponConditionScopeMount))
        return ALife::eAddonDisabled;

    return m_fit.scope;
}

ALife::EWeaponAddonStatus CWeapon::get_SilencerStatus() const
{
    if (m_fit.silencer.status != ALife::eAddonPermanent && !IsSilencerAttached() &&
        HasConditionType(eWeaponConditionSilencerMount))
        return ALife::eAddonDisabled;

    return m_fit.silencer.status;
}

bool CWeapon::GrenadeLauncherAttachable() { return get_GrenadeLauncherStatus() == ALife::eAddonAttachable; }
bool CWeapon::ScopeAttachable() { return get_ScopeStatus() == ALife::eAddonAttachable; }
bool CWeapon::SilencerAttachable() { return get_SilencerStatus() == ALife::eAddonAttachable; }

bool CWeapon::AddonFits(PIItem addon)
{
    const shared_str& section = addon->object().cNameSect();
    if (smart_cast<CScope*>(addon))
        return ScopeAttachable() && ScopePlace(section) < m_fit.scopes.size();
    if (smart_cast<CSilencer*>(addon))
        return SilencerAttachable() && m_fit.silencer.name == section;
    if (smart_cast<CGrenadeLauncher*>(addon))
        return GrenadeLauncherAttachable() && m_fit.launcher.name == section;
    return false;
}

void CWeapon::UpdateScopeBonesVisibility()
{
    attachable_hud_item* const hud_item = HudItemData();
    if (!hud_item)
        return;

    // The raw status, not ScopeAttachable(): get_ScopeStatus() reports a broken scope mount as
    // disabled, which would freeze the bones in whatever state the last scope left them.
    if (m_fit.scope != ALife::eAddonAttachable)
        return;

    const bool attached = !!IsScopeAttached();
    if (m_scope_bones_target == hud_item && m_scope_bones_scope == m_cur_scope &&
        m_scope_bones_attached == attached)
        return;

    m_scope_bones_target = hud_item;
    m_scope_bones_scope = m_cur_scope;
    m_scope_bones_attached = attached;

    // Hiding is sticky - an invisible bone keeps a zeroed transform and is never recomputed - and
    // taking the scope off resets m_cur_scope, so start from the model default every time instead of
    // trying to undo the previous scope's rules.
    ShowScopeBones();

    if (attached)
        SetScopeBoneVisible(m_weapon_def->scope_hides_bone, FALSE);
    const ScopeMount& scope = ChosenScope();
    for (const shared_str& bone : attached ? scope.hidden_bones : scope.shown_bones)
        SetScopeBoneVisible(bone, FALSE);
}

void CWeapon::ResetScopeBonesVisibility()
{
    ShowScopeBones();

    m_scope_bones_target = nullptr;
    m_scope_bones_scope = u8(-1);
    m_scope_bones_attached = false;
}

void CWeapon::ShowScopeBones()
{
    SetScopeBoneVisible(m_weapon_def->scope_hides_bone, TRUE);
    for (const ScopeMount* scope : m_fit.scopes)
    {
        for (const shared_str& bone : scope->hidden_bones)
            SetScopeBoneVisible(bone, TRUE);
        for (const shared_str& bone : scope->shown_bones)
            SetScopeBoneVisible(bone, TRUE);
    }
}

void CWeapon::SetScopeBoneVisible(const shared_str& bone_name, BOOL visible)
{
    if (!bone_name.size())
        return;

    attachable_hud_item* const hud_item = HudItemData();
    if (!hud_item)
        return;

    if (hud_item->m_model->LL_BoneID(bone_name) == BI_NONE)
        return;

    hud_item->set_bone_visible(bone_name, visible, TRUE);
}

void CWeapon::on_b_hud_detach()
{
    // The hud model is pooled per hud section: leaving a bone hidden would carry it over to the
    // next weapon that shares the section, including one that sets none of these keys.
    ResetScopeBonesVisibility();
    inherited::on_b_hud_detach();
}

void CWeapon::UpdateHUDAddonsVisibility()
{
    if (GamePersistent().GetHudTuner().is_active())
    {
        // The tuner rewrites every bone each frame, so forget the applied state and re-drive the
        // scope bones once it lets go.
        m_scope_bones_target = nullptr;
        return;
    }
    static shared_str wpn_scope = WPN_SCOPE;
    static shared_str wpn_silencer = WPN_SILENCER;
    static shared_str wpn_grenade_launcher = WPN_GRENADE_LAUNCHER;
    static shared_str wpn_grenade_launcher_soc = WPN_GRENADE_LAUNCHER_SOC;
    const auto scope_status = get_ScopeStatus();
    const auto silencer_status = get_SilencerStatus();
    const auto grenade_launcher_status = get_GrenadeLauncherStatus();

    // actor only
    if (!GetHUDmode())
        return;

    //.	return;

    if (scope_status == ALife::eAddonAttachable)
    {
        HudItemData()->set_bone_visible(wpn_scope, IsScopeAttached());
    }

    if (scope_status == ALife::eAddonDisabled)
    {
        HudItemData()->set_bone_visible(wpn_scope, FALSE, TRUE);
    }
    else if (scope_status == ALife::eAddonPermanent)
        HudItemData()->set_bone_visible(wpn_scope, TRUE, TRUE);

    UpdateScopeBonesVisibility();

    if (silencer_status == ALife::eAddonAttachable)
    {
        HudItemData()->set_bone_visible(wpn_silencer, IsSilencerAttached());
    }
    if (silencer_status == ALife::eAddonDisabled)
    {
        HudItemData()->set_bone_visible(wpn_silencer, FALSE, TRUE);
    }
    else if (silencer_status == ALife::eAddonPermanent)
        HudItemData()->set_bone_visible(wpn_silencer, TRUE, TRUE);

    bool use_soc_name{};
    if (HudItemData()->m_model->LL_BoneID(wpn_grenade_launcher) == BI_NONE)
        use_soc_name = HudItemData()->m_model->LL_BoneID(wpn_grenade_launcher_soc) != BI_NONE;

    if (grenade_launcher_status == ALife::eAddonAttachable)
    {
        HudItemData()->set_bone_visible((use_soc_name ? wpn_grenade_launcher_soc : wpn_grenade_launcher), IsGrenadeLauncherAttached());
    }
    if (grenade_launcher_status == ALife::eAddonDisabled)
    {
        HudItemData()->set_bone_visible((use_soc_name ? wpn_grenade_launcher_soc : wpn_grenade_launcher), FALSE, TRUE);
    }
    else if (grenade_launcher_status == ALife::eAddonPermanent)
        HudItemData()->set_bone_visible((use_soc_name ? wpn_grenade_launcher_soc : wpn_grenade_launcher), TRUE, TRUE);
}

void CWeapon::UpdateAddonsVisibility()
{
    if (GamePersistent().GetHudTuner().is_active())
        return;

    static shared_str wpn_scope = WPN_SCOPE;
    static shared_str wpn_silencer = WPN_SILENCER;
    static shared_str wpn_grenade_launcher = WPN_GRENADE_LAUNCHER;
    static shared_str wpn_grenade_launcher_soc = WPN_GRENADE_LAUNCHER_SOC;
    const auto scope_status = get_ScopeStatus();
    const auto silencer_status = get_SilencerStatus();
    const auto grenade_launcher_status = get_GrenadeLauncherStatus();

    UpdateHUDAddonsVisibility();

    IKinematics* pWeaponVisual = smart_cast<IKinematics*>(Visual());
    R_ASSERT1_CURE(pWeaponVisual, { return; });

    pWeaponVisual->CalculateBones_Invalidate();

    const auto checkBone = [this, pWeaponVisual](const shared_str& bone,
        const ALife::EWeaponAddonStatus status, const CSE_ALifeItemWeapon::EWeaponAddonState flag)
    {
        auto bone_id = pWeaponVisual->LL_BoneID(bone);
        if (bone_id == BI_NONE)
            return;

        switch (status)
        {
        case ALife::eAddonAttachable:
            if (0 != (m_flagsAddOnState & flag))
            {
                if (!pWeaponVisual->LL_GetBoneVisible(bone_id))
                    pWeaponVisual->LL_SetBoneVisible(bone_id, TRUE, TRUE);
                break;
            }
            [[fallthrough]];

        case ALife::eAddonDisabled:
            if (pWeaponVisual->LL_GetBoneVisible(bone_id))
                pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
            break;
        }
    };

    checkBone(wpn_scope, scope_status, CSE_ALifeItemWeapon::eWeaponAddonScope);
    checkBone(wpn_silencer, silencer_status, CSE_ALifeItemWeapon::eWeaponAddonSilencer);
    checkBone(wpn_grenade_launcher, grenade_launcher_status, CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher);
    checkBone(
        wpn_grenade_launcher_soc, grenade_launcher_status, CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher);

    pWeaponVisual->CalculateBones_Invalidate();
    pWeaponVisual->CalculateBones(TRUE);
}

float CWeapon::CurrentZoomFactor()
{
    return IsScopeAttached() ? m_zoom_params.m_fScopeZoomFactor : m_zoom_params.m_fIronSightZoomFactor;
};
void GetZoomData(const float scope_factor, float& delta, float& min_zoom_factor);
void CWeapon::OnZoomIn()
{
    m_zoom_params.m_bIsZoomModeNow = true;
    if (m_zoom_params.m_bUseDynamicZoom)
        SetZoomFactor(m_fRTZoomFactor);
    else
        m_zoom_params.m_fCurrentZoomFactor = CurrentZoomFactor();

    // Отключаем инерцию (Заменено GetInertionFactor())
    // EnableHudInertion(FALSE);

    if (m_weapon_def->zoom_dof && !IsScopeAttached())
        GamePersistent().SetEffectorDOF(*m_weapon_def->zoom_dof);

    if (GetHUDmode())
        GamePersistent().SetPickableEffectorDOF(true);

    if (m_zoom_params.m_sUseBinocularVision.size() && IsScopeAttached() && nullptr == m_zoom_params.m_pVision)
        m_zoom_params.m_pVision = xr_new<CBinocularsVision>(m_zoom_params.m_sUseBinocularVision /*"wpn_binoc"*/);

    if (m_zoom_params.m_sUseZoomPostprocess.size() && IsScopeAttached())
    {
        CActor* pA = smart_cast<CActor*>(H_Parent());
        if (pA)
        {
            if (nullptr == m_zoom_params.m_pNight_vision)
            {
                m_zoom_params.m_pNight_vision =
                    xr_new<CNightVisionEffector>(m_zoom_params.m_sUseZoomPostprocess /*"device_torch"*/);
            }
        }
    }
}

void CWeapon::OnZoomOut()
{
    if (IsZoomed())
        m_fRTZoomFactor = GetZoomFactor(); // store current
    m_zoom_params.m_bIsZoomModeNow = false;
    ResetScopeDofRadius();
    m_zoom_params.m_fCurrentZoomFactor = g_fov;

    // Включаем инерцию (также заменено  GetInertionFactor())
    // EnableHudInertion	(TRUE);

    GamePersistent().RestoreEffectorDOF();

    if (GetHUDmode())
        GamePersistent().SetPickableEffectorDOF(false);

    ResetSubStateTime();

    xr_delete(m_zoom_params.m_pVision);
    if (m_zoom_params.m_pNight_vision)
    {
        m_zoom_params.m_pNight_vision->Stop(100000.0f, false);
        xr_delete(m_zoom_params.m_pNight_vision);
    }
}

CUIWindow* CWeapon::ZoomTexture()
{
    if (UseScopeTexture())
        return m_UIScope;
    else
        return nullptr;
}

void CWeapon::UpdateScopeDofRadius()
{
    const bool shouldPublish = g_pGameLevel && m_pInventory && m_pInventory->ActiveItem() == this &&
        H_Parent() == Level().CurrentViewEntity() && IsZoomed() && ZoomTexture() && !IsRotatingToZoom() &&
        m_weapon_def->zoom_dof;
    if (!shouldPublish)
    {
        ResetScopeDofRadius();
        return;
    }

    if (!g_pGamePersistent)
        return;

    const float radius = psActorFlags.test(AF_OPEN_SCOPES) ? 2.f : 1.f;
    if (scopeDofPublisher != this || GamePersistent().GetScopeDofRadius() != radius)
        GamePersistent().SetScopeDofRadius(radius);
    scopeDofPublisher = this;
}

void CWeapon::ResetScopeDofRadius()
{
    if (scopeDofPublisher != this)
        return;

    scopeDofPublisher = nullptr;
    if (g_pGamePersistent && GamePersistent().GetScopeDofRadius() != 0.f)
        GamePersistent().SetScopeDofRadius(0.f);
}

void CWeapon::SwitchState(u32 S)
{
    if (bDebug)
    {
        Msg("---Server is going to send GE_WPN_STATE_CHANGE to [%d], weapon_section[%s], parent[%s]", S,
            cNameSect().c_str(), H_Parent() ? H_Parent()->cName().c_str() : "NULL Parent");
    }

    SetNextState(S);
    if (!CHudItem::object().getDestroy() && m_pInventory)
    {
        // !!! Just single entry for given state !!!
        NET_Packet P;
        CHudItem::object().u_EventGen(P, GE_WPN_STATE_CHANGE, CHudItem::object().ID());
        P.w_u8(u8(S));
        P.w_u8(u8(m_sub_state));
        P.w_u8(m_ammoType);
        P.w_u8(u8(iAmmoElapsed & 0xff));
        P.w_u8(m_set_next_ammoType_on_reload);
        CHudItem::object().u_EventSend(P);
    }
}

void CWeapon::OnMagazineEmpty() { VERIFY((u32)iAmmoElapsed == m_magazine.size()); }
void CWeapon::reinit()
{
    CShootingObject::reinit();
    CHudItemObject::reinit();
}

void CWeapon::reload(LPCSTR section)
{
    CShootingObject::reload(section);
    CHudItemObject::reload(section);

    m_strapped_mode = false;
}

void CWeapon::create_physic_shell() { CPhysicsShellHolder::create_physic_shell(); }
bool CWeapon::ActivationSpeedOverriden(Fvector& dest, bool clear_override)
{
    if (m_activation_speed_is_overriden)
    {
        dest = m_overriden_activation_speed;
        if (clear_override)
        {
            m_activation_speed_is_overriden = false;
            Fvector unused;
            inherited::ActivationSpeedOverriden(unused, true);
        }

        return true;
    }

    return inherited::ActivationSpeedOverriden(dest, clear_override);
}

void CWeapon::SetActivationSpeedOverride(Fvector const& speed)
{
    m_overriden_activation_speed = speed;
    m_activation_speed_is_overriden = true;
}

bool CWeapon::HasActivationSpeedOverride() const
{
    return m_activation_speed_is_overriden || inherited::HasActivationSpeedOverride();
}

void CWeapon::activate_physic_shell()
{
    UpdateXForm();
    CPhysicsShellHolder::activate_physic_shell();
}

void CWeapon::setup_physic_shell() { CPhysicsShellHolder::setup_physic_shell(); }
int g_iWeaponRemove = 1;

bool CWeapon::NeedToDestroyObject() const
{
    return false;
}

ALife::_TIME_ID CWeapon::TimePassedAfterIndependant() const
{
    if (!H_Parent() && m_dwWeaponIndependencyTime != 0)
        return Level().timeServer() - m_dwWeaponIndependencyTime;
    else
        return 0;
}

bool CWeapon::can_kill() const
{
    if (GetSuitableAmmoTotal(true) || m_ammoTypes.empty())
        return true;

    return false;
}

CInventoryItem* CWeapon::can_kill(CInventory* inventory) const
{
    if (GetAmmoElapsed() || m_ammoTypes.empty())
        return (const_cast<CWeapon*>(this));

    for (CInventoryItem* inventory_item : inventory->m_all)
    {
        xr_vector<shared_str>::const_iterator i =
            std::find(m_ammoTypes.begin(), m_ammoTypes.end(), inventory_item->object().cNameSect());
        if (i != m_ammoTypes.end())
            return (inventory_item);
    }

    return (nullptr);
}

const CInventoryItem* CWeapon::can_kill(const xr_vector<const CGameObject*>& items) const
{
    if (m_ammoTypes.empty())
        return (this);

    xr_vector<const CGameObject*>::const_iterator I = items.begin();
    xr_vector<const CGameObject*>::const_iterator E = items.end();
    for (; I != E; ++I)
    {
        const CInventoryItem* inventory_item = smart_cast<const CInventoryItem*>(*I);
        if (!inventory_item)
            continue;

        xr_vector<shared_str>::const_iterator i =
            std::find(m_ammoTypes.begin(), m_ammoTypes.end(), inventory_item->object().cNameSect());
        if (i != m_ammoTypes.end())
            return (inventory_item);
    }

    return (nullptr);
}

bool CWeapon::ready_to_kill() const
{
	//Alundaio
    const auto io = smart_cast<const CInventoryOwner*>(H_Parent());
	if (!io)
		return false;

	if (!io->inventory().ActiveItem() || io->inventory().ActiveItem()->object().ID() != ID())
		return false;
	//-Alundaio
    return (
        !IsMisfire() && ((GetState() == eIdle) || (GetState() == eFire) || (GetState() == eFire2)) && GetAmmoElapsed());
}

void CWeapon::UpdateHudAdditonal(Fmatrix& trans)
{
    CActor* pActor = smart_cast<CActor*>(H_Parent());
    if (!pActor)
        return;

    if ((IsZoomed() && m_zoom_params.m_fZoomRotationFactor <= 1.f) ||
        (!IsZoomed() && m_zoom_params.m_fZoomRotationFactor > 0.f))
    {
        u8 idx = GetCurrentHudOffsetIdx();

        attachable_hud_item* hi = HudItemData();
        R_ASSERT(hi);
        Fvector curr_offs, curr_rot;
        curr_offs = hi->m_measures.m_hands_offset[0][idx]; // pos,aim
        curr_rot = hi->m_measures.m_hands_offset[1][idx]; // rot,aim
        curr_offs.mul(m_zoom_params.m_fZoomRotationFactor);
        curr_rot.mul(m_zoom_params.m_fZoomRotationFactor);

        Fmatrix hud_rotation;
        hud_rotation.identity();
        hud_rotation.rotateX(curr_rot.x);

        Fmatrix hud_rotation_y;
        hud_rotation_y.identity();
        hud_rotation_y.rotateY(curr_rot.y);
        hud_rotation.mulA_43(hud_rotation_y);

        hud_rotation_y.identity();
        hud_rotation_y.rotateZ(curr_rot.z);
        hud_rotation.mulA_43(hud_rotation_y);

        hud_rotation.translate_over(curr_offs);
        trans.mulB_43(hud_rotation);

        // Aiming runs at the weapon's configured rotate time. Scaling it by the item's control
        // inertion is part of the Dead Air 1.0 weapon slowdown, which is not applied here.
        const float zoomDirection = pActor->IsZoomAimingMode() ? 1.f : -1.f;
        m_zoom_params.m_fZoomRotationFactor += zoomDirection * Device.fTimeDelta / m_weapon_def->zoom_time;

        clamp(m_zoom_params.m_fZoomRotationFactor, 0.f, 1.f);
    }
}

void CWeapon::SetAmmoElapsed(int ammo_count)
{
    iAmmoElapsed = ammo_count;

    u32 uAmmo = u32(iAmmoElapsed);

    if (uAmmo != m_magazine.size())
    {
        if (uAmmo > m_magazine.size())
        {
            CCartridge l_cartridge;
            l_cartridge.Load(m_ammoTypes[m_ammoType].c_str(), m_ammoType);
            while (uAmmo > m_magazine.size())
                m_magazine.push_back(l_cartridge);
        }
        else
        {
            while (uAmmo < m_magazine.size())
                m_magazine.pop_back();
        };
        WeightChanged();
    };
}

u32 CWeapon::ef_main_weapon_type() const
{
    VERIFY(m_ef_main_weapon_type != u32(-1));
    return (m_ef_main_weapon_type);
}

u32 CWeapon::ef_weapon_type() const
{
    VERIFY(m_ef_weapon_type != u32(-1));
    return (m_ef_weapon_type);
}

bool CWeapon::IsNecessaryItem(const shared_str& item_sect)
{
    return (std::find(m_ammoTypes.begin(), m_ammoTypes.end(), item_sect) != m_ammoTypes.end());
}

void CWeapon::modify_holder_params(float& range, float& fov) const
{
    if (!m_optic)
    {
        inherited::modify_holder_params(range, fov);
        return;
    }
    range *= m_optic->holder_range.value_or(m_def->holder_range) + m_fit.holder_range_change;
    fov *= m_optic->holder_fov.value_or(m_def->holder_fov) + m_fit.holder_fov_change;
}

bool CWeapon::render_item_ui_query()
{
    bool b_is_active_item = (m_pInventory->ActiveItem() == this);
    bool res = b_is_active_item && IsZoomed() && ZoomHideCrosshair() && ZoomTexture() && !IsRotatingToZoom();
    return res;
}

void CWeapon::render_item_ui()
{
    if (m_zoom_params.m_pVision)
        m_zoom_params.m_pVision->Draw();

    ZoomTexture()->Update();
    ZoomTexture()->Draw();
}

bool CWeapon::unlimited_ammo()
{
    CInventoryOwner* owner = inventory_owner();
    return owner && owner->unlimited_ammo() && m_DefaultCartridge.m_flags.test(CCartridge::cfCanBeUnlimited);
}

float CWeapon::GetMagazineWeight(const decltype(CWeapon::m_magazine)& mag) const
{
    float res = 0;
    const char* last_type = nullptr;
    float last_ammo_weight = 0;
    for (auto& c : mag)
    {
        // Usually ammos in mag have same type, use this fact to improve performance
        if (last_type != c.m_ammoSect.c_str())
        {
            last_type = c.m_ammoSect.c_str();
            last_ammo_weight = c.Weight();
        }
        res += last_ammo_weight;
    }
    return res;
}

float CWeapon::Weight() const
{
    float res = CInventoryItemObject::Weight();
    if (IsGrenadeLauncherAttached() && GetGrenadeLauncherName().size())
    {
        res += item_defs()[GetGrenadeLauncherName()].weight;
    }
    if (IsScopeAttached() && GetScopeName().size())
    {
        res += item_defs()[GetScopeName()].weight;
    }
    if (IsSilencerAttached() && GetSilencerName().size())
    {
        res += item_defs()[GetSilencerName()].weight;
    }
    res += GetMagazineWeight(m_magazine);

    return res;
}

bool CWeapon::show_crosshair() { return !IsPending() && (!IsZoomed() || !ZoomHideCrosshair()); }
bool CWeapon::show_indicators()
{
    return !(IsZoomed() && ZoomTexture() && !psActorFlags.test(AF_OPEN_SCOPES));
}
float CWeapon::GetConditionToShow() const
{
    return (GetCondition()); // powf(GetCondition(),4.0f));
}

BOOL CWeapon::ParentIsActor()
{
    IGameObject* O = H_Parent();
    if (!O)
        return FALSE;

    CEntityAlive* EA = smart_cast<CEntityAlive*>(O);
    if (!EA)
        return FALSE;

    return EA->cast_actor() != nullptr;
}

void CWeapon::OnStateSwitch(u32 S, u32 oldState)
{
    inherited::OnStateSwitch(S, oldState);
    m_ammo_revision = 0;

    if (S == eReload)
    {
        CActor* current_actor = smart_cast<CActor*>(H_Parent());
        if (current_actor && H_Parent() == Level().CurrentEntity())
        {
            const Fvector4& reloadDof = iAmmoElapsed == 0 ? m_weapon_def->empty_reload_dof : m_weapon_def->reload_dof;
            if (!fsimilar(reloadDof.w, -1.0f))
                current_actor->Cameras().AddCamEffector(xr_new<CEffectorDOF>(reloadDof));
        }
    }
}

void CWeapon::OnAnimationEnd(u32 state) { inherited::OnAnimationEnd(state); }
u8 CWeapon::GetCurrentHudOffsetIdx()
{
    CActor* pActor = smart_cast<CActor*>(H_Parent());
    if (!pActor)
        return 0;

    bool b_aiming = ((IsZoomed() && m_zoom_params.m_fZoomRotationFactor <= 1.f) ||
        (!IsZoomed() && m_zoom_params.m_fZoomRotationFactor > 0.f));

    if (!b_aiming)
        return 0;
    else
        return 1;
}

void CWeapon::render_hud_mode() { RenderLight(); }

float CWeapon::GetHudFov()
{
    if (m_weapon_def->hud_fov > 0.f)
        m_nearwall_last_hud_fov = m_weapon_def->hud_fov / _max(Device.fFOV, 1.f);
    else if (ParentIsActor() && Level().CurrentViewEntity() == H_Parent())
    {
        const WeaponDef::NearWall& wall = m_weapon_def->near_wall;
        float distance = HUD().GetCurrentRayQuery().range;
        clamp(distance, wall.nearest, wall.farthest);

        // A weapon that goes back and turns in front of a wall keeps its field of view: one answer to the wall.
        const attachable_hud_item* hud_item = HudItemData();
        const bool narrows = !hud_item || !hud_item->m_obstacle.serves(*this);

        float distance_factor = 1.0f;
        const float distance_span = wall.farthest - wall.nearest;
        if (narrows && !fis_zero(distance_span))
            distance_factor = (distance - wall.nearest) / distance_span;

        const float base_fov = _max(0.0f, psHUD_FOV_def + m_weapon_def->hud_fov_change);
        const float target_fov = wall.hud_fov + distance_factor * (base_fov - wall.hud_fov);
        const float interpolation = clampr(wall.speed * Device.fTimeDelta, 0.0f, 1.0f);
        m_nearwall_last_hud_fov =
            m_nearwall_last_hud_fov * (1.0f - interpolation) + target_fov * interpolation;
    }

    // Per-item multiplier, hip -> aimed along the zoom rotation (Gunslinger's
    // hud_fov_factor 0.9 -> hud_fov_zoom_factor 0.29 is how the PDA screen becomes
    // readable at the face: ~3.1x linear magnification). Both default to 1.0, so every
    // item without the keys is bit-exact stock.
    const float aimed = clampr(m_zoom_params.m_fZoomRotationFactor, 0.0f, 1.0f);
    const float k = m_weapon_def->hud_fov_factor +
        (m_weapon_def->zoomed_hud_fov_factor - m_weapon_def->hud_fov_factor) * aimed;
    return m_nearwall_last_hud_fov * k;
}

bool CWeapon::MovingAnimAllowedNow() { return !IsZoomed(); }
bool CWeapon::IsHudModeNow() { return (HudItemData() != nullptr); }
void CWeapon::ZoomInc()
{
    if (!IsScopeAttached())
        return;
    if (!m_zoom_params.m_bUseDynamicZoom)
        return;
    float delta, min_zoom_factor;
    GetZoomData(m_zoom_params.m_fScopeZoomFactor, delta, min_zoom_factor);

    float f = GetZoomFactor() - delta;
    clamp(f, m_zoom_params.m_fScopeZoomFactor, min_zoom_factor);
    SetZoomFactor(f);
}

void CWeapon::ZoomDec()
{
    if (!IsScopeAttached())
        return;
    if (!m_zoom_params.m_bUseDynamicZoom)
        return;
    float delta, min_zoom_factor;
    GetZoomData(m_zoom_params.m_fScopeZoomFactor, delta, min_zoom_factor);

    float f = GetZoomFactor() + delta;
    clamp(f, m_zoom_params.m_fScopeZoomFactor, min_zoom_factor);
    SetZoomFactor(f);
}
u32 CWeapon::Cost() const
{
    u32 res = CInventoryItem::Cost();
    if (IsGrenadeLauncherAttached() && GetGrenadeLauncherName().size())
    {
        res += item_defs()[GetGrenadeLauncherName()].cost;
    }
    if (IsScopeAttached() && GetScopeName().size())
    {
        res += item_defs()[GetScopeName()].cost;
    }
    if (IsSilencerAttached() && GetSilencerName().size())
    {
        res += item_defs()[GetSilencerName()].cost;
    }

    if (iAmmoElapsed)
    {
        float w = pSettings->r_float(m_ammoTypes[m_ammoType].c_str(), "cost");
        float bs = pSettings->r_float(m_ammoTypes[m_ammoType].c_str(), "box_size");

        res += iFloor(w * (iAmmoElapsed / bs));
    }
    return res;
}
