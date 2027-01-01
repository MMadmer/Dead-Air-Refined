#pragma once

#include <array>

// The pace of the game. Whoever wants another one says it here; the pace is made of all that is asked (Pace), and nothing
// else of the game sets Device.time_factor.
class UITimeDilator
{
public:

    enum UIMode : u8
    {
        None = 0,
        Inventory = 1 << 0,
        Pda = 1 << 1
    };

    // Who holds the game back to a share of its pace, whatever the pace is.
    enum Holder : u8
    {
        Wheel,
        Photo,
        HolderCount
    };

    // The pace under an open window of a mode the player has switched on; 1 leaves the one the game has without it.
    void SetUiTimeFactor(float timeFactor);
    float GetUiTimeFactor() const { return uiTimeFactor; }

    void SetModeEnability(UIMode mode, bool status);
    bool GetModeEnability(UIMode mode) const;

    void SetCurrentMode(UIMode mode);
    // While a scene has the PDA it goes at the pace of the game, whatever the player has switched on.
    void LetScene(bool has_pda);

    // 1 lets go.
    void HoldBack(Holder who, float share);

    // A pace in place of the player's own (AccessibilityOptions::game_speed), until another is asked for. 1 and the
    // player's own are none.
    void Ask(float pace);
    float Asked() const { return m_asked ? m_asked : 1.f; }

    // The world goes on by the player's speed: once a frame.
    void Keep();
    // The world is over: its pace is let go. What the player has switched on stays, and so does what was asked for.
    void Rest();

    float Pace() const;

private:
    float uiTimeFactor{ 1.f };
    Flags8 enabledModes{};
    UIMode currMode{ None };
    bool m_scene_has_pda{};
    bool m_asked_since{}; // for a pace, after the window came up: the last word counts
    bool m_in_world{};
    float m_asked{}; // 0 is none
    std::array<float, HolderCount> m_shares{ 1.f, 1.f };

    float usual() const;
    bool slowed() const;
    void apply() const;
};

extern UITimeDilator* TimeDilator();
