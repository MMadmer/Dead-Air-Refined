// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrCore/Animation/Limbs.h"

// How a cycle that is mixed in takes over from the one before it.
enum class hud_takeover : u8
{
    snaps, // as its file says: a shot is there at once
    by_kind, // one that goes round is carried, one that comes to an end goes by its file
    carried, // the pose of this moment goes over into it: every change of an idle, and whatever cuts another clip short
};

// Seconds in which the pose the hands were in goes over into a cycle that is carried.
constexpr float hud_carry_time = 0.2f;

// Whether a cycle of that model is carried on from the one before it.
[[nodiscard]]
bool hud_cycle_carried(IKinematicsAnimated& model, const MotionID& motion, hud_takeover how);

// The time a carried cycle starts at: the moment of it that is nearest to what the part shows now, so an idle goes on from
// where the hands are. 0 for a clip that comes to an end, and after one that has come to its own: that is where the next
// begins. The bones that count are the set's. BI_NONE: all the parts of a model that play one motion together.
[[nodiscard]]
float hud_cycle_start(IKinematicsAnimated& model, u16 part, const MotionID& motion, const BoneSet& counted);

// Lays a cycle on a part of a hud model: with the blend times its file gives, or within so many seconds from the pose that
// is shown. The name is for the log.
BlendRef play_hud_cycle(pcstr name, IKinematicsAnimated& model, u16 part, const MotionID& motion, bool mix, float speed,
    float start = 0.f, float within = -1.f);

// The files of motions the game adds to a model of hands, beside those the model names.
class hands_motion_files
{
public:
    // pda: the configuration of the 3D PDA, when there is one.
    hands_motion_files(const CInifile& settings, const CInifile* pda);

    // For the model of this name, in the order they are added: a motion is looked for in the last one first.
    [[nodiscard]]
    xr_vector<shared_str> of(pcstr visual) const;

private:
    using rules = xr_vector<std::pair<shared_str, shared_str>>;

    xr_vector<shared_str> m_all;
    rules m_by_part;  // part of a name = a file that takes the place of those for all: rigs with another bind pose
    rules m_by_model; // name of a model without its folder = a file or a pattern of files
};

// Those of the game as it is configured.
[[nodiscard]]
xr_vector<shared_str> hands_motions(pcstr visual);

// The hands of the first-person view: one model with both arms, posed once a frame.
//
// Each hand has motions and a space of its own. The right hand's are those of the model: the trunk, the right arm, the bone
// a weapon hangs on. The left arm plays what the left hand plays, and its shoulder stands where the motions and the space of
// the left hand have it. Those motions move the trunk as well, and it is not the trunk the model shows: so a second instance
// of the model plays all of them and is posed with the first one, for where they have a bone. It is never drawn.
class hud_hands
{
public:
    static constexpr u8 right = 0, left = 1, both = 2, none = u8(-1);

    // Two instances of one model, or nothing. They stay the caller's.
    void take(pcstr name, IKinematicsAnimated* hands, IKinematicsAnimated* left_motions);

    explicit operator bool() const { return m_model != nullptr; }
    IKinematicsAnimated* model() const { return m_model; }
    IKinematicsAnimated* left_motions() const { return m_left_motions; }

    // The spaces of the two hands in the world.
    void stand(const Fmatrix& right_place, const Fmatrix& left_place);
    const Fmatrix& place(u8 hand) const { return m_places[hand == left]; }
    // Where the motions of a hand had a bone in the world when the hands were last posed.
    [[nodiscard]]
    Fmatrix bone_place(u8 hand, u16 bone) const;

    // On a hand, or on both; see play_hud_cycle.
    void play(u8 hand, const MotionID& motion, bool mix, float speed, float start, float within = -1.f);
    // The left hand goes along with what the right one plays, from the moment it is at.
    void follow_right();
    // Where a carried cycle is to start on a hand, or on both.
    [[nodiscard]]
    float cycle_start(u8 hand, const MotionID& motion) const;

    // The palms of both hands go this way from where their motions have them, in the space of the hands, and the arms after
    // them from the shoulders on, until something else is said.
    void reach(const Fvector& right_way, const Fvector& left_way);
    void reach_no_more();

    // The motions come to this moment.
    void advance();
    void pose();

private:
    // A bone of the model that stands where the left hand has it.
    struct held_bone
    {
        u16 bone;
        poses::LayerId layer;
        Fmatrix place;
    };

    struct reaching_arm
    {
        static constexpr size_t joints = 3; // the shoulder, the elbow, the wrist

        u16 bones[joints];
        poses::LayerId layers[joints];
        limbs::Shape shape;
        Fvector way;
    };
    void find_arms();
    void bend_arms();

    shared_str m_name;
    IKinematicsAnimated* m_model{};
    IKinematicsAnimated* m_left_motions{};

    BoneSet m_left_arm;
    // The part of the motions that is the left arm and nothing else. A model without one has every bone of the arm held.
    u16 m_left_part{BI_NONE};
    u16 m_right_part{};
    xr_vector<held_bone> m_held;
    xr_vector<reaching_arm> m_arms; // the right one, then the left; none while nothing is reached for

    Fmatrix m_places[2]{Fidentity, Fidentity};
    bool m_one_space{true};
    Fmatrix m_left_to_right{Fidentity};
};
