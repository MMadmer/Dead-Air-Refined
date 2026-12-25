// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "base/date_text.h"

#include "base/date_time.h"
#include "xrEngine/StringTable/StringTable.h"

namespace InventoryUtilities
{
constexpr pcstr st_months[12] = {"month_january", "month_february", "month_march", "month_april", "month_may", "month_june", "month_july",
        "month_august", "month_september", "month_october", "month_november", "month_december"};

shared_str GetTimeAsString(
    ALife::_TIME_ID time, ETimePrecision timePrec, char timeSeparator, bool full_mode)
{
    string32 bufTime;

    memset(bufTime, 0, sizeof(bufTime));

    u32 year = 0, month = 0, day = 0, hours = 0, mins = 0, secs = 0, milisecs = 0;

    split_time(time, year, month, day, hours, mins, secs, milisecs);

    // Time
    switch (timePrec)
    {
    case etpTimeToHours: xr_sprintf(bufTime, "%02i", hours); break;
    case etpTimeToMinutes:
        if (full_mode || hours > 0)
        {
            xr_sprintf(bufTime, "%02i%c%02i", hours, timeSeparator, mins);
            break;
        }
        xr_sprintf(bufTime, "0%c%02i", timeSeparator, mins);
        break;
    case etpTimeToSeconds:
        if (full_mode || hours > 0)
        {
            xr_sprintf(bufTime, "%02i%c%02i%c%02i", hours, timeSeparator, mins, timeSeparator, secs);
            break;
        }
        if (mins > 0)
        {
            xr_sprintf(bufTime, "%02i%c%02i", mins, timeSeparator, secs);
            break;
        }
        xr_sprintf(bufTime, "0%c%02i", timeSeparator, secs);
        break;
    case etpTimeToMilisecs:
        xr_sprintf(bufTime, "%02i%c%02i%c%02i%c%02i", hours, timeSeparator, mins, timeSeparator, secs, timeSeparator,
            milisecs);
        break;
    case etpTimeToSecondsAndDay:
    {
        int total_day = (int)(time / (1000 * 60 * 60 * 24));
        xr_sprintf(bufTime, sizeof(bufTime), "%dd %02i%c%02i%c%02i", total_day, hours, timeSeparator, mins,
            timeSeparator, secs);
        break;
    }
    default: R_ASSERT(!"Unknown type of date precision");
    }

    return bufTime;
}

shared_str GetDateAsString(ALife::_TIME_ID time, EDatePrecision datePrec, char dateSeparator, bool numericMonth)
{
    string64 bufDate;

    memset(bufDate, 0, sizeof(bufDate));

    u32 year = 0, month = 0, day = 0, hours = 0, mins = 0, secs = 0, milisecs = 0;

    split_time(time, year, month, day, hours, mins, secs, milisecs);
    VERIFY(1 <= month && month <= 12);
    const shared_str month_str = StringTable().translate(st_months[month - 1]);

    // Date
    switch (datePrec)
    {
    case edpDateToYear:
        xr_sprintf(bufDate, "%04i", year);
        break;
    case edpDateToMonth:
        if (numericMonth)
        {
            xr_sprintf(bufDate, "%02i%c%04i", month, dateSeparator, year);
            break;
        }
        xr_sprintf(bufDate, "%s%c% 04i", month_str.c_str(), dateSeparator, year);
        break;
    case edpDateToDay:
        if (numericMonth)
        {
            xr_sprintf(bufDate, "%02i%c%02i%c%04i", day, dateSeparator, month, dateSeparator, year);
            break;
        }
        xr_sprintf(bufDate, "%s %d%c %04i", month_str.c_str(), day, dateSeparator, year);
        break;

    default: R_ASSERT(!"Unknown type of date precision");
    }

    return bufDate;
}

LPCSTR GetTimePeriodAsString(pstr _buff, u32 buff_sz, ALife::_TIME_ID _from, ALife::_TIME_ID _to)
{
    u32 year1, month1, day1, hours1, mins1, secs1, milisecs1;
    u32 year2, month2, day2, hours2, mins2, secs2, milisecs2;

    split_time(_from, year1, month1, day1, hours1, mins1, secs1, milisecs1);
    split_time(_to, year2, month2, day2, hours2, mins2, secs2, milisecs2);

    int cnt = 0;
    _buff[0] = 0;

    const u32 yrdiff = (year2 - year1) * 12;

    if (month1 != month2 || yrdiff > 0)
        cnt = xr_sprintf(_buff + cnt, buff_sz - cnt, "%d %s", month2 + (yrdiff - month1), CStringTable().translate("ui_st_months").c_str());

    if (!cnt && day1 != day2)
        cnt = xr_sprintf(_buff + cnt, buff_sz - cnt, "%d %s", day2 - day1, StringTable().translate("ui_st_days").c_str());

    if (!cnt && hours1 != hours2)
        cnt =
            xr_sprintf(_buff + cnt, buff_sz - cnt, "%d %s", hours2 - hours1, StringTable().translate("ui_st_hours").c_str());

    if (!cnt && mins1 != mins2)
        cnt = xr_sprintf(_buff + cnt, buff_sz - cnt, "%d %s", mins2 - mins1, StringTable().translate("ui_st_mins").c_str());

    if (!cnt && secs1 != secs2)
        cnt = xr_sprintf(_buff + cnt, buff_sz - cnt, "%d %s", secs2 - secs1, StringTable().translate("ui_st_secs").c_str());

    return _buff;
}
} // namespace InventoryUtilities
