////////////////////////////////////////////////////////////////////////////
//	Module 		: sound_collection_storage.h
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : sound collection storage
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "sound_player.h"

class CSoundCollectionStorage
{
public:
    using CSoundCollectionParams = CSoundPlayer::CSoundCollectionParams;
    using CSoundCollection = CSoundPlayer::CSoundCollection;
    using SOUND_COLLECTION_PAIR = std::pair<CSoundCollectionParams, CSoundCollection*>;
    using OBJECTS = xr_vector<SOUND_COLLECTION_PAIR>;

private:
    OBJECTS m_objects;

public:
    virtual ~CSoundCollectionStorage();
    const SOUND_COLLECTION_PAIR& object(const CSoundCollectionParams& params);
};

extern CSoundCollectionStorage* g_sound_collection_storage;

IC CSoundCollectionStorage& sound_collection_storage();

#include "sound_collection_storage_inline.h"
