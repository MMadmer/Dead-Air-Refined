#pragma once
#include "xrCore/xrCore.h"

xr_string StringFromUTF8(const char* string, const std::locale& locale);
xr_string StringToUTF8(const char* string, const std::locale& locale);
