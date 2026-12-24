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
    clbNoState
};

class XR_NOVTABLE IElevatorState
{
public:
    virtual Estate State() = 0;

protected:
    virtual ~IElevatorState() = 0;
};

inline IElevatorState::~IElevatorState() = default;
