// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The classes sections and scripts know anomalies by. Each names its kernel; what more there is of one comes with its
// object: a model that moves, a path, bodies that tear.
#pragma once

#include "CustomZone.h"
#include "PHDestroyable.h"

#include "xrEngine/ObjectAnimator.h"
#include "anomaly/Kernels.h"
#include "GameObject.h"
#include "xrEngine/Feel_Touch.h"

class CPHDestroyableNotificate;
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

class CMincer : public CCustomZone, public CPHDestroyableNotificator
{
public:
    CMincer() : CCustomZone(anomaly::Force::whirl) {}

    // It turns about its place and not about the middle of its shape.
    void Center(Fvector& C) const override { C.set(Position()); }
    void NotificateDestroy(CPHDestroyableNotificate* dn) override { m_kernel->torn(dn); }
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
