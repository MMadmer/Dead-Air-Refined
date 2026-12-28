// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Platform/Speech.h"

class CUIDialogWnd;

namespace ui
{
// Reads the windows aloud to a player who does not see them (AccessibilityOptions::narrator): what the focus or the mouse
// comes to, its value when that changes, a question that has opened; and, if he wants, what the game tells him in between.
class Narrator
{
public:
    // Once a frame, by the holder of the windows that are in front. None: no window is open.
    void Follow(const CUIDialogWnd* top);
    // A message of the game: after what is being said.
    void Tell(pcstr caption, pcstr text);
    // What the player has asked for: at once.
    void Answer(const xr_string& text) { Say(text, true); }
    [[nodiscard]] static bool Reads();
    // The voice is given back.
    void Rest();

private:
    void Say(const xr_string& text, bool at_once);

    std::unique_ptr<Platform::Speech> m_speech;
    shared_str m_language;
    // What was told last. The windows are only compared: they may be gone.
    const void* m_top{};
    const void* m_control{};
    xr_string m_name, m_value;
    shared_str m_tip;
};
Narrator& narrator();
} // namespace ui
