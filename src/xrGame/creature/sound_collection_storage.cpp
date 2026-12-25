////////////////////////////////////////////////////////////////////////////
//	Module 		: sound_collection_storage.cpp
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : sound collection storage
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/sound_collection_storage.h"

CSoundCollectionStorage* g_sound_collection_storage = nullptr;

size_t CSoundCollectionStorage::Hash::operator()(const CSoundCollectionParams& params) const
{
    size_t hash = 0;
    const auto add = [&hash](size_t value) { hash ^= value + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2); };
    add(size_t(params.m_sound_prefix._get()));
    add(size_t(params.m_sound_player_prefix._get()));
    add(params.m_max_count);
    add(size_t(params.m_type));
    return hash;
}

CSoundPlayer::CSoundCollection& CSoundCollectionStorage::object(const CSoundCollectionParams& params)
{
    xr_unique_ptr<CSoundCollection>& set = m_objects[params];
    if (!set)
        set = xr_make_unique<CSoundCollection>(params);
    return *set;
}
