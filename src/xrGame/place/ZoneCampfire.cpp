#include "StdAfx.h"
#include "place/ZoneCampfire.h"

#include "object/ParticlesObject.h"

#include "xrEngine/env/EnvironmentFrame.h"
#include "place/anomaly/Cycle.h"
#include "place/anomaly/Kernels.h"
#include "place/anomaly/Show.h"
#include "object/GameObject.h"
#include "object/ShootingObject.h"
#include "xrEngine/da_snow_field.h"
#include "xrEngine/env/WeatherFrame.h"
#include "xrEngine/IGame_Level.h"
#include "xrCore/Tuning.h"

//  Whether rain puts campfires out.
int g_dar_rain_douses_fires = 1;

namespace
{
xr_vector<CZoneCampfire*> s_campfires;

// configs\engine\campfire.ltx
struct Campfire
{
    float flares, flames_from, flames_till;
    float rain_douses, snow_as_rain, soaks, soaks_sooner;
    float snow_melts, snow_returns;

    void Read(const Tuning::Section& in)
    {
        in(flares, "flares", EPS);
        in(flames_from, "flames_from");
        in(flames_till, "flames_till");
        in(rain_douses, "rain_douses");
        in(snow_as_rain, "snow_as_rain");
        in(soaks, "soaks");
        in(soaks_sooner, "soaks_sooner");
        in(snow_melts, "snow_melts", EPS);
        in(snow_returns, "snow_returns", EPS);
    }
};
const Tuning::Table<Campfire> g_campfire{"engine_campfire"};

//  What a fall is to a fire: the rain at full weight, snow at a part of it.
float falling_on_fires(float falls)
{
    const float liquid = clampr(env::frame().precipitation.liquid, 0.f, 1.f);
    return falls * (liquid + g_campfire->snow_as_rain * (1.f - liquid));
}
float falling_at(const Fvector& place) { return falling_on_fires(env::frame().rain.At(place)); }
} // namespace

const xr_vector<CZoneCampfire*>& CZoneCampfire::all() { return s_campfires; }

bool CZoneCampfire::rain_puts_out(const Fvector& place)
{
    return g_dar_rain_douses_fires && falling_at(place) >= g_campfire->rain_douses;
}

CZoneCampfire::CZoneCampfire() : CCustomZone(anomaly::Force::burst)
{
    m_show.set_fire();
    s_campfires.push_back(this);
}

CZoneCampfire::~CZoneCampfire()
{
    std::erase(s_campfires, this);
    put_kindling_out();
}

void CZoneCampfire::net_Destroy()
{
    put_kindling_out();
    inherited::net_Destroy();
}

void CZoneCampfire::load(IReader& input_packet)
{
    inherited::load(input_packet);
    m_remembered = true;
    m_lit = IsEnabled();
    m_fire = m_lit ? 1.f : 0.f;
}

void CZoneCampfire::ZoneEnable()
{
    m_lit = true;
    m_rain_soak = 0.f;
    if (!flames() && !m_kindling)
    {
        m_kindling = CParticlesObject::Create(pSettings->r_string(cNameSect(), "enabling_particles"), FALSE);
        m_kindling->UpdateParent(XFORM(), zero_vel);
        m_kindling->Play(false);
    }
    inherited::ZoneEnable();
}

void CZoneCampfire::ZoneDisable()
{
    m_lit = false;
    put_kindling_out();
    inherited::ZoneDisable();
}

//  Nobody lights a fire in the open in the rain. The game's own match path refuses there already (campfire_manager);
//  this is the same rule for everyone else who lights one, or a stalker's scheme would relight it every half minute
//  of a downpour.
void CZoneCampfire::turn_on_script()
{
    if (can_turn_on())
        ZoneEnable();
}

bool CZoneCampfire::flames() const { return m_fire > (m_lit ? g_campfire->flames_from : g_campfire->flames_till); }

void CZoneCampfire::put_kindling_out()
{
    if (!m_kindling)
        return;
    m_kindling->Stop(FALSE);
    CParticlesObject::Destroy(m_kindling);
}

void CZoneCampfire::shedule_Update(u32 dt)
{
    //  The snow round it: a lit fire thaws it, a dead one lets it come back (with the snow that falls: the melted
    //  hollow itself refills only from snowfall).
    const float seconds = float(dt) * 0.001f;
    const float change = m_lit ? seconds / g_campfire->snow_melts : -seconds / g_campfire->snow_returns;
    m_snow_melt = clampr(snow_melt() + change, 0.f, 1.f);

    inherited::shedule_Update(dt);
}

void CZoneCampfire::live(u32 dt)
{
    const float seconds = float(dt) * 0.001f;
    const float step = seconds / g_campfire->flares;
    m_fire = clampr(m_fire + (m_lit ? step : -step), 0.f, 1.f);
    if (flames())
        put_kindling_out();

    inherited::live(dt);
    douse(seconds);
}

// Its flames and its light are as in an anomaly at rest for as long as it burns, whatever phase it is in.
anomaly::Living CZoneCampfire::living() const
{
    using namespace anomaly;
    const Phases now = only(Life().phase());
    const Phases burning = now | only(Phase::Idle);
    Living living;
    living.air = flames() ? burning : Phases(now & only(Phase::Disabled));
    living.lights = m_fire > 0.f ? burning : Phases{};
    living.strength = m_fire;
    return living;
}

//  Is there anything over this fire: a roof, an awning, a bridge deck. A tree crown is not a roof
//  here either: the rain falls through it on screen, and a fire under it goes out like any other.
bool CZoneCampfire::under_sky() const { return g_pGameLevel && env::frame().UnderSky(Position()); }

bool CZoneCampfire::can_turn_on() const
{
    return !rain_puts_out(Position()) || !under_sky();
}

void CZoneCampfire::douse(float seconds)
{
    if (!m_lit || !g_dar_rain_douses_fires)
        return;

    const float density = falling_at(Position());
    if (density < g_campfire->rain_douses)
    {
        m_rain_soak = 0.f;
        return;
    }

    //  A fire does not die with the first drops: it hisses, steams and fights for a few
    //  seconds while the top of the bed soaks through. Heavier rain wins sooner.
    m_rain_soak += seconds;
    if (m_rain_soak < g_campfire->soaks - g_campfire->soaks_sooner * density)
        return;
    m_rain_soak = 0.f;
    //  Under a roof it can rain all day.
    if (under_sky())
        ZoneDisable();
}
