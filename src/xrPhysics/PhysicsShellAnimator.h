#pragma once

#include "PHUpdateObject.h"

class CPHElement;
class CPHShell;

// Leads the bodies of a shell by the animation of its model. The animation is read once a frame and gone through step by
// step, so that the velocity of the bodies is the one of the animation; a shell whose animation stands is left to sleep.
class CPhysicsShellAnimator final : public CPHUpdateObject
{
    // Of the center of mass of a body.
    struct Place
    {
        Fvector middle;
        Fquaternion turn;

        bool near_to(const Place& other) const;
    };

    struct Led
    {
        CPHElement* element;
        Place held; // where the body is told to be
        Place target; // where it goes from there
    };

    xr_vector<Led> m_led;
    CPHShell* m_pPhysicsShell;
    Fmatrix m_StartXFORM;
    float m_ahead{}; // seconds from where the bodies are held to the targets
    bool m_callbacks_reset{};

    void LeadBones(LPCSTR controled);
    void Lead(CPHElement* e);
    Place AnimatedPlace(const Led& led) const;
    static void Go(Led& led, float share);

public:
    CPhysicsShellAnimator(CPHShell* _pPhysicsShell, CInifile const* ini, LPCSTR section);
    ~CPhysicsShellAnimator() override;
    void OnFrame();
    void PhTune(float step) override;
    void PhDataUpdate(float) override {}
};
