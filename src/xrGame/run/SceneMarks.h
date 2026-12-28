// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

// Tells the renderer who is an enemy, who is a friend and what can be taken, while the player has asked to see them in
// colours of their own (AccessibilityOptions::marks).
class SceneMarks
{
public:
    // Once a frame; the world is gone over a few times a second.
    void Update();

private:
    u32 m_next{};
    bool m_marked{};
};
