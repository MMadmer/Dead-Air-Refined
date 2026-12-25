////////////////////////////////////////////////////////////////////////////
//	Module 		: ef_primary.h
//	Created 	: 13.06.2003
//  Modified 	: 13.06.2003
//	Author		: Dmitriy Iassenev
//	Description : Primary function classes
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "alife/ef_base.h"

class CEF_Storage;

class CDistanceFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CDistanceFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = 3.0;
        m_fMaxResultValue = 20.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 100.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 100.0;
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
        m_fMinResultValue = 1.0;
        m_fMaxResultValue = 21.0;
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
        m_fMinResultValue = 1.0;
        m_fMaxResultValue = 12.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 100.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 100.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 100.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 100.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 100.0;
        xr_strcat(m_caName, "PersonalAggressiveness");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CPersonalAggressivenessFunction() override {}
    float ffGetValue() override;
};

class CEnemyMoraleFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CEnemyMoraleFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 100.0;
        xr_strcat(m_caName, "EnemyMorale");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CEnemyMoraleFunction() override {}
    float ffGetValue() override;
};

class CEnemyEquipmentCostFunction : public CBaseFunction
{
public:
    using inherited = CBaseFunction;

    CEnemyEquipmentCostFunction(CEF_Storage* storage) : CBaseFunction(storage)
    {
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 12.0;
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
        m_fMinResultValue = 1.0;
        m_fMaxResultValue = 12.0;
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
        m_fMinResultValue = 1.0;
        m_fMaxResultValue = 12.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 100.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 100.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 1000.0;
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
        m_fMinResultValue = 1.0;
        m_fMaxResultValue = 5.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 100.0;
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
        m_fMinResultValue = 1.0;
        m_fMaxResultValue = 3.0;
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
        m_fMinResultValue = 1.0;
        m_fMaxResultValue = 4.0;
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
        m_fMinResultValue = 1.0;
        m_fMaxResultValue = 3.0;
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
        m_fMinResultValue = 100.0;
        m_fMaxResultValue = 2000.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 10.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 7.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 2.0;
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
        m_fMinResultValue = 0.0;
        m_fMaxResultValue = 4.0;
        xr_strcat(m_caName, "EnemyDistanceToGraphPoint");
        OUT_MESSAGE("* Evaluation function \"%s\" is successfully initalized", m_caName);
    };

    ~CEnemyDistanceToGraphPoint() override {}
    float ffGetValue() override;
};
