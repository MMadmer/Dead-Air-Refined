// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The player as those beneath him see him: the things in his hands, the simulation, whatever strikes him. He himself
// stands above them all (Actor.h).
#pragma once

#include "xrCore/xrstring.h"

class CameraRig;
class CDaScriptCamEffector;
class CEntityAlive;
class CInventoryOwner;
class CLocationManager;
class CWeaponKnife;
class IGameObject;

class IPlayer
{
public:
    // The same man as a living being and as the one who carries things.
    [[nodiscard]] virtual CEntityAlive& body() = 0;
    [[nodiscard]] virtual const CEntityAlive& body() const = 0;
    [[nodiscard]] virtual CInventoryOwner& carrier() = 0;

    [[nodiscard]] virtual u32 MovingState() const = 0;
    [[nodiscard]] virtual bool AnyMove() const = 0;
    [[nodiscard]] virtual float LookoutFactor() const = 0;
    // Where on the map of the world he may go.
    [[nodiscard]] virtual const CLocationManager& locations() const = 0;
    virtual void MoveActor(Fvector position, Fvector direction) = 0;
    // His body is taken out of the physics: he has gone to pieces.
    virtual void DropShell() = 0;

    [[nodiscard]] virtual BOOL HUDview() const = 0;
    [[nodiscard]] virtual CameraRig& Cameras() = 0;
    [[nodiscard]] virtual CDaScriptCamEffector* script_cam_init() = 0;
    [[nodiscard]] virtual bool IsZoomAimingMode() const = 0;
    virtual void StartAimSway(const shared_str& weapon) = 0;
    virtual void StopAimSway() = 0;

    [[nodiscard]] virtual bool GetNightVisionStatus() const = 0;
    virtual void SwitchNightVision(bool on, bool sounds = true) = 0;
    // A sight with a vision of its own takes the place of the one he has switched on, which comes back when that sight has
    // gone. False: he has no device of night vision.
    virtual bool CoverNightVision(u16 sight) = 0;
    virtual void UncoverNightVision(u16 sight) = 0;
    // It is switched on and this sight covers it.
    [[nodiscard]] virtual bool HidesNightVision(u16 sight) const = 0;

    [[nodiscard]] virtual shared_str GetDefaultVisualOutfit() const = 0;
    virtual void ChangeVisual(shared_str visual) = 0;

    // What the shots of the server and of the client are scattered by.
    virtual void SetZoomRndSeed(s32 seed = 0) = 0;
    virtual void SetShotRndSeed(s32 seed = 0) = 0;
    [[nodiscard]] virtual s32 GetZoomRndSeed() const = 0;
    [[nodiscard]] virtual s32 GetShotRndSeed() const = 0;

    [[nodiscard]] virtual bool AreHandsBusy() const = 0;
    // Takes the man before him by the knife; false: there is none, or no room, or no knife. A blow of the knife in his hands
    // says which one it is.
    virtual bool KillByKnife(const CWeaponKnife* struck_with) = 0;
    virtual void OnPrevWeaponSlot() = 0;

protected:
    ~IPlayer() = default;
};

// He who plays: nullptr until he is in the world.
[[nodiscard]] IPlayer* the_player();
// The same man when he is the one asked about, nullptr when it is anybody else.
[[nodiscard]] IPlayer* player_of(IGameObject* who);
[[nodiscard]] const IPlayer* player_of(const IGameObject* who);
[[nodiscard]] IPlayer* player_of(CInventoryOwner* who);
