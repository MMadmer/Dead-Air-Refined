// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The static collision of a level of the game under the tests, and what its materials are.
#pragma once

#include "Common/LevelStructure.hpp"
#include "xrCDB/xrCDB.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace tests
{
// The flags of the game's materials. (The library itself makes the materials' sounds as it loads.)
struct LevelMaterials
{
    std::map<u32, u32> by_number;
    std::map<std::string, u32, std::less<>> by_name;

    bool load()
    {
        IReader* file = FS.r_open("$game_data$", GAMEMTL_FILENAME);
        if (!file)
            return false;
        if (IReader* all = file->open_chunk(GAMEMTLS_CHUNK_MTLS))
        {
            u32 count;
            for (IReader* one = all->open_chunk_iterator(count); one; one = all->open_chunk_iterator(count, one))
            {
                SGameMtl material;
                material.Load(*one);
                by_number[u32(material.GetID())] = by_name[material.m_Name.c_str()] = material.Flags.get();
            }
            all->close();
        }
        FS.r_close(file);
        return true;
    }
};

// Its triangles' materials are numbered as in the file.
struct LevelCollision
{
    CDB::MODEL model;
    Fbox bounds;
    xr_vector<u32> flags; // of its materials; one past them has none

    bool load(const std::string& level, const LevelMaterials& materials)
    {
        IReader* file = FS.r_open("$game_data$", ("levels\\" + level + "\\level.cform").c_str());
        if (!file)
            return false;
        hdrCFORM header;
        file->r(&header, sizeof(header));
        bounds = header.aabb;
        const auto* vertices = static_cast<const Fvector*>(file->pointer());
        const auto* triangles = reinterpret_cast<const CDB::TRI*>(vertices + header.vertcount);
        model.build(vertices, header.vertcount, triangles, header.facecount);
        file->advance(size_t(header.vertcount) * sizeof(Fvector) + size_t(header.facecount) * sizeof(CDB::TRI));

        // The materials go by their numbers in the library or, in front of a tree the file carries, by their names.
        std::map<u32, u32> known = materials.by_number;
        if (file->elapsed() > int(sizeof(u32)) && file->r_u32() == CFORM_CACHE_CURRENT_VERSION)
        {
            known.clear();
            for (u32 left = file->r_u32(); left; --left)
            {
                const u32 number = file->r_u16();
                shared_str name;
                file->r_stringZ(name);
                if (const auto material = materials.by_name.find(name.c_str()); material != materials.by_name.end())
                    known[number] = material->second;
            }
        }
        FS.r_close(file);

        flags.resize(known.empty() ? 0 : known.rbegin()->first + 1);
        for (const auto [number, material] : known)
            flags[number] = material;
        return true;
    }

    u32 flags_of(const u32 material) const { return material < flags.size() ? flags[material] : 0; }

    // As LevelFaces reads them for who goes through water.
    std::vector<std::array<Fvector, 3>> faces_in(const Fbox& box) const
    {
        Fvector centre, half;
        box.getcenter(centre);
        box.getradius(half);
        CDB::COLLIDER around;
        around.box_query(0, &model, centre, half);
        std::vector<std::array<Fvector, 3>> faces;
        for (const CDB::RESULT& face : *around.r_get())
            if (!(flags_of(face.face.material) & (SGameMtl::flPassable | SGameMtl::flLiquid | SGameMtl::flActorObstacle)))
                faces.push_back({face.verts[0], face.verts[1], face.verts[2]});
        return faces;
    }
};
} // namespace tests
