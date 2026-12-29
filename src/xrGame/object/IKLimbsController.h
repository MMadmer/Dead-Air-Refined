#pragma once

#include "xrCore/Animation/Limbs.h"
#include "xrCore/Animation/Springs.h"

#include "object/ik_anim_state.h"
#include "object/limb_ground.h"
#include "object/limb_holds.h"

class CBoneData;
class CGameObject;
class IKinematics;

// The legs of a creature on the ground: as many as its model names, along whatever its body calls up. They go the way the
// body goes, stand where they came down and bend as the pose is made, by whoever makes it; what lies under the feet is
// asked with the first pose of a frame. The hands and the feet of a person may be held somewhere instead.
class CIKLimbsController
{
public:
    // Finds the legs of the model and tells it of them.
    void Create(CGameObject* O);
    void Destroy(CGameObject* O);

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
        float sole; // how long that is
        float height; // of the ankle over it

        // By the motions, in the space of the model, with the stride the body has.
        bool loose{}; // no part of the leg is hidden, held by a body of the physics or told where to be
        Fvector hip{};
        Fmatrix ankle{Fidentity}, toe_bone{Fidentity};
        float length{}; // from the hip to the ankle, before that stride
        float floor{}; // of the motions under this foot, over the one of the model
        float lift{}; // of the sole over it
        // Whether the foot is on the ground now, and for a while yet.
        bool steps{}, stays{};
        limb_ground below, ahead;
        limbs::Contact contact;
        limbs::Foot foot;
        bool out_of_reach{}; // the leg does not come to where its foot stands
        // The next step: where the motion has the leg then, and what the ground there asks of the body.
        BlendRef swings;
        float comes_down{};
        Fvector landing_hip{};
        Fmatrix landing_ankle{Fidentity};
        bool lands{};
        float lands_in{};
        limbs::Stance landing{};
        // How far the ground is over the one of the motion: here, and on the way through the air to the next step.
        float ground_height{}, ground_within{};
        limbs::Drift rise;
        // For the trace: where the foot stood first, on what stands under it.
        bool stood{};
        u32 stood_on{};
        Fvector stood_at{};
        float slid{}, stood_for{};
    };

    struct holding_limb : limb_bones
    {
        LimbHolds::Limb which;
    };

    using Binds = xr_vector<Fmatrix>;
    static bool find_bones(IKinematics& K, const Binds& binds, const char* names, limb_bones& found);
    static void fill_bones(IKinematics& K, const Binds& binds, limb_bones& found);
    static bool climb_bones(IKinematics& K, const Binds& binds, u16 lowest, u16 other, limb_bones& found);
    void find_legs(IKinematics& K, const Binds& binds);
    void find_described(IKinematics& K, const Binds& binds, u16 number);
    bool find_named(IKinematics& K, const Binds& binds);
    bool find_feet(IKinematics& K, const Binds& binds, const u16 (&feet)[2]);
    void find_hips(IKinematics& K);
    void tell_legs(IKinematics& K);
    static void measure_sole(
        IKinematics& K, const Binds& binds, limb& leg, bool by_toe, Fvector normal, Fvector direction);
    static void measure_low_sole(IKinematics& K, const Binds& binds, limb& leg);
    static bool is_free(IKinematics& K, const limb_bones& limb);
    bool is_held(const limb_bones& limb) const;
    static float bend(IKinematics& K, const limb_bones& limb, const Fmatrix& goal, const Fvector& toe_tip,
        const limbs::Contact& ground);

    static limbs::Footing footing(const limb& leg, const Fmatrix& ankle);
    static float leg_scale(const limb& leg);
    void look_at_character();
    bool leads(float now) const;
    void follow_body(const Fmatrix& to_model, const Fvector& up, float now, float passed, bool anew);
    void turn_hips(IKinematics& K);
    Fmatrix stepped(const Fvector& hip, const Fmatrix& ankle) const;
    void read_legs(IKinematics& K);
    void look_at_ground(IKinematics& K, const Fvector& up, float now, float passed);
    void look_ahead(IKinematics& K, limb& leg, u32 place, const Fvector& up, float now);
    void place_feet(const Fvector& up, const Fmatrix& to_model, float passed, bool anew);
    void move_body(IKinematics& K, const Fmatrix& to_model, float passed, bool anew);
    void bend_leg(IKinematics& K, limb& leg, Fmatrix goal, const Fmatrix& to_model);
    void hold_limbs(IKinematics& K, const Fmatrix& to_model);
    void tell_falls(IKinematics& K, float passed);
    void Calculate(IKinematics& K);

    static void IKVisualCallback(IKinematics* K);

    CGameObject* m_object{};
    xr_vector<limb> m_limbs;
    // Of one on two legs: the pelvis with all that is no part of the spine, and the lowest bones of that.
    xr_vector<u16> m_hips;
    svector<u16, 2> m_spine;
    u16 m_pelvis{BI_NONE};
    // A foot whose sole is no higher over the model's floor stands, in a motion without marks. By default none does.
    float m_step_height{-FLT_MAX};
    u16 m_legs_part{BI_NONE};

    // As the game's thread left it.
    ik_anim_state m_lead;
    float m_led_at{-FLT_MAX};
    bool m_near_enough{};
    bool m_flies{};
    float m_on_ground_at{-FLT_MAX};
    Fvector m_borne{}; // the velocity of what bears the body

    LimbHolds m_holds{};
    // Looked for with the first hold there is.
    xr_vector<holding_limb> m_holding;
    bool m_holding_known{};

    float m_posed_at{-FLT_MAX};
    limbs::Course m_course;
    limbs::Stride m_stride;
    bool m_strides{};
    // The turn of the pelvis, in the space of the model.
    float m_hips_turn{};
    Fmatrix m_hips_by{Fidentity};
    xr_vector<limbs::Stance> m_stances;
    xr_vector<Fmatrix> m_goals;
    limbs::Drift m_body; // how far along its up the body is moved
    springs::State<Fvector> m_aside; // and across it, in the space of the model
};
