#pragma once

enum Estate
{
    clbNone = 0,
    clbNearUp,
    clbNearDown,
    clbClimbingUp,
    clbClimbingDown,
    clbDepart,
    clbNoLadder,
    clbGettingOver, // from the end of the ladder onto what it leads to
    clbNoState
};

class XR_NOVTABLE IElevatorState
{
public:
    virtual Estate State() = 0;
    // How high the climber may be where the ladder leads; 0 as long as he fits.
    virtual float Headroom() const = 0;
    // He looks at the end of the ladder close by, and may get over it. Who jumps there wants onto what it leads to.
    virtual bool LeadsOver() const = 0;
    // He is on it no more, wherever he is.
    virtual void LetGo() = 0;

protected:
    virtual ~IElevatorState() = 0;
};

inline IElevatorState::~IElevatorState() = default;
