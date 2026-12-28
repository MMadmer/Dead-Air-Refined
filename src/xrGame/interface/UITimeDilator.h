#pragma once

class UITimeDilator
{
public:

    enum UIMode : u8
    {
        None = 0,
        Inventory = 1 << 0,
        Pda = 1 << 1
    };

    void SetUiTimeFactor(float timeFactor);

    void SetModeEnability(UIMode mode, bool status);
    bool GetModeEnability(UIMode mode) const;

    void SetCurrentMode(UIMode mode);

    // The game is held back to `slowest` of its pace by a share, 0 to 1, whatever the pace is; it has it back at 0.
    void HoldBack(float share, float slowest);
    ~UITimeDilator() { HoldBack(0.f, 1.f); }

private:
    float held_share{};
    float held_pace{ 1.f }; // what it was held to
    float pace{ 1.f }; // what it had before
    float uiTimeFactor = 1.0;
    Flags8 enabledModes;
    UIMode currMode;

    void startTimeDilation();
    void stopTimeDilation();
};

extern UITimeDilator* TimeDilator();
extern void CloseTimeDilator();
