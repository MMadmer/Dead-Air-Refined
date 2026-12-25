// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The time of the world as text in the player's language.
#pragma once

#include "base/alife_space.h"
#include "xrCore/xrstring.h"

namespace InventoryUtilities
{
enum ETimePrecision
{
    etpTimeToHours = 0,
    etpTimeToMinutes,
    etpTimeToSeconds,
    etpTimeToMilisecs,
    etpTimeToSecondsAndDay
};

enum EDatePrecision
{
    edpDateToDay,
    edpDateToMonth,
    edpDateToYear
};

shared_str GetDateAsString(ALife::_TIME_ID time, EDatePrecision datePrec, char dateSeparator = ',', bool numericMonth = false);
shared_str GetTimeAsString(ALife::_TIME_ID time, ETimePrecision timePrec, char timeSeparator = ':', bool full_mode = true);
LPCSTR GetTimePeriodAsString(pstr _buff, u32 buff_sz, ALife::_TIME_ID _from, ALife::_TIME_ID _to);
} // namespace InventoryUtilities
