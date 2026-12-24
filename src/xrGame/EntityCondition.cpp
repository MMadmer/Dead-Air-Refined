#include "StdAfx.h"
#include "EntityCondition.h"
#include "InventoryOwner.h"
#include "CustomOutfit.h"
#include "Inventory.h"
#include "Level.h"
#include "game_cl_base.h"
#include "entity_alive.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/Kinematics.h"
#include "Common/object_broker.h"
#include "ActorHelmet.h"
#include "ActorBackpack.h"

CEntityCondition::CEntityCondition(CEntityAlive* object) : m_object(object)
{
    VERIFY(object);
}

void CEntityCondition::ClearWounds() { m_body.wounds.clear(); }

void CEntityCondition::LoadCondition(LPCSTR entity_section)
{
    LPCSTR section = READ_IF_EXISTS(pSettings, r_string, entity_section, "condition_sect", entity_section);

    vitals::Rates& rates = m_body.rates;
    rates.radiation = pSettings->r_float(section, "radiation_v");
    rates.radiation_harm = pSettings->r_float(section, "radiation_health_v");
    rates.morale = pSettings->r_float(section, "morale_v");
    rates.psy_health = pSettings->r_float(section, "psy_health_v");
    rates.bleeding = pSettings->r_float(section, "bleeding_v");
    rates.wounds = pSettings->r_float(section, "wound_incarnation_v");
    rates.health = pSettings->read_if_exists<float>(section, "health_restore_v", 0.0f);

    m_nature.least_wound = pSettings->r_float(section, "min_wound_size");
    m_fHealthHitPart = pSettings->r_float(section, "health_hit_part");
    m_fPowerHitPart = pSettings->r_float(section, "power_hit_part");

    m_use_limping_state = !!(READ_IF_EXISTS(pSettings, r_bool, section, "use_limping_state", FALSE));
    m_limping_threshold = READ_IF_EXISTS(pSettings, r_float, section, "limping_threshold", .5f);

    LoadTwoHitsDeathParams(section);
}

void CEntityCondition::LoadTwoHitsDeathParams(LPCSTR section)
{
    m_nature.outlives_from = pSettings->read_if_exists<float>(section, "killing_hit_treshold", 0.0f);
    m_nature.last_chance = pSettings->read_if_exists<float>(section, "last_chance_health", 0.0f);
    m_nature.spared_for = pSettings->read_if_exists<float>(section, "invulnerable_time", 0.0f) / 1000.f;
}

void CEntityCondition::reinit()
{
    m_iLastTimeCalled = 0;
    m_bTimeValid = false;

    // Whole again; what medicines and scripts made of its rates stays.
    m_body = {.rates = m_body.rates, .boosters = m_body.boosters, .spared_until = m_body.spared_until};

    m_fHealthLost = 0.f;
    m_pWho = nullptr;
}

void CEntityCondition::ChangeHealth(const float value)
{
    VERIFY(_valid(value));
    m_body.change_health(value, CanBeHarmed());
}

void CEntityCondition::ChangePower(const float value) { m_body.pending.power += value; }
void CEntityCondition::ChangeRadiation(const float value) { m_body.pending.radiation += value; }
void CEntityCondition::ChangePsyHealth(const float value) { m_body.pending.psy_health += value; }
void CEntityCondition::ChangeEntityMorale(const float value) { m_body.pending.morale += value; }
void CEntityCondition::ChangeBleeding(const float percent) { m_body.close_wounds(percent, m_nature.least_wound); }

void CEntityCondition::UpdateWounds()
{
    //убрать все зашившие раны из списка
    std::erase_if(m_body.wounds, [](const CWound& wound) { return wound.GetDestroy(); });
}

CWound* CEntityCondition::WoundOf(const u16 bone)
{
    const auto found = std::ranges::find(m_body.wounds, bone, &CWound::GetBoneNum);
    return found == m_body.wounds.end() ? nullptr : &*found;
}

void CEntityCondition::UpdateConditionTime()
{
    u64 _cur_time = Level().GetGameTime();

    if (m_bTimeValid)
    {
        if (_cur_time > m_iLastTimeCalled)
        {
            float x = float(_cur_time - m_iLastTimeCalled) / 1000.0f;
            SetConditionDeltaTime(x);
        }
        else
            SetConditionDeltaTime(0.0f);
    }
    else
    {
        SetConditionDeltaTime(0.0f);
        m_bTimeValid = true;

        // Nothing before the first look at the clock counts, but for the mind.
        m_body.pending = {.psy_health = m_body.pending.psy_health};
    }

    m_iLastTimeCalled = _cur_time;
}

vitals::Around CEntityCondition::around() const { return {.now = Device.fTimeGlobal, .harmed = CanBeHarmed()}; }

//вычисление параметров с ходом игрового времени
void CEntityCondition::UpdateCondition() { vitals::pass(m_body, m_body.rates, m_nature, around(), m_fDeltaTime); }

void CEntityCondition::HitOutfitEffect(combat::Load& load, bool wears)
{
    CInventoryOwner* pInvOwner = smart_cast<CInventoryOwner*>(m_object);
    if (!pInvOwner)
        return;

    const auto meet = [&](auto* worn)
    {
        if (!worn)
            return;
        const float power = load.power;
        if (combat::through_worn(load, worn->ArmourAgainst(load.type, load.bone)) && wears)
            worn->Hit(power, load.type);
    };
    meet(pInvOwner->GetOutfit());
    meet(smart_cast<CHelmet*>(pInvOwner->inventory().ItemFromSlot(HELMET_SLOT)));

    if (bDebug)
    {
        Msg("new_hit_power = %.3f  hit_type = %s  ap = %.3f", load.power, ALife::g_cafHitType2String(load.type),
            load.piercing);
    }
}

combat::Harm CEntityCondition::HarmOf(const combat::Load& load) const
{
    const combat::HitKind& kind = combat::hit_kind(load.type);
    R_ASSERT2(kind.harm != combat::HitKind::Unknown, "unknown hit type");
    return combat::harm(load,
        {
            .immunity = GetHitImmunity(kind.immunity) - m_body.boosters.immunity[kind.boosters],
            .dampening = m_body.boosters.dampening[kind.boosters],
            .health_share = m_fHealthHitPart,
            .bone_share = m_fHitBoneScale,
        });
}

float CEntityCondition::HitPowerEffect(float power_loss)
{
    CInventoryOwner* pInvOwner = smart_cast<CInventoryOwner*>(m_object);
    if (!pInvOwner)
        return power_loss;

    const CCustomOutfit* outfit = pInvOwner->GetOutfit();
    const CHelmet* helmet = smart_cast<CHelmet*>(pInvOwner->inventory().ItemFromSlot(HELMET_SLOT));
    const CBackpack* backpack = pInvOwner->GetBackpack();

    float equipmentFactor = outfit ? outfit->GetPowerLoss() : 0.5f;
    if (helmet)
        equipmentFactor *= helmet->m_fPowerLoss;
    if (backpack)
        equipmentFactor *= backpack->m_fPowerLoss;

    return power_loss * equipmentFactor;
}

CWound* CEntityCondition::AddWound(float hit_power, ALife::EHitType hit_type, u16 element)
{
    CWound* wound = WoundOf(element);
    if (!wound)
        wound = &m_body.wounds.emplace_back(element);
    wound->AddHit(hit_power * ::Random.randF(0.5f, 1.5f), hit_type);
    return wound;
}

CWound* CEntityCondition::ConditionHit(SHit* pHDS)
{
    //кто нанес последний хит
    m_pWho = pHDS->who;

    bool const is_special_hit_2_self = (pHDS->who == m_object) && (pHDS->boneID == BI_NONE);

    combat::Load load{pHDS->damage(), pHDS->armor_piercing, pHDS->hit_type, pHDS->boneID, pHDS->add_wound};
    HitOutfitEffect(load, true);
    const combat::Harm harm = HarmOf(load);

    const auto kind = combat::hit_kind(load.type).harm;
    if (kind == combat::HitKind::Radiation)
    {
        m_body.pending.radiation += harm.power;
        return nullptr;
    }
    if (kind == combat::HitKind::Mind)
        ChangePsyHealth(-harm.power);
    m_fHealthLost = harm.health;
    m_body.pending.health -= CanBeHarmed() ? m_fHealthLost : 0;
    m_body.pending.power -= harm.power * m_fPowerHitPart;

    if (bDebug && !is_special_hit_2_self)
    {
        Msg("%s hitted in %s with %f[%f]", m_object->Name(),
            smart_cast<IKinematics*>(m_object->Visual())->LL_BoneName_dbg(pHDS->boneID), m_fHealthLost * 100.0f,
            pHDS->damage());
    }
    //раны добавляются только живому
    if (harm.wounds && GetHealth() > 0)
    {
        return AddWound(harm.power * m_fWoundBoneScale, pHDS->hit_type, pHDS->boneID);
    }
    else
    {
        return nullptr;
    }
}

bool CEntityCondition::IsLimping() const
{
    if (!m_use_limping_state)
        return false;
    return m_body.power * m_body.health <= m_limping_threshold;
}

void CEntityCondition::save(NET_Packet& output_packet)
{
    u8 is_alive = (GetHealth() > 0.f) ? 1 : 0;

    output_packet.w_u8(is_alive);
    if (is_alive)
    {
        save_data(m_body.power, output_packet);
        save_data(m_body.radiation, output_packet);
        save_data(m_body.morale, output_packet);
        save_data(m_body.psy_health, output_packet);

        output_packet.w_u8((u8)m_body.wounds.size());
        for (const CWound& wound : m_body.wounds)
            wound.save(output_packet);
    }
}

void CEntityCondition::load(IReader& input_packet)
{
    m_bTimeValid = false;

    u8 is_alive = input_packet.r_u8();
    if (is_alive)
    {
        load_data(m_body.power, input_packet);
        load_data(m_body.radiation, input_packet);
        load_data(m_body.morale, input_packet);
        load_data(m_body.psy_health, input_packet);

        m_body.wounds.assign(input_packet.r_u8(), CWound(BI_NONE));
        for (CWound& wound : m_body.wounds)
            wound.load(input_packet);
    }
}

IGameObject* CEntityCondition::GetWhoHitLastTime() { return m_pWho.lost() ? m_object : m_pWho.get(); }

u16 CEntityCondition::GetWhoHitLastTimeID()
{
    const IGameObject* who = GetWhoHitLastTime();
    return who ? who->ID() : 0;
}

bool CEntityCondition::ApplyInfluence(const SMedicineInfluenceValues& V, const shared_str& /*sect*/)
{
    vitals::take(m_body, V, 1.f, m_nature.least_wound, CanBeHarmed());
    return true;
}

bool CEntityCondition::ApplyBooster(const SBooster& B, const shared_str& sect) { return true; }
void SMedicineInfluenceValues::Load(const shared_str& sect)
{
    fHealth = pSettings->r_float(sect.c_str(), "eat_health");
    fPower = pSettings->r_float(sect.c_str(), "eat_power");
    fSatiety = pSettings->r_float(sect.c_str(), "eat_satiety");
    fRadiation = pSettings->r_float(sect.c_str(), "eat_radiation");
    fWoundsHeal = pSettings->r_float(sect.c_str(), "wounds_heal_perc");
    clamp(fWoundsHeal, 0.f, 1.f);
    fMaxPowerUp = READ_IF_EXISTS(pSettings, r_float, sect.c_str(), "eat_max_power", 0.0f);
    fAlcohol = READ_IF_EXISTS(pSettings, r_float, sect.c_str(), "eat_alcohol", 0.0f);
    fTimeTotal = READ_IF_EXISTS(pSettings, r_float, sect.c_str(), "apply_time_sec", -1.0f);
}

void SBooster::Load(const shared_str& sect, EBoostParams type)
{
    fBoostTime = pSettings->r_float(sect.c_str(), "boost_time");
    m_type = type;
    switch (type)
    {
    case eBoostHpRestore: fBoostValue = pSettings->r_float(sect.c_str(), "boost_health_restore"); break;
    case eBoostPowerRestore: fBoostValue = pSettings->r_float(sect.c_str(), "boost_power_restore"); break;
    case eBoostRadiationRestore: fBoostValue = pSettings->r_float(sect.c_str(), "boost_radiation_restore"); break;
    case eBoostBleedingRestore: fBoostValue = pSettings->r_float(sect.c_str(), "boost_bleeding_restore"); break;
    case eBoostMaxWeight: fBoostValue = pSettings->r_float(sect.c_str(), "boost_max_weight"); break;
    case eBoostBurnImmunity: fBoostValue = pSettings->r_float(sect.c_str(), "boost_burn_immunity"); break;
    case eBoostShockImmunity: fBoostValue = pSettings->r_float(sect.c_str(), "boost_shock_immunity"); break;
    case eBoostRadiationImmunity: fBoostValue = pSettings->r_float(sect.c_str(), "boost_radiation_immunity"); break;
    case eBoostTelepaticImmunity: fBoostValue = pSettings->r_float(sect.c_str(), "boost_telepat_immunity"); break;
    case eBoostChemicalBurnImmunity: fBoostValue = pSettings->r_float(sect.c_str(), "boost_chemburn_immunity"); break;
    case eBoostExplImmunity: fBoostValue = pSettings->r_float(sect.c_str(), "boost_explosion_immunity"); break;
    case eBoostStrikeImmunity: fBoostValue = pSettings->r_float(sect.c_str(), "boost_strike_immunity"); break;
    case eBoostFireWoundImmunity: fBoostValue = pSettings->r_float(sect.c_str(), "boost_fire_wound_immunity"); break;
    case eBoostWoundImmunity: fBoostValue = pSettings->r_float(sect.c_str(), "boost_wound_immunity"); break;
    case eBoostRadiationProtection: fBoostValue = pSettings->r_float(sect.c_str(), "boost_radiation_protection"); break;
    case eBoostTelepaticProtection: fBoostValue = pSettings->r_float(sect.c_str(), "boost_telepat_protection"); break;
    case eBoostChemicalBurnProtection:
        fBoostValue = pSettings->r_float(sect.c_str(), "boost_chemburn_protection");
        break;
    default: NODEFAULT;
    }
}
