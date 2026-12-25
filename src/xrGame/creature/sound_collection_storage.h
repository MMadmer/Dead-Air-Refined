////////////////////////////////////////////////////////////////////////////
//	Module 		: sound_collection_storage.h
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : sound collection storage
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/sound_player.h"

class CSoundCollectionStorage
{
public:
    using CSoundCollectionParams = CSoundPlayer::CSoundCollectionParams;
    using CSoundCollection = CSoundPlayer::CSoundCollection;

private:
    struct Hash
    {
        size_t operator()(const CSoundCollectionParams& params) const;
    };

    xr_unordered_map<CSoundCollectionParams, xr_unique_ptr<CSoundCollection>, Hash> m_objects;

public:
    CSoundCollection& object(const CSoundCollectionParams& params);
};

extern CSoundCollectionStorage* g_sound_collection_storage;

IC CSoundCollectionStorage& sound_collection_storage();

#include "creature/sound_collection_storage_inline.h"
