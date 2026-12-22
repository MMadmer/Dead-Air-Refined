#include "stdafx.h"
#pragma hdrstop

#include <ctime>

char* timestamp(string64& dest)
{
    time_t     now = time(nullptr);
    struct tm  tstruct;

    localtime_s(&tstruct, &now);// thread-safe for windows

    strftime(dest, sizeof(dest), "%m-%d-%y_%H-%M-%S", &tstruct);

    return dest;
}
