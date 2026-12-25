// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "MaterialSounds.h"

MaterialSounds material_sounds;

namespace
{
void create(xr_vector<ref_sound>& sounds, const shared_str& names)
{
    string128 name;
    const int count = _GetItemCount(names.c_str());
    R_ASSERT(count <= GAMEMTL_SUBITEM_COUNT + 2);
    sounds.resize(count);
    for (int i = 0; i < count; ++i)
        sounds[i].create(_GetItem(names.c_str(), i, name), st_Effect, sg_SourceType);
}
} // namespace

void MaterialSounds::Load(const CGameMtlLibrary& library)
{
    m_pairs.resize(library.MaterialPairs().size());
    for (const SGameMtlPair* pair : library.MaterialPairs())
    {
        PairSounds& sounds = of(*pair);
        create(sounds.breaking, pair->src_breaking);
        create(sounds.steps, pair->src_step);
        create(sounds.collisions, pair->src_collide);
    }
}

void MaterialSounds::Unload()
{
    for (PairSounds& sounds : m_pairs)
        for (auto* list : {&sounds.breaking, &sounds.steps, &sounds.collisions})
            for (ref_sound& sound : *list)
                sound.destroy();
    m_pairs.clear();
}
