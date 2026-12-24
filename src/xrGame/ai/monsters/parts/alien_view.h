// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "ai/monsters/creature_part.h"
#include "ai/monsters/controlled_actor.h"
#include "CameraEffector.h"
#include "player/HandsHold.h"
#include "xrCore/PostProcess/PPInfo.hpp"

class CAlienEffectorPP;

// A script lets the player see by the eyes of the creature, which nobody sees meanwhile.
class AlienView final : public CreaturePart
{
    CControlledActor m_player;
    HandsHold m_hands; // of the player
    SPPInfo m_picture;

    CAlienEffectorPP* m_effector_pp{};
    EEffectorPPType m_picture_id{};
    ECamEffectorType m_camera_id{};

    bool m_open{};
    bool m_crosshair{}; // it was shown

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reload() override;
    void reinit() override;
    void on_destroy() override { close(); }
    void update() override;

    void open();
    void close();
};
