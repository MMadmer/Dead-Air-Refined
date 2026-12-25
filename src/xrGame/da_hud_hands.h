// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrEngine/Feel_Touch.h"

// Whether a cycle that takes over from another one starts where it meets the pose: 0 no, 1 yes, 2 and the log says where.
extern int g_hud_cycle_match;

// Where the bones of a hud model were the last two frames, each in the space its motions are made in: what a cycle taking
// over from another cycle is matched against.
struct hud_pose_trail
{
    xr_vector<Fvector> now, before;
    float dt{};
    u32 frame{u32(-1)};

    // The bones of the set stand elsewhere than their motions have them, and back takes them there.
    void capture(IKinematics& model, const BoneSet& moved = {}, const Fmatrix& back = Fidentity);
};

// The time a cycle taking over from another cycle starts at: the frame whose pose and motion come nearest the bones as they
// are now, so the crossfade runs between matching phases instead of pulling the hands back to the new cycle's first frame.
// 0 when no other cycle leads now. The motions are those of the model's parts but one; the bones that count are the set's.
[[nodiscard]]
float match_cycle_start(IKinematicsAnimated& model, const MotionID& motion, float speed, const hud_pose_trail& trail,
    const BoneSet& counted, u16 but = BI_NONE);

// Lays a cycle on a part of a hud model with the blend times its file gives. The name is for the log.
BlendRef play_hud_cycle(pcstr name, IKinematicsAnimated& model, u16 part, const MotionID& motion, bool mix, float speed,
    float start = 0.f);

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

    // On a hand, or on both.
    void play(u8 hand, const MotionID& motion, bool mix, float speed, float start);
    // The left hand goes along with what the right one plays, from the moment it is at.
    void follow_right();
    // Where a cycle that takes over on a hand, or on both, is to start.
    [[nodiscard]]
    float cycle_start(u8 hand, const MotionID& motion, float speed) const;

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

    shared_str m_name;
    IKinematicsAnimated* m_model{};
    IKinematicsAnimated* m_left_motions{};

    BoneSet m_left_arm;
    // The part of the motions that is the left arm and nothing else. A model without one has every bone of the arm held.
    u16 m_left_part{BI_NONE};
    u16 m_right_part{};
    xr_vector<held_bone> m_held;

    Fmatrix m_places[2]{Fidentity, Fidentity};
    bool m_one_space{true};
    Fmatrix m_left_to_right{Fidentity};
    Fmatrix m_right_to_left{Fidentity};
    hud_pose_trail m_trail;
};
