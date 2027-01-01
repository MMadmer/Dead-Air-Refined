// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "player/Actor.h"
#include "player/CameraClearance.h"
#include "xrEngine/Render.h"
#include "xrEngine/camera/CameraPose.h"
#include "xrPhoto/World.h"

#include <array>

class CEntityAlive;

// The game for the photo mode (docs/dead-air/PHOTO_MODE.md): it holds the world still, lights and dresses it as it is told,
// and puts everything back when it goes.
class PhotoWorld final : public photo::World, private CActor::Sitter
{
public:
    PhotoWorld();
    ~PhotoWorld() override;

    PhotoWorld(const PhotoWorld&) = delete;
    PhotoWorld& operator=(const PhotoWorld&) = delete;

    // Once a frame, before the session's: what the scripts and the objects change by themselves stays as it was told.
    void Keep();

    bool Holds() const override;
    photo::Eye Start() const override;
    float Wide() const override;
    float Reach() const override { return m_reach; }
    Fvector Go(const photo::Eye& eye, const Fvector& way, bool through_walls) override;
    void Show(const photo::Eye& eye) override;
    std::optional<Fvector> Meet(const Fvector& from, const Fvector& ray) const override;

    std::span<const shared_str> Weathers() const override { return m_weathers.words; }
    std::span<const shared_str> Poses() const override { return m_poses.words; }

    float Hour() const override;
    void SetHour(float hour) override;
    void SetWeather(u32 weather) override;
    void SetPace(float pace) override;
    void SetShown(photo::Cast who, bool shown) override;
    bool CanPose() const override;
    void SetStand(const photo::Stand& stand) override { m_stand = stand; }
    void SetLamp(u32 lamp, const photo::Lamp* light) override;
    void Shoot() override;

private:
    struct Named
    {
        xr_vector<shared_str> ids, words;
    };

    // CActor::Sitter
    bool Casts() const override { return shown(photo::Cast::Player); }
    bool Seen() const override;
    bool Armed() const override { return shown(photo::Cast::Weapon); }
    void Pose(IKinematics& figure, IKinematics& body, bool made) override;
    void Place(IKinematics& figure, IKinematics& body, const Fmatrix& stood, u32 part, Fmatrix& place) const override;

    bool shown(photo::Cast who) const { return m_shown[size_t(who)]; }
    void list_weathers(const CInifile& rows);
    void list_poses(const CInifile& rows);
    void hide_cast();
    CameraPose pose_of(const photo::Eye& eye) const;

    CActor& m_actor;
    CameraPose m_view_before;
    bool m_paused_before;
    float m_pace_before, m_pin_before;
    shared_str m_cycle_before;

    CameraClearance m_around;
    Fvector m_eye{}; // where the camera is
    Named m_weathers, m_poses;
    u32 m_weather{};
    float m_pace{};
    float m_reach{20.f};
    std::array<bool, size_t(photo::Cast::Count)> m_shown;
    xr_vector<u16> m_hidden; // the ids of those who were seen before
    photo::Stand m_stand;
    u32 m_posed{}; // the pose the figure has
    std::array<BlendRef, MAX_PARTS> m_motions;
    std::array<ref_light, 3> m_lamps;
};
