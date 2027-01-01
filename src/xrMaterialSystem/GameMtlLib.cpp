#include "stdafx.h"
#include "GameMtlLib.h"
#include "Common/FSMacros.hpp"
#include "xrCommon/xr_map.h"
#include "xrCore/Tuning.h"

CGameMtlLibrary GMLib;

namespace
{
// What a material without acoustics of its own has (configs\engine\material_acoustics.ltx).
struct MaterialAcoustics
{
    SGameMtl::MtlAcoustics otherwise;
    xr_map<shared_str, SGameMtl::MtlAcoustics> of;

    void Read(const Tuning::Section& in)
    {
        using Numbers = std::array<float, 7>;
        const auto told = [](const Numbers& all) {
            return SGameMtl::MtlAcoustics{ { all[0], all[1], all[2] }, all[3], { all[4], all[5], all[6] } };
        };
        Numbers numbers{};
        in(numbers, "default");
        otherwise = told(numbers);
        in.each<Numbers>([&](const pcstr name, const Numbers& all) { of.emplace(name, told(all)); });
    }
};
const Tuning::Table<MaterialAcoustics> g_acoustics{"engine_material_acoustics"};

bool assign_default_acoustics(const shared_str& material, SGameMtl::MtlAcoustics& acoustics)
{
    const auto found = g_acoustics->of.find(material);
    acoustics = found != g_acoustics->of.end() ? found->second : g_acoustics->otherwise;
    return found != g_acoustics->of.end();
}
} // namespace

EGameMtlVersion SGameMtl::Load(IReader& fs)
{
    EGameMtlVersion vers{ GAMEMTL_VERSION_SOC };

    R_ASSERT(fs.find_chunk(GAMEMTL_CHUNK_MAIN));
    ID = fs.r_u32();
    fs.r_stringZ(m_Name);

    if (fs.find_chunk(GAMEMTL_CHUNK_DESC))
    {
        fs.r_stringZ(m_Desc);
    }

    R_ASSERT(fs.find_chunk(GAMEMTL_CHUNK_FLAGS));
    Flags.assign(fs.r_u32());

    R_ASSERT(fs.find_chunk(GAMEMTL_CHUNK_PHYSICS));
    fPHFriction = fs.r_float();
    fPHDamping = fs.r_float();
    fPHSpring = fs.r_float();
    fPHBounceStartVelocity = fs.r_float();
    fPHBouncing = fs.r_float();

    R_ASSERT(fs.find_chunk(GAMEMTL_CHUNK_FACTORS));
    fShootFactor = fs.r_float();
    fBounceDamageFactor = fs.r_float();
    fVisTransparencyFactor = fs.r_float();
    fSndOcclusionFactor = fs.r_float();

    if (fs.find_chunk(GAMEMTL_CHUNK_FLOTATION))
        fFlotationFactor = fs.r_float();

    if (fs.find_chunk(GAMEMTL_CHUNK_INJURIOUS))
        fInjuriousSpeed = fs.r_float();

    if (fs.find_chunk(GAMEMTL_CHUNK_DENSITY))
    {
        fDensityFactor = fs.r_float();
        vers = GAMEMTL_VERSION_CS;
    }

    if (fs.find_chunk(GAMEMTL_CHUNK_FACTORS_MP))
    {
        fShootFactorMP = fs.r_float();
        vers = GAMEMTL_VERSION_COP;
    }
    else
        fShootFactorMP = fShootFactor;

    if (fs.find_chunk(GAMEMTL_CHUNK_ACOUSTICS))
        fs.r(&Acoustics, sizeof(Acoustics));
    else
    {
        const bool predefined_found = assign_default_acoustics(m_Name, Acoustics);
        if (!predefined_found)
        {
            // A material the table does not name lets through at least the share of the volume it states.
            for (float& transmission : Acoustics.fTransmission)
                transmission = std::max(transmission, fSndOcclusionFactor * fSndOcclusionFactor);
        }
    }

    return vers;
}

CGameMtlLibrary::CGameMtlLibrary()
{
    material_index = 0;
    material_pair_index = 0;
}

void CGameMtlLibrary::IndexPairs()
{
    const size_t count = materials.size();
    material_pairs_rt.assign(count * count, nullptr);
    u32 place = 0;
    for (SGameMtlPair* pair : material_pairs)
    {
        pair->place = place++;
        const u16 first = GetMaterialIdx(pair->mtl0), second = GetMaterialIdx(pair->mtl1);
        if (first >= count || second >= count)
            continue;
        material_pairs_rt[first * count + second] = pair;
        material_pairs_rt[second * count + first] = pair;
    }
}

void CGameMtlLibrary::Load()
{
    string_path name;
    if (!FS.exist(name, _game_data_, GAMEMTL_FILENAME))
    {
        Log("! Can't find game material file: ", name);
        return;
    }

    IReader* F = FS.r_open(name);
    const bool loaded = Load(*F);
    FS.r_close(F);
    if (loaded)
        AppendRuntimeMaterials();
}

bool CGameMtlLibrary::Load(IReader& fs)
{
    R_ASSERT(material_pairs.empty());
    R_ASSERT(materials.empty());

    R_ASSERT(fs.find_chunk(GAMEMTLS_CHUNK_VERSION));
    const auto file_version = static_cast<EGameMtlVersion>(fs.r_u16());
    if (file_version != GAMEMTL_VERSION_COP)
    {
        Msg("CGameMtlLibrary: unsupported version [%u]. Library can't load.", file_version);
        return false;
    }

    R_ASSERT(fs.find_chunk(GAMEMTLS_CHUNK_AUTOINC));
    material_index = fs.r_u32();
    material_pair_index = fs.r_u32();

    auto detected_version{ GAMEMTL_VERSION_SOC };

    IReader* OBJ = fs.open_chunk(GAMEMTLS_CHUNK_MTLS);
    if (OBJ)
    {
        u32 count;
        for (IReader* O = OBJ->open_chunk_iterator(count); O; O = OBJ->open_chunk_iterator(count, O))
        {
            SGameMtl* M = materials.emplace_back(xr_new<SGameMtl>());
            const auto version = M->Load(*O);
            detected_version = std::max(detected_version, version);
        }
        OBJ->close();
    }
    m_version = detected_version;

    OBJ = fs.open_chunk(GAMEMTLS_CHUNK_MTLS_PAIR);
    if (OBJ)
    {
        u32 count;
        for (IReader* O = OBJ->open_chunk_iterator(count); O; O = OBJ->open_chunk_iterator(count, O))
        {
            SGameMtlPair* M = material_pairs.emplace_back(xr_new<SGameMtlPair>(this));
            M->Load(*O);
        }
        OBJ->close();
    }
    IndexPairs();
    return true;
}
