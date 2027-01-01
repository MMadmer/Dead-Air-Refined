// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "CameraPose.h"
#include "xrEngine/CameraDefs.h"
#include "xrCore/PostProcess/PPInfo.hpp"
#include "xrCommon/xr_vector.h"

// The numbers the engine gives to effects of its callers' own begin here.
constexpr int effCustomEffectorStartID = 10000;

// The view of a world, made once a frame in layers, each over the one before it:
//   the camera    the pose of the camera in charge; another camera is come to by a short blend, a far one at once
//   the head      what shakes and turns the head of the person who looks: the walk, a hit, a landing, the motions of scripts.
//                 The latest comes first. When one is taken off half way the rest of its step dies out in a moment, and one
//                 that goes on from where another has ended goes on without a seam
//   the scene     an effect that owns the view: a motion told in the world, a script's camera. The latest one wins
//   the demo      a view of its own for the picture alone: the player's hands and shots know nothing of it
// An effect is known by its type, one of a type at a time. One that is added is there at once; one that is removed is
// gone at once, whoever removes it, itself and another's callback included.
enum class ViewOf : u8
{
    PlayersEyes, // on foot or in a seat: every layer
    PlayerFromOutside, // his head and what he feels do not show, a scene does
    Another, // somebody else's eyes, a world without a player: his effects go on out of sight
};

// What of a view keeps to its camera at once; the rest follows it with the console's inertia.
enum class Rigid : u8
{
    Nothing,
    Place,
    Everything,
};

class CameraRig final : private Noncopyable
{
public:
    CameraRig();
    ~CameraRig();

    // `camera` tells one camera from another.
    void update(const CameraPose& pose, const void* camera, ViewOf whose, Rigid rigid = Rigid::Everything);
    // With the far plane of the weather.
    void update(const CCameraBase& camera, ViewOf whose);

    // The view of the player: his eyes, his shots and the use of things follow it.
    const CameraPose& pose() const { return m_pose; }
    Fvector Position() const { return m_pose.position; }
    Fvector Direction() const { return m_pose.forward(); }
    // The view his hands are fixed to: without the effects that move the head alone.
    const CameraPose& hands() const { return m_hands; }

    // The effects are the rig's from here on.
    CEffectorCam* AddCamEffector(CEffectorCam* effect);
    CEffectorCam* GetCamEffector(ECamEffectorType type) const;
    void RemoveCamEffector(ECamEffectorType type);
    ECamEffectorType RequestCamEffectorId() const;

    CEffectorPP* AddPPEffector(CEffectorPP* effect);
    CEffectorPP* GetPPEffector(EEffectorPPType type) const;
    void RemovePPEffector(EEffectorPPType type);
    EEffectorPPType RequestPPEffectorId() const;

    // The player leaves the world: his effects go without a word to anybody. A demo stays.
    void drop_effects();

    // The picture without any effect.
    static void ResetPP();
    // The frame is seen from there, whatever the rig has made of it: for the picture alone, as a demo's view.
    static void Look(const CameraPose& view);

private:
    enum class Layer : u8
    {
        Head,
        Scene,
        Demo
    };
    struct ViewEffect
    {
        CEffectorCam* effect;
        bool gone;
    };
    struct PictureEffect
    {
        CEffectorPP* effect;
        bool gone;
    };
    // The way from where a view should be to where it was seen, on its way to nothing.
    struct Rest
    {
        CameraOffset offset, speed;
        void start(const CameraPose& target, const CameraPose& seen, float longest, float widest);
        void settle(float half_life, float seconds);
    };
    // A view that the head's effects have moved away from the camera.
    struct Moved
    {
        CameraOffset seen; // from the camera, in the last frame
        Rest rest;
        void show(const CameraPose& camera, CameraPose& view, bool effect_is_lost);
    };

    void take_camera(const CameraPose& pose, const void* camera, Rigid rigid);
    void run(size_t number, CameraPose& view, CameraPose& hands);
    void run_effects(const CameraPose& camera, ViewOf whose);
    bool run_demo(CameraPose& view, bool& device_is_set);
    void run_picture();
    void leave(ViewEffect& slot);
    void leave(PictureEffect& slot);
    // Lets go of what was removed, once no walk over the effects is under way.
    void sweep();
    static void release(SBaseEffector* effect);

    static void show(const CameraPose& view, SPPInfo picture);

    CameraPose m_camera; // before the blend and any effect
    CameraPose m_pose;
    CameraPose m_hands;
    const void* m_source{};
    Rest m_blend; // from the camera before to this one
    Moved m_head, m_arms;
    bool m_head_lost{}; // an effect of the head has left since the last frame

    xr_vector<ViewEffect> m_effects; // in the order they were added
    xr_vector<PictureEffect> m_pictures;
    u32 m_walks{};
    bool m_swept{ true };
    bool m_scene{}; // an effect owned the view in this frame
    SPPInfo m_picture;
};

extern SPPInfo pp_identity;
extern SPPInfo pp_zero;

extern float psCamInert;
extern float psCamSlideInert;
