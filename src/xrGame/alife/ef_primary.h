////////////////////////////////////////////////////////////////////////////
//	Module 		: ef_primary.h
//	Created 	: 13.06.2003
//  Modified 	: 13.06.2003
//	Author		: Dmitriy Iassenev
//	Description : Primary function classes
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "alife/ef_base.h"
#include "xrCore/Tuning.h"

// configs\engine\evaluation.ltx
struct EvaluationRanges
{
    Fvector2 distance, personal_health, personal_morale, personal_creature_type, personal_weapon_type,
        personal_accuracy, personal_intelligence, personal_relation, personal_greed, personal_aggressiveness,
        enemy_equipment_cost, enemy_rukzak_weight, enemy_anomality, graph_point_type, personal_eye_range,
        personal_max_health, equipment_type, item_deterioration, equipment_preference, main_weapon_type,
        main_weapon_preference, item_value, weapon_ammo_count, enemy_anomaly_type, detector_type,
        enemy_distance_to_graph_point;

    void Read(const Tuning::Section& in)
    {
        in(distance, "distance", 0, 1000000);
        in(personal_health, "personal_health", 0, 1000000);
        in(personal_morale, "personal_morale", 0, 1000000);
        in(personal_creature_type, "personal_creature_type", 0, 1000000);
        in(personal_weapon_type, "personal_weapon_type", 0, 1000000);
        in(personal_accuracy, "personal_accuracy", 0, 1000000);
        in(personal_intelligence, "personal_intelligence", 0, 1000000);
        in(personal_relation, "personal_relation", 0, 1000000);
        in(personal_greed, "personal_greed", 0, 1000000);
        in(personal_aggressiveness, "personal_aggressiveness", 0, 1000000);
        in(enemy_equipment_cost, "enemy_equipment_cost", 0, 1000000);
        in(enemy_rukzak_weight, "enemy_rukzak_weight", 0, 1000000);
        in(enemy_anomality, "enemy_anomality", 0, 1000000);
        in(graph_point_type, "graph_point_type", 0, 1000000);
        in(personal_eye_range, "personal_eye_range", 0, 1000000);
        in(personal_max_health, "personal_max_health", 0, 1000000);
        in(equipment_type, "equipment_type", 1, 5);
        in(item_deterioration, "item_deterioration", 0, 1000000);
        in(equipment_preference, "equipment_preference", 0, 1000000);
        in(main_weapon_type, "main_weapon_type", 1, 4);
        in(main_weapon_preference, "main_weapon_preference", 0, 1000000);
        in(item_value, "item_value", 0, 1000000);
        in(weapon_ammo_count, "weapon_ammo_count", 0, 1000000);
        in(enemy_anomaly_type, "enemy_anomaly_type", 0, 1000000);
        in(detector_type, "detector_type", 0, 1000000);
        in(enemy_distance_to_graph_point, "enemy_distance_to_graph_point", 0, 1000000);
    }
};
inline const Tuning::Table<EvaluationRanges> g_evaluation{"engine_evaluation"};

class CEF_Storage;

class CDistanceFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CDistanceFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->distance.x;
        m_fMaxResultValue = g_evaluation->distance.y;
        xr_strcat(m_caName, "Distance");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CDistanceFunction() override {}
    float ffGetValue() override;

    u32 dwfGetDiscreteValue(u32 dwDiscretizationValue) override
    {
        float fTemp = ffGetValue();
        if (fTemp <= m_fMinResultValue)
            return (0);
        else if (fTemp >= m_fMaxResultValue)
            return (dwDiscretizationValue - 1);
        else
            return (1);
    }
};

class CPersonalHealthFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CPersonalHealthFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->personal_health.x;
        m_fMaxResultValue = g_evaluation->personal_health.y;
        xr_strcat(m_caName, "PersonalHealth");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    float ffGetValue() override;
};

class CPersonalMoraleFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CPersonalMoraleFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->personal_morale.x;
        m_fMaxResultValue = g_evaluation->personal_morale.y;
        xr_strcat(m_caName, "PersonalMorale");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CPersonalMoraleFunction() override {}
    float ffGetValue() override;
};

class CPersonalCreatureTypeFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CPersonalCreatureTypeFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->personal_creature_type.x;
        m_fMaxResultValue = g_evaluation->personal_creature_type.y;
        xr_strcat(m_caName, "PersonalCreatureType");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CPersonalCreatureTypeFunction() override {}
    float ffGetValue() override;
};

class CPersonalWeaponTypeFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CPersonalWeaponTypeFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->personal_weapon_type.x;
        m_fMaxResultValue = g_evaluation->personal_weapon_type.y;
        xr_strcat(m_caName, "PersonalWeaponType");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CPersonalWeaponTypeFunction() override {}
    u32 dwfGetWeaponType();
    float ffGetTheBestWeapon();
    float ffGetValue() override;
};

class CPersonalAccuracyFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CPersonalAccuracyFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->personal_accuracy.x;
        m_fMaxResultValue = g_evaluation->personal_accuracy.y;
        xr_strcat(m_caName, "PersonalAccuracy");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CPersonalAccuracyFunction() override {}
    float ffGetValue() override;
};

class CPersonalIntelligenceFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CPersonalIntelligenceFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->personal_intelligence.x;
        m_fMaxResultValue = g_evaluation->personal_intelligence.y;
        xr_strcat(m_caName, "PersonalIntelligence");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CPersonalIntelligenceFunction() override {}
    float ffGetValue() override;
};

class CPersonalRelationFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CPersonalRelationFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->personal_relation.x;
        m_fMaxResultValue = g_evaluation->personal_relation.y;
        xr_strcat(m_caName, "PersonalRelation");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CPersonalRelationFunction() override {}
    float ffGetValue() override;
};

class CPersonalGreedFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CPersonalGreedFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->personal_greed.x;
        m_fMaxResultValue = g_evaluation->personal_greed.y;
        xr_strcat(m_caName, "PersonalGreed");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CPersonalGreedFunction() override {}
    float ffGetValue() override;
};

class CPersonalAggressivenessFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CPersonalAggressivenessFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->personal_aggressiveness.x;
        m_fMaxResultValue = g_evaluation->personal_aggressiveness.y;
        xr_strcat(m_caName, "PersonalAggressiveness");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CPersonalAggressivenessFunction() override {}
    float ffGetValue() override;
};

class CEnemyEquipmentCostFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CEnemyEquipmentCostFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->enemy_equipment_cost.x;
        m_fMaxResultValue = g_evaluation->enemy_equipment_cost.y;
        xr_strcat(m_caName, "EnemyEquipmentCost");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CEnemyEquipmentCostFunction() override {}
    float ffGetValue() override;
};

class CEnemyRukzakWeightFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CEnemyRukzakWeightFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->enemy_rukzak_weight.x;
        m_fMaxResultValue = g_evaluation->enemy_rukzak_weight.y;
        xr_strcat(m_caName, "EnemyRukzakWeight");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CEnemyRukzakWeightFunction() override {}
    float ffGetValue() override;
};

class CEnemyAnomalityFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CEnemyAnomalityFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->enemy_anomality.x;
        m_fMaxResultValue = g_evaluation->enemy_anomality.y;
        xr_strcat(m_caName, "EnemyAnomality");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CEnemyAnomalityFunction() override {}
    float ffGetValue() override;
};

class CGraphPointType0 : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CGraphPointType0(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->graph_point_type.x;
        m_fMaxResultValue = g_evaluation->graph_point_type.y;
        xr_strcat(m_caName, "GraphPointType0");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CGraphPointType0() override {}
    float ffGetValue() override;
};

class CPersonalEyeRange : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CPersonalEyeRange(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->personal_eye_range.x;
        m_fMaxResultValue = g_evaluation->personal_eye_range.y;
        xr_strcat(m_caName, "PersonalEyeRange");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CPersonalEyeRange() override {}
    float ffGetValue() override;
};

class CPersonalMaxHealth : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CPersonalMaxHealth(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->personal_max_health.x;
        m_fMaxResultValue = g_evaluation->personal_max_health.y;
        xr_strcat(m_caName, "PersonalMaxHealth");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CPersonalMaxHealth() override {}
    float ffGetValue() override;
    u32 dwfGetDiscreteValue(u32 dwDiscretizationValue = 1) override;
};

class CEquipmentType : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CEquipmentType(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->equipment_type.x;
        m_fMaxResultValue = g_evaluation->equipment_type.y;
        xr_strcat(m_caName, "EquipmentType");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CEquipmentType() override {}
    float ffGetValue() override;
};

class CItemDeterioration : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CItemDeterioration(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->item_deterioration.x;
        m_fMaxResultValue = g_evaluation->item_deterioration.y;
        xr_strcat(m_caName, "ItemDeterioration");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CItemDeterioration() override {}
    float ffGetValue() override;
};

class CEquipmentPreference : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CEquipmentPreference(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->equipment_preference.x;
        m_fMaxResultValue = g_evaluation->equipment_preference.y;
        xr_strcat(m_caName, "EquipmentPreference");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CEquipmentPreference() override {}
    float ffGetValue() override;
};

class CMainWeaponType : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CMainWeaponType(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->main_weapon_type.x;
        m_fMaxResultValue = g_evaluation->main_weapon_type.y;
        xr_strcat(m_caName, "MainWeaponType");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CMainWeaponType() override {}
    float ffGetValue() override;
};

class CMainWeaponPreference : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CMainWeaponPreference(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->main_weapon_preference.x;
        m_fMaxResultValue = g_evaluation->main_weapon_preference.y;
        xr_strcat(m_caName, "MainWeaponPreference");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CMainWeaponPreference() override {}
    float ffGetValue() override;
};

class CItemValue : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CItemValue(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->item_value.x;
        m_fMaxResultValue = g_evaluation->item_value.y;
        xr_strcat(m_caName, "ItemValue");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CItemValue() override {}
    float ffGetValue() override;
};

class CWeaponAmmoCount : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CWeaponAmmoCount(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->weapon_ammo_count.x;
        m_fMaxResultValue = g_evaluation->weapon_ammo_count.y;
        xr_strcat(m_caName, "WeaponAmmoCount");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CWeaponAmmoCount() override {}
    float ffGetValue() override;
    u32 dwfGetDiscreteValue(u32 dwDiscretizationValue = 1) override;
};

class CEnemyAnomalyType : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CEnemyAnomalyType(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->enemy_anomaly_type.x;
        m_fMaxResultValue = g_evaluation->enemy_anomaly_type.y;
        xr_strcat(m_caName, "EnemyAnomalyType");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CEnemyAnomalyType() override {}
    float ffGetValue() override;
};

class CDetectorType : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CDetectorType(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->detector_type.x;
        m_fMaxResultValue = g_evaluation->detector_type.y;
        xr_strcat(m_caName, "DetectorType");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CDetectorType() override {}
    float ffGetValue() override;
};

class CEnemyDistanceToGraphPoint : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CEnemyDistanceToGraphPoint(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = g_evaluation->enemy_distance_to_graph_point.x;
        m_fMaxResultValue = g_evaluation->enemy_distance_to_graph_point.y;
        xr_strcat(m_caName, "EnemyDistanceToGraphPoint");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CEnemyDistanceToGraphPoint() override {}
    float ffGetValue() override;
};
