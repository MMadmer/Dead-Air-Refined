#ifndef __X_RAY_H__
#define __X_RAY_H__

#include "Start/Services.h"

// definition
class CApplication final
{
    xray::start::Host m_services;

public:
    // Other
    explicit CApplication(pcstr commandLine);

    int Run();
};

#endif //__XR_BASE_H__
