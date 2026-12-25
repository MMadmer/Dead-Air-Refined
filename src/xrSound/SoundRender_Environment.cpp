#include "stdafx.h"

#include "SoundRender.h"
#include "SoundRender_Environment.h"

namespace
{
struct Limits
{
    float min, max, normal;
};

// The ranges and the defaults of the environments: the levels are in hundredths of a decibel, the times in seconds.
constexpr Limits ROOM{ -10000.f, 0.f, -1000.f };
constexpr Limits ROOM_HF{ -10000.f, 0.f, -100.f };
constexpr Limits ROOM_ROLLOFF_FACTOR{ 0.f, 10.f, 0.f };
constexpr Limits DECAY_TIME{ 0.1f, 20.f, 1.49f };
constexpr Limits DECAY_HF_RATIO{ 0.1f, 2.f, 0.83f };
constexpr Limits REFLECTIONS{ -10000.f, 1000.f, -2602.f };
constexpr Limits REFLECTIONS_DELAY{ 0.f, 0.3f, 0.007f };
constexpr Limits REVERB{ -10000.f, 2000.f, 200.f };
constexpr Limits REVERB_DELAY{ 0.f, 0.1f, 0.011f };
constexpr Limits ENVIRONMENT_SIZE{ 1.f, 100.f, 7.5f };
constexpr Limits ENVIRONMENT_DIFFUSION{ 0.f, 1.f, 1.f };
constexpr Limits AIR_ABSORPTION_HF{ -100.f, 0.f, -5.f };

void limit(float& value, const Limits& limits) { clamp(value, limits.min, limits.max); }
} // namespace

CSoundRender_Environment::CSoundRender_Environment()
{
    version = sdef_env_version;
    set_default();
}

CSoundRender_Environment::~CSoundRender_Environment() {}
void CSoundRender_Environment::set_default()
{
    Environment = 0; // generic
    Room = ROOM.normal;
    RoomHF = ROOM_HF.normal;
    RoomRolloffFactor = ROOM_ROLLOFF_FACTOR.normal;
    DecayTime = DECAY_TIME.normal;
    DecayHFRatio = DECAY_HF_RATIO.normal;
    Reflections = REFLECTIONS.normal;
    ReflectionsDelay = REFLECTIONS_DELAY.normal;
    Reverb = REVERB.normal;
    ReverbDelay = REVERB_DELAY.normal;
    EnvironmentSize = ENVIRONMENT_SIZE.normal;
    EnvironmentDiffusion = ENVIRONMENT_DIFFUSION.normal;
    AirAbsorptionHF = AIR_ABSORPTION_HF.normal;
}

void CSoundRender_Environment::clamp()
{
    limit(Room, ROOM);
    limit(RoomHF, ROOM_HF);
    limit(RoomRolloffFactor, ROOM_ROLLOFF_FACTOR);
    limit(DecayTime, DECAY_TIME);
    limit(DecayHFRatio, DECAY_HF_RATIO);
    limit(Reflections, REFLECTIONS);
    limit(ReflectionsDelay, REFLECTIONS_DELAY);
    limit(Reverb, REVERB);
    limit(ReverbDelay, REVERB_DELAY);
    limit(EnvironmentSize, ENVIRONMENT_SIZE);
    limit(EnvironmentDiffusion, ENVIRONMENT_DIFFUSION);
    limit(AirAbsorptionHF, AIR_ABSORPTION_HF);
}

bool CSoundRender_Environment::load(IReader* fs)
{
    version = fs->r_u32();
    if (version < 0x0003)
        return false;

    // if (version >= 0x0003)
    {
        fs->r_stringZ(name);

        Room = fs->r_float();
        RoomHF = fs->r_float();
        RoomRolloffFactor = fs->r_float();
        DecayTime = fs->r_float();
        DecayHFRatio = fs->r_float();
        Reflections = fs->r_float();
        ReflectionsDelay = fs->r_float();
        Reverb = fs->r_float();
        ReverbDelay = fs->r_float();
        EnvironmentSize = fs->r_float();
        EnvironmentDiffusion = fs->r_float();
        AirAbsorptionHF = fs->r_float();
    }

    if (version >= 0x0004)
        Environment = fs->r_u32();

    return true;
}

void CSoundRender_Environment::save(IWriter* fs)
{
    fs->w_u32(sdef_env_version);
    fs->w_stringZ(name);

    fs->w_float(Room);
    fs->w_float(RoomHF);
    fs->w_float(RoomRolloffFactor);
    fs->w_float(DecayTime);
    fs->w_float(DecayHFRatio);
    fs->w_float(Reflections);
    fs->w_float(ReflectionsDelay);
    fs->w_float(Reverb);
    fs->w_float(ReverbDelay);
    fs->w_float(EnvironmentSize);
    fs->w_float(EnvironmentDiffusion);
    fs->w_float(AirAbsorptionHF);

    if (sdef_env_version >= 0x0004)
        fs->w_u32(Environment);
}

//////////////////////////////////////////////////////////////////////////
void SoundEnvironment_LIB::Load(pcstr name)
{
    R_ASSERT(library.empty());
    IReader* F = FS.r_open(name);
    IReader* C;
    library.reserve(256);
    for (u32 chunk = 0; nullptr != (C = F->open_chunk(chunk)); chunk++)
    {
        CSoundRender_Environment* E = xr_new<CSoundRender_Environment>();
        if (E->load(C))
            library.push_back(E);
        C->close();
    }
    FS.r_close(F);
}
void SoundEnvironment_LIB::Unload()
{
    for (auto& lib : library)
        xr_delete(lib);
    library.clear();
}
int SoundEnvironment_LIB::GetID(pcstr name)
{
    for (auto it = library.begin(); it != library.end(); ++it)
        if (0 == xr_stricmp(name, (*it)->name.c_str()))
            return int(it - library.begin());
    return -1;
}
CSoundRender_Environment* SoundEnvironment_LIB::Get(int id) { return library[id]; }
SoundEnvironment_LIB::SE_VEC& SoundEnvironment_LIB::Library() { return library; }
