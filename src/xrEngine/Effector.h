#pragma once

#include "Accessibility.h"
#include "CameraDefs.h"
#include "camera/CameraPose.h"

class CEffectorCam : public SBaseEffector
{
protected:
    ECamEffectorType eType;

    float fLifeTime;
    bool bHudAffect;

public:
    CEffectorCam(ECamEffectorType type, float tm)
    {
        eType = type;
        fLifeTime = tm;
        bHudAffect = true;
    };
    CEffectorCam()
    {
        eType = (ECamEffectorType)0;
        fLifeTime = 0.0f;
        bHudAffect = true;
    };
    ~CEffectorCam() override{};
    void SetType(ECamEffectorType type) { eType = type; }
    void SetHudAffect(bool val) { bHudAffect = val; }
    bool GetHudAffect() { return bHudAffect; }
    IC ECamEffectorType GetType() { return eType; }
    virtual bool Valid() { return fLifeTime > 0.0f; }

    // Moves the view of this frame. False: the effect has ended, and the view is left as it came.
    virtual bool ProcessCam(CameraPose& view)
    {
        fLifeTime -= Device.fTimeDelta;
        return Valid();
    }

    // The frame an effect has ended in.
    virtual void ProcessIfInvalid(CameraPose& view) {}
    virtual bool AllowProcessingIfInvalid() { return false; }
    // The effect owns the view: it says where the view is instead of moving it.
    virtual bool AbsolutePositioning() { return false; }
    // How much of its movement the player has left.
    virtual float Strength() const { return g_accessibility.camera_shake; }
    // The effect has set the device's matrices itself in this frame.
    virtual bool SetsDevice() const { return false; }
};
