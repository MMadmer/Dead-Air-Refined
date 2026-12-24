#pragma once

namespace xray::render
{
namespace PS
{
class CPEDef;
using PEDVec = xr_vector<CPEDef*>;
using PEDIt = PEDVec::iterator;

class CPGDef;
using PGDVec = xr_vector<CPGDef*>;
using PGDIt = PGDVec::iterator;

} // namespace PS

class CPSLibrary
{
    PS::PEDVec m_PEDs;
    PS::PGDVec m_PGDs;

public:
    bool Load(LPCSTR nm);

    // Loose per-particle overrides from gamedata/particles, applied after particles.xr.
    void LoadLooseOverrides();
    // Wind share per effect from [particle_wind] in dead_air_x64_wind.ltx, applied last.
    void ResolveWindScales();
    void ResolveShaderFire();
    // The definitions the groups' effects name, once all of them are known.
    void ResolveGroups();

public:
    void OnCreate();
    void OnDestroy();
    // The effects are kept from level to level, and each level plays them.
    void OnLevelLoad() const;

    PS::CPEDef* FindPED(LPCSTR name);
    PS::PEDIt FindPEDIt(LPCSTR name);
    PS::CPGDef* FindPGD(LPCSTR name);
    PS::PGDIt FindPGDIt(LPCSTR name);
};

#define PS_LIB_SIGN "PS_LIB"

#define PS_VERSION 0x0001
//----------------------------------------------------
#define PS_CHUNK_VERSION 0x0001
#define PS_CHUNK_FIRSTGEN 0x0002
#define PS_CHUNK_SECONDGEN 0x0003
#define PS_CHUNK_THIRDGEN 0x0004
} // namespace xray::render
