#include "stdafx.h"
#include "GameMtlLib.h"
#include "xrCore/Tuning.h"

namespace
{
void CreateMarks(IWallMarkArray* pMarks, pcstr buf)
{
    string256 tmp;
    const int cnt = _GetItemCount(buf);
    R_ASSERT(cnt <= GAMEMTL_SUBITEM_COUNT);
    for (int k = 0; k < cnt; ++k)
        pMarks->AppendMark(_GetItem(buf, k, tmp));
}

void CreatePSs(xr_vector<shared_str>& lst, pcstr buf)
{
    string256 tmp;
    const int cnt = _GetItemCount(buf);
    R_ASSERT(cnt <= GAMEMTL_SUBITEM_COUNT);
    for (int k = 0; k < cnt; ++k)
        lst.emplace_back(_GetItem(buf, k, tmp));
}
}

void SGameMtlPair::Load(IReader& fs)
{
    shared_str buf;

    R_ASSERT(fs.find_chunk(GAMEMTLPAIR_CHUNK_PAIR));
    mtl0 = fs.r_u32();
    mtl1 = fs.r_u32();
    ID = fs.r_u32();
    ID_parent = fs.r_u32();
    u32 own_mask = fs.r_u32();
    // XXX: recheck below when we will be integrating EDITOR
    OwnProps.assign(own_mask);

    R_ASSERT(fs.find_chunk(GAMEMTLPAIR_CHUNK_BREAKING));
    fs.r_stringZ(src_breaking);

    R_ASSERT(fs.find_chunk(GAMEMTLPAIR_CHUNK_STEP));
    fs.r_stringZ(src_step);

    R_ASSERT(fs.find_chunk(GAMEMTLPAIR_CHUNK_COLLIDE));
    fs.r_stringZ(src_collide);

    fs.r_stringZ(src_particles);
    CreatePSs(CollideParticles, src_particles.c_str());

    fs.r_stringZ(src_marks);
    CreateMarks(&*CollideMarks, src_marks.c_str());
}

// ---- Runtime materials ------------------------------------------------------------------------------------------
namespace
{
// configs\engine\winter_materials.ltx
struct WinterMaterials
{
    shared_str snow, ice, ice_source, bullet;
    float ice_friction; // of the source's

    void Read(const Tuning::Section& in)
    {
        in(snow, "snow");
        in(ice_source, "ice_source");
        in(ice_friction, "ice_friction");
        in.beside("engine_ice_underfoot")(ice, "material");
        in.beside("engine_strike_materials")(bullet, "bullet");
    }
};
const Tuning::Table<WinterMaterials> g_winter_materials{"engine_winter_materials"};
} // namespace

pcstr CGameMtlLibrary::SnowMaterialName() { return g_winter_materials->snow.c_str(); }

// Made of the solid materials of the library by dead_air_x64_water.ltx. A library that already has a material of that
// name keeps it.
void CGameMtlLibrary::AppendRuntimeMaterials()
{
    string_path path;
    if (!FS.exist(path, "$game_config$", "dead_air_x64_water.ltx"))
        return;
    const CInifile ini(path, true);
    AppendIce(ini);
    AppendSnow(ini);
    IndexPairs();
}

template <typename Dress>
SGameMtl& CGameMtlLibrary::AppendCopy(const SGameMtl& source, pcstr name, pcstr desc, const Dress& dress)
{
    SGameMtl& copy = Append(source);
    copy.m_Name = name;
    copy.m_Desc = desc;
    const size_t pairs = material_pairs.size();
    for (const SGameMtl* other : materials)
    {
        const int other_id = other == &copy ? source.ID : other->ID;
        const SGameMtlPair* from = nullptr;
        for (size_t i = 0; i < pairs && !from; ++i)
            if (material_pairs[i]->IsPair(source.ID, other_id))
                from = material_pairs[i];
        SGameMtlPair* pair = material_pairs.emplace_back(xr_new<SGameMtlPair>(this));
        pair->SetPair(copy.ID, other->ID);
        pair->ID = material_pair_index++;
        pair->ID_parent = GAMEMTL_NONE_ID;
        pair->OwnProps.one();
        pair->src_breaking = from ? from->src_breaking : shared_str("");
        pair->src_step = from ? from->src_step : shared_str("");
        pair->src_collide = from ? from->src_collide : shared_str("");
        pair->src_particles = from ? from->src_particles : shared_str("");
        // No marks: a decal on the triangles under it would stay when the season takes the material away.
        pair->src_marks = "";
        dress(*pair, *other);
        CreatePSs(pair->CollideParticles, pair->src_particles.c_str());
    }
    Msg("* [%s] runtime material '%s' (from '%s'), %u pairs", desc, name, source.m_Name.c_str(),
        u32(material_pairs.size() - pairs));
    return copy;
}

// The frozen water (docs/dead-air/WEATHER.md, ice): a liquid triangle carries a weight where the season's ice is thick
// enough, and the physics, the bullets and the steps then see this material instead of the water. It wears its own
// steps, bullet hits and particles.
void CGameMtlLibrary::AppendIce(const CInifile& ini)
{
    constexpr pcstr sect = "ice";
    if (!ini.section_exist(sect))
        return;
    const auto rs = [&](pcstr line, pcstr def) { return ini.line_exist(sect, line) ? ini.r_string(sect, line) : def; };
    const auto rf = [&](pcstr line, float def) { return ini.line_exist(sect, line) ? ini.r_float(sect, line) : def; };

    const pcstr name = rs("material", g_winter_materials->ice.c_str());
    if (GetMaterial(name))
        return;
    const pcstr source_name = rs("source", g_winter_materials->ice_source.c_str());
    const SGameMtl* source = GetMaterial(source_name);
    if (!source)
    {
        Msg("! [ice] no source material '%s' - no ice material", source_name);
        return;
    }

    const pcstr steps = rs("steps", "");
    const pcstr bullet_sounds = rs("bullet_sounds", "");
    const pcstr bullet_particles = rs("bullet_particles", "");
    const pcstr collide_sounds = rs("collide_sounds", "");
    const pcstr bullet = rs("bullet_material", g_winter_materials->bullet.c_str());
    SGameMtl& ice = AppendCopy(*source, name, "ice", [&](SGameMtlPair& pair, const SGameMtl& other) {
        const bool is_bullet = !xr_strcmp(other.m_Name, bullet);
        if (steps[0] && !strncmp(other.m_Name.c_str(), "creatures\\", 10))
            pair.src_step = steps;
        if (const pcstr sounds = is_bullet ? bullet_sounds : collide_sounds; sounds[0])
            pair.src_collide = sounds;
        if (is_bullet && bullet_particles[0])
            pair.src_particles = bullet_particles;
    });
    ice.Flags.set(SGameMtl::flPassable | SGameMtl::flLiquid | SGameMtl::flSlowDown | SGameMtl::flInjurious |
        SGameMtl::flDynamic | SGameMtl::flClimable, false);
    ice.Flags.set(SGameMtl::flBounceable | SGameMtl::flSuppressWallmarks, true);
    ice.fPHFriction = rf("friction", source->fPHFriction * g_winter_materials->ice_friction);
    ice.fShootFactor = rf("shoot_factor", 0.f);
    ice.fFlotationFactor = 1.f;
    ice.fInjuriousSpeed = 0.f;
}

// The snow (docs/dead-air/WINTER.md, steps): a foot in the season's snow is heard by the pair of its creature with this
// material instead of the ground's. [snow] names the steps by the creature; the others walk as on the source.
void CGameMtlLibrary::AppendSnow(const CInifile& ini)
{
    constexpr pcstr sect = "snow";
    if (!ini.section_exist(sect) || GetMaterial(SnowMaterialName()))
        return;
    const pcstr source_name = ini.r_string(sect, "source");
    const SGameMtl* source = GetMaterial(source_name);
    if (!source)
    {
        Msg("! [snow] no source material '%s' - no snow material", source_name);
        return;
    }
    AppendCopy(*source, SnowMaterialName(), "snow", [&](SGameMtlPair& pair, const SGameMtl& other) {
        if (ini.line_exist(sect, other.m_Name.c_str()))
            pair.src_step = ini.r_string(sect, other.m_Name.c_str());
    });
}
