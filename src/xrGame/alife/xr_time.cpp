#include "StdAfx.h"
#include "base/xr_time.h"
#include "base/date_text.h"
#include "alife/IPlayedLevel.h"
#include "base/date_time.h"
#include "base/ai_space.h"
#include "alife/alife_simulator.h"
#include "alife/alife_time_manager.h"
#include "alife/alife_simulator_base.h"

#define sec2ms 1000
#define min2ms 60 * sec2ms
#define hour2ms 60 * min2ms
#define day2ms 24 * hour2ms

ALife::_TIME_ID __game_time() { return (ai().get_alife() ? ai().alife().time().game_time() : played_level()->GetGameTime()); }
u32 get_time() { return u32(__game_time() & u32(-1)); }
xrTime get_time_struct() { return xrTime(__game_time()); }
LPCSTR xrTime::dateToString(int mode)
{
    return InventoryUtilities::GetDateAsString(m_time, (InventoryUtilities::EDatePrecision)mode).c_str();
}
LPCSTR xrTime::timeToString(int mode)
{
    return InventoryUtilities::GetTimeAsString(m_time, (InventoryUtilities::ETimePrecision)mode).c_str();
}

void xrTime::add(const xrTime& other) { m_time += other.m_time; }
void xrTime::sub(const xrTime& other)
{
    if (*this > other)
        m_time -= other.m_time;
    else
        m_time = 0;
}

void xrTime::setHMS(int h, int m, int s)
{
    m_time = 0;
    m_time += generate_time(1, 1, 1, h, m, s);
}

void xrTime::setHMSms(int h, int m, int s, int ms)
{
    m_time = 0;
    m_time += generate_time(1, 1, 1, h, m, s, ms);
}

void xrTime::set(int y, int mo, int d, int h, int mi, int s, int ms)
{
    m_time = 0;
    m_time += generate_time(y, mo, d, h, mi, s, ms);
}

void xrTime::get(u32& y, u32& mo, u32& d, u32& h, u32& mi, u32& s, u32& ms)
{
    split_time(m_time, y, mo, d, h, mi, s, ms);
}

float xrTime::diffSec(const xrTime& other)
{
    if (*this > other)
        return (m_time - other.m_time) / (float)sec2ms;
    return ((other.m_time - m_time) / (float)sec2ms) * (-1.0f);
}
