#include "stdafx.h"

#include "xrCore/Platform/System.h"

int text_does_not_fit(const pstr destination, const size_t size, const pcstr function)
{
    static bool ignoreAlways = false;
    if (destination && size)
        destination[0] = 0;
    if (!ignoreAlways)
        xrDebug::Fail(ignoreAlways, {__FILE__, __LINE__, function}, "a text that fits its place", "The place for a text is too small");
    return -1;
}

char* timestamp(string64& dest)
{
    const std::tm local = Platform::local_time(std::time(nullptr));
    std::strftime(dest, sizeof(dest), "%m-%d-%y_%H-%M-%S", &local);
    return dest;
}
