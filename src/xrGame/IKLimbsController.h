#pragma once

#include "xrCore/Animation/Limbs.h"

#include "ik_anim_state.h"
#include "limb_ground.h"
#include "limb_holds.h"
#include "xrEngine/Feel_Touch.h"

class CBoneData;
class CGameObject;
class IKinematics;

// The legs of a creature on the ground: as many as its model names, along whatever its body calls up. They bend as the
// pose is made, by whoever makes it, and what lies under the feet is asked with the first pose of a frame. The hands and
// the feet of a person may be held somewhere instead.
class CIKLimbsController
{
public:
    void Create(CGameObject* O);
    void Destroy(CGameObject* O);

    void PlayLegs(const BlendRef& b);
    // The object's motions advance; the feet of one that is far away ask for no ground.
    void Update(bool near_enough);
    // From here on, until something else is said. Another model of the object has to be told again.
    void Hold(const LimbHolds& holds);

private:
    enum part
    {
        part_thigh,
        part_calf,
        part_foot,
        part_toe,
        parts,
    };

    // Of a leg, or of an arm down to the hand.
    struct limb_bones
    {
        u16 bones[parts]; // without a toe of its own the foot stands for it
        xr_vector<u16> carried[parts]; // the bones that go with each
        limbs::Shape shape;
    };

    struct limb : limb_bones
    {
        u16 number; // of its marks in a motion
        Fvector tip; // of the sole, in the space of the toe
        Fvector heel, side; // and in the one of the foot

        ik_anim_state marks;
        bool steps, glued; // the foot is on the ground, and stays where it came down
        // By the motions, in the space of the model.
        Fmatrix ankle{Fidentity}, toe_bone{Fidentity};
        limb_ground below, ahead;
        limbs::Contact contact;
        limbs::Foot foot;
        // The next step.
        bool lands;
        float lands_in;
        limbs::Span landing;
        // How far the ground is over the one of the motion: here, and on the way through the air to the next step.
        float ground_height, ground_within;
        limbs::Drift rise;
    };

    struct holding_limb : limb_bones
    {
        LimbHolds::Limb which;
    };

    static bool find_bones(IKinematics& K, const char* names, limb_bones& found);
    bool find_limb(IKinematics& K, u16 number, limb& found) const;
    void measure_sole(IKinematics& K, limb& leg, bool by_toe, Fvector normal, Fvector direction) const;
    limbs::Footing footing(const limb& leg, const Fmatrix& ankle) const;
    void look_at_ground(IKinematics& K, const Fvector& up);
    void look_under(IKinematics& K, limb& leg, const Fvector& up, bool marked);
    static bool is_free(IKinematics& K, const limb_bones& limb);
    static void bend(IKinematics& K, const limb_bones& limb, const Fmatrix& goal, const Fvector& toe_tip,
        const limbs::Contact& ground);
    void hold_limbs(IKinematics& K, const Fmatrix& to_model);
    void Calculate(IKinematics& K);

    static void IKVisualCallback(IKinematics* K);

    CGameObject* m_object{};
    BlendRef m_legs_blend;
    bool m_near_enough{};
    xr_vector<limb> m_limbs;
    LimbHolds m_holds{};
    // Looked for with the first hold there is.
    xr_vector<holding_limb> m_holding;
    bool m_holding_known{};
    xr_vector<limbs::Span> m_spans;
    xr_vector<Fmatrix> m_goals;
    limbs::Course m_course;
    limbs::Drift m_body; // how far along its up the body is moved
    // A foot whose sole is no higher over the model's floor stands, in a motion without marks. By default none does.
    float m_step_height{-FLT_MAX};
    float m_posed_at{-FLT_MAX};
};
