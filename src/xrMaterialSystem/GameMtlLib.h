#pragma once

#include "xrCore/xrstring.h"
#include "xrCore/_flags.h"
#include "xrCommon/xr_vector.h"

#include "Include/xrRender/WallMarkArray.h"
#include "Include/xrRender/RenderFactory.h"

#include <atomic>

class CInifile;

class CGameMtlLibrary;

constexpr u32 GAMEMTLS_CHUNK_VERSION      = 0x1000;
constexpr u32 GAMEMTLS_CHUNK_AUTOINC      = 0x1001;
constexpr u32 GAMEMTLS_CHUNK_MTLS         = 0x1002;
constexpr u32 GAMEMTLS_CHUNK_MTLS_PAIR    = 0x1003;

constexpr u32 GAMEMTL_CHUNK_MAIN          = 0x1000;
constexpr u32 GAMEMTL_CHUNK_FLAGS         = 0x1001;
constexpr u32 GAMEMTL_CHUNK_PHYSICS       = 0x1002;
constexpr u32 GAMEMTL_CHUNK_FACTORS       = 0x1003;
constexpr u32 GAMEMTL_CHUNK_FLOTATION     = 0x1004;
constexpr u32 GAMEMTL_CHUNK_DESC          = 0x1005;
constexpr u32 GAMEMTL_CHUNK_INJURIOUS     = 0x1006;
constexpr u32 GAMEMTL_CHUNK_DENSITY       = 0x1007;
constexpr u32 GAMEMTL_CHUNK_FACTORS_MP    = 0x1008;
constexpr u32 GAMEMTL_CHUNK_ACOUSTICS     = 0x1009;

constexpr u32 GAMEMTLPAIR_CHUNK_PAIR      = 0x1000;
//constexpr u32 GAMEMTLPAIR_CHUNK_FLOTATION = 0x1001; // obsolete
constexpr u32 GAMEMTLPAIR_CHUNK_BREAKING  = 0x1002;
constexpr u32 GAMEMTLPAIR_CHUNK_STEP      = 0x1003;
//constexpr u32 GAMEMTLPAIR_CHUNK_COLLIDE   = 0x1004; // obsolete / rename HIT
constexpr u32 GAMEMTLPAIR_CHUNK_COLLIDE   = 0x1005;

// Purely an artificial ceiling: the storage behind it is xr_vector, and content mods legitimately
// ship materials with more step sounds / particles. 4 used to hard-crash (R_ASSERT) on such mods.
constexpr int GAMEMTL_SUBITEM_COUNT       = 24;

constexpr u32 GAMEMTL_NONE_ID             = u32(-1);
constexpr u32 GAMEMTL_NONE_IDX            = u16(-1);

constexpr pcstr GAMEMTL_FILENAME          = "gamemtl.xr";
// What a foot in the season's snow treads on; a library or a mod may have its own of this name.
constexpr pcstr GAMEMTL_SNOW              = "materials\\snow";

enum EGameMtlVersion : s32
{
    // The big issue is that GSC had version 1 in SOC,
    // then they introduced a significant change in CS,
    // but didn't change the version number...
    // In fact, they NEVER have changed the number
    // since the system was introduced in 2002.
    // So, we introduce virtual values:
    GAMEMTL_VERSION_SOC     = -2,
    GAMEMTL_VERSION_CS      = -1,

    GAMEMTL_VERSION_UNKNOWN = 0,

    // Real version numbers in GAMEMTL_FILENAME:
    GAMEMTL_VERSION_COP     = 1,

    GAMEMTL_CURRENT_VERSION = GAMEMTL_VERSION_COP,
};

// fwd. decl.
class IReader;
class IWriter;

struct SGameMtl
{
    friend class CGameMtlLibrary;

protected:
    int ID{ -1 }; // auto number

public:
    enum : u32
    {
        flBreakable         = 1ul << 0ul,
        // flShootable         = 1ul << 1ul,
        flBounceable        = 1ul << 2ul,
        flSkidmark          = 1ul << 3ul,
        flBloodmark         = 1ul << 4ul,
        flClimable          = 1ul << 5ul,
        //flWalkOn            = 1ul << 6ul, // obsolette
        flPassable          = 1ul << 7ul,
        flDynamic           = 1ul << 8ul,
        flLiquid            = 1ul << 9ul,
        flSuppressShadows   = 1ul << 10ul,
        flSuppressWallmarks = 1ul << 11ul,
        flActorObstacle     = 1ul << 12ul,
        flNoRicoshet        = 1ul << 13ul,

        flInjurious         = 1ul << 28ul, // flInjurious = fInjuriousSpeed > 0.f
        flShootable         = 1ul << 29ul,
        flTransparent       = 1ul << 30ul,
        flSlowDown          = 1ul << 31ul, // flSlowDown = (fFlotationFactor<1.f)
    };

public:
    shared_str m_Name{ "unknown" };
    shared_str m_Desc;
    Flags32 Flags{};

    // physics part
    float fPHFriction{ 1.0f };
    float fPHDamping{ 1.0f };
    float fPHSpring{ 1.0f };
    float fPHBounceStartVelocity{ 0.0f };
    float fPHBouncing{ 0.1f };

    // shoot & bounce & visibility & flotation
    float fFlotationFactor{ 1.0f };       // 0.f - 1.f (1.f-полностью проходимый)
    float fShootFactor{ 0.0f };           // 0.f - 1.f (1.f-полностью простреливаемый)
    float fShootFactorMP{ 0.0f };         // 0.f - 1.f (1.f-полностью простреливаемый)
    float fBounceDamageFactor{ 1.0f };    // 0.f - 100.f
    float fInjuriousSpeed{ 0.0f };        // 0.f - ... (0.f-не отбирает здоровье (скорость уменьшения здоровья))
    float fVisTransparencyFactor{ 0.0f }; // 0.f - 1.f (1.f-полностью прозрачный)
    float fSndOcclusionFactor{ 0.0f };    // 0.f - 1.f (1.f-полностью слышен)
    float fDensityFactor{ 0.0f };

    struct MtlAcoustics
    {
        float fAbsorption[3];
        float fScattering;
        float fTransmission[3];
    };
    MtlAcoustics Acoustics{};

public:
    EGameMtlVersion Load(IReader& fs);
    void Save(IWriter& fs);

    [[nodiscard]] int GetID() const { return ID; }

};

struct SGameMtlPair
{
    friend class CGameMtlLibrary;

    enum
    {
        // flFlotation        = 1 << 0,
        flBreakingSounds   = 1 << 1,
        flStepSounds       = 1 << 2,
        // flCollideSounds    = 1 << 3,
        flCollideSounds    = 1 << 4,
        flCollideParticles = 1 << 5,
        flCollideMarks     = 1 << 6,
    };

    CGameMtlLibrary* m_Owner;

private:
    int mtl0{ -1 };
    int mtl1{ -1 };

protected:
    int ID{ -1 }; // auto number
    int ID_parent{ - 1 };
    u32 place{};

public:
    Flags32 OwnProps;

public:
    xr_vector<shared_str> CollideParticles;
    FactoryPtr<IWallMarkArray> CollideMarks;
    // The lists as the library spelled them (Load): a material made at runtime copies another's pairs from these, and the
    // sound makes the sounds of the first three (xrSound/MaterialSounds.h).
    shared_str src_breaking, src_step, src_collide, src_particles, src_marks;

public:
    SGameMtlPair(CGameMtlLibrary* owner)
    {
        m_Owner = owner;
        OwnProps.one();
    }

    // Its place among the pairs of the library, once that is loaded.
    [[nodiscard]] u32 GetPlace() const { return place; }
    [[nodiscard]] int GetMtl0() const { return mtl0; }
    [[nodiscard]] int GetMtl1() const { return mtl1; }
    [[nodiscard]] int GetID() const { return ID; }

    void SetPair(const int m0, const int m1)
    {
        mtl0 = m0;
        mtl1 = m1;
    }

    [[nodiscard]]
    bool IsPair(const int m0, const int m1) const
    {
        return (mtl0 == m0 && mtl1 == m1) || (mtl0 == m1 && mtl1 == m0);
    }

    [[nodiscard]]
    int GetParent() const { return ID_parent; }

    void Save(IWriter& fs);
    void Load(IReader& fs);

#ifdef DEBUG
    [[nodiscard]]
    const char* dbg_Name() const;
#endif

};

using GameMtlPairVec = xr_vector<SGameMtlPair*>;
using GameMtlPairIt = GameMtlPairVec::iterator;

class CGameMtlLibrary
{
private:
    int material_index;
    int material_pair_index;

    xr_vector<SGameMtl*> materials;
    GameMtlPairVec material_pairs;
    GameMtlPairVec material_pairs_rt;

    EGameMtlVersion m_version{};

    // Materials the game makes itself after the library (GameMtlLib_Engine.cpp): the frozen water, the snow.
    void AppendRuntimeMaterials();
    void AppendIce(const CInifile& ini);
    void AppendSnow(const CInifile& ini);
    // A copy of `source` under a name of its own, with a copy of each of its pairs as `dress(pair, other)` leaves it.
    template <typename Dress>
    SGameMtl& AppendCopy(const SGameMtl& source, pcstr name, pcstr desc, const Dress& dress);
    // Finds the pair of two materials by their places in the library; a pair of a material it lacks is no pair.
    void IndexPairs();

public:
    CGameMtlLibrary();
    ~CGameMtlLibrary() {}

    void Unload()
    {
        material_pairs_rt.clear();
        for (auto& mtl : materials)
            xr_delete(mtl);
        materials.clear();
        for (auto& mtlPair : material_pairs)
            xr_delete(mtlPair);
        material_pairs.clear();
    }

    [[nodiscard]] auto GetMaterialIt(pcstr name)
    {
        auto pred = [&](const SGameMtl* mtl) { return !xr_stricmp(mtl->m_Name.c_str(), name); };
        return std::find_if(materials.begin(), materials.end(), pred);
    }

    [[nodiscard]] auto GetMaterialIt(const shared_str& name)
    {
        auto pred = [&](const SGameMtl* mtl) { return mtl->m_Name.equal(name); };
        return std::find_if(materials.begin(), materials.end(), pred);
    }

    [[nodiscard]] auto GetMaterialItByID(int id)
    {
        auto pred = [&](const SGameMtl* mtl) { return mtl->ID == id; };
        return std::find_if(materials.begin(), materials.end(), pred);
    }

    // Of a material made at runtime: it is the library's from here on and has a number and no pairs.
    SGameMtl& Append(const SGameMtl& material)
    {
        SGameMtl* added = materials.emplace_back(xr_new<SGameMtl>(material));
        added->ID = material_index++;
        return *added;
    }

    [[nodiscard]] u32 GetMaterialID(pcstr name)
    {
        const auto it = GetMaterialIt(name);
        return it == materials.end() ? GAMEMTL_NONE_ID : (*it)->ID;
    }

    [[nodiscard]] SGameMtl* GetMaterial(pcstr name)
    {
        const auto it = GetMaterialIt(name);
        return materials.end() != it ? *it : nullptr;
    }

    [[nodiscard]] SGameMtl* GetMaterialByID(s32 id)
    {
        const auto it = GetMaterialItByID(id);
        return it != materials.end() ? *it : nullptr;
    }

    // Misses repeat for the same name (a bone material is looked up per bone per model),
    // so the log is throttled.
    void report_missing_material(pcstr name, int id) const
    {
        static std::atomic<u32> hits;
        const u32 hit = ++hits;
        if (hit <= 10 || (hit % 500) == 0)
        {
            if (name)
                Msg("! Material '%s' is not in the library (case %u)", name, hit);
            else
                Msg("! Material id %d is not in the library (case %u)", id, hit);
        }
    }

    // The source of bad material indices. On a miss `it == materials.end()` and
    // `u16(it - materials.begin())` yields EXACTLY size() - the first out-of-bounds
    // index. VERIFY is empty in release, so the miss passed silently and poisoned the
    // index forever: a bone stores it in bd.game_mtl_idx at model load and it surfaces
    // anywhere later (lens flares, bone material picks). The name comes from model data
    // and game_materials.xr - mod DATA, not code. The by-ID/by-name siblings
    // (GetMaterialID, GetMaterial, GetMaterialByID) already handle a miss honestly;
    // only these two did not.
    [[nodiscard]] u16 GetMaterialIdx(int ID)
    {
        const auto it = GetMaterialItByID(ID);
        if (materials.end() == it)
        {
            report_missing_material(nullptr, ID);
            return u16(GAMEMTL_NONE_IDX);
        }
        return u16(it - materials.begin());
    }

    [[nodiscard]] u16 GetMaterialIdx(pcstr name)
    {
        const auto it = GetMaterialIt(name);
        if (materials.end() == it)
        {
            report_missing_material(name, -1);
            return u16(GAMEMTL_NONE_IDX);
        }
        return u16(it - materials.begin());
    }

    // Null for the index of no material (who stands on nothing has it) and, named in the log, for one past the library:
    // it comes from data and from physics.
    [[nodiscard]] SGameMtl* GetMaterialByIdx(u16 idx) const
    {
        if (idx == GAMEMTL_NONE_IDX)
            return nullptr;
        if (idx >= materials.size())
        {
            static u32 hits = 0;
            ++hits;
            if (hits <= 5 || (hits % 200) == 0)
                Msg("! Material index %u with %u materials total - refused (case %u)", (u32)idx,
                    (u32)materials.size(), hits);
            return nullptr;
        }
        return materials[idx];
    }

    [[nodiscard]] auto FirstMaterial() { return materials.begin(); }
    [[nodiscard]] auto LastMaterial() { return materials.end(); }

    [[nodiscard]]
    const auto& Materials() const { return materials; }

    [[nodiscard]]
    auto CountMaterial() const { return materials.size(); }

    // game
    [[nodiscard]]
    SGameMtlPair* GetMaterialPairByIndices(u16 i0, u16 i1) const
    {
        const auto mtlCount = materials.size();
        VERIFY(i0 < mtlCount && i1 < mtlCount);
        if (i0 >= mtlCount || i1 >= mtlCount)
        {
            static u32 hits = 0;
            ++hits;
            if (hits <= 5 || (hits % 200) == 0)
                Msg("! Material pair (%u, %u) with %u materials total - refused (case %u)", (u32)i0,
                    (u32)i1, (u32)mtlCount, hits);
            return nullptr;
        }
        return material_pairs_rt[i1 * mtlCount + i0];
    }

    [[nodiscard]] const auto& MaterialPairs() const { return material_pairs; }
    [[nodiscard]] GameMtlPairIt FirstMaterialPair() { return material_pairs.begin(); }
    [[nodiscard]] GameMtlPairIt LastMaterialPair() { return material_pairs.end(); }

    [[nodiscard]]
    auto GetLibraryVersion() const noexcept
    {
        return m_version;
    }

    // IO routines
    // The game's library (gamemtl.xr) with the materials the engine adds to it.
    void Load();
    // A library in that file's format; false for a version it does not read.
    bool Load(IReader& fs);
    bool Save();
};

extern CGameMtlLibrary GMLib;
