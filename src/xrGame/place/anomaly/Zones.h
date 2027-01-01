// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The classes sections and scripts know anomalies by. Each names its kernel, in place of which the section may name another
// (`force`); what more there is of one comes with its object: a model that moves, a path.
#pragma once

#include "place/CustomZone.h"

#include "xrEngine/ObjectAnimator.h"
#include "place/anomaly/Kernels.h"
#include "object/GameObject.h"

class CSE_Abstract;
namespace anomaly { struct Living; }

class CMosquitoBald : public CCustomZone
{
public:
    CMosquitoBald() : CCustomZone(anomaly::Force::burst) {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CRadioactiveZone : public CCustomZone
{
public:
    CRadioactiveZone() : CCustomZone(anomaly::Force::dose) {}
};

class CNoGravityZone : public CCustomZone
{
public:
    CNoGravityZone() : CCustomZone(anomaly::Force::weightless) {}
};

class CMincer : public CCustomZone
{
public:
    CMincer() : CCustomZone(anomaly::Force::whirl) {}
};

// Moves along a path.
class CTorridZone : public CCustomZone
{
    using inherited = CCustomZone;

public:
    CTorridZone();

    bool net_Spawn(CSE_Abstract* DC) override;
    bool AlwaysTheCrow() override { return true; }
    bool IsVisibleForZones() override { return true; }

protected:
    anomaly::Living living() const override;
    void wander(u32 dt) override;
    void turned(bool on) override;

private:
    CObjectAnimator m_path;
};

// Has a model with a motion of rest and one of an attack.
class CVisualZone : public CCustomZone
{
    using inherited = CCustomZone;

public:
    using CCustomZone::CCustomZone;

    bool net_Spawn(CSE_Abstract* DC) override;
};

class CHairsZone : public CVisualZone
{
public:
    CHairsZone() : CVisualZone(anomaly::Force::hairs) {}
};

class CAmebaZone : public CVisualZone
{
public:
    CAmebaZone() : CVisualZone(anomaly::Force::mire) {}
};
