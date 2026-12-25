// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The game's part of the frame: the systems xrGame::FrameTable() gives the engine (xrEngine/Frame/FrameSchedule.h), and
// what the game's objects hand to them.
#pragma once

#include "xrEngine/pure.h"
#include "xrEngine/Frame/WorkQueue.h"
#include "xrNav/Service.h"

namespace Perception { class Sight; }


namespace GameFrame
{
using xray::frame::WorkQueue;

// What the thinking and the objects leave for the time the picture is drawn, a queue for each system of that line. What
// may end before that time cancels its own work.
extern Perception::Sight sight; // the eyes that look this frame
extern WorkQueue creatures; // hands, voices and paths; the key is the creature
extern WorkQueue bullets; // their flight, and the waves of the blasts
extern WorkQueue level_sounds;

// What is in somebody's hands and settles in them as soon as they are posed, ahead of the picture and of that line.
extern WorkQueue carried;

// The ways of the creatures: found in their queue, handed out at the end of the frame.
extern Nav::Service paths;

// Windows with a life of their own: what is dragged, then the scenes of the tutorials.
enum WindowDepth : int
{
    DraggedItem = 1,
    TutorialScene = 0,
};
extern CallList<pureFrame> windows;
} // namespace GameFrame
