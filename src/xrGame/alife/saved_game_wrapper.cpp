////////////////////////////////////////////////////////////////////////////
//	Module 		: saved_game_wrapper.cpp
//	Created 	: 21.02.2006
//  Modified 	: 21.02.2006
//	Author		: Dmitriy Iassenev
//	Description : saved game wrapper class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/saved_game_wrapper.h"
#include "alife/alife_storage_manager.h"
#include "alife/save_catalog.h"
#include "alife/save_files.h"
#include "alife/saved_group.h"

bool CSavedGameWrapper::settle_all()
{
    const SaveFiles::Swept swept = SaveFiles::settle_folder(FS.get_path("$game_saves$")->m_Path);
    if (swept.settled)
        SaveCatalog::relist();
    return !swept.stuck;
}

bool CSavedGameWrapper::settle(LPCSTR saved_game_name)
{
    if (!saved_game_name || !saved_game_name[0])
        return true;
    if (CALifeStorageManager::save_capture_active())
        return true;
    CALifeStorageManager::wait_for_pending_saves();

    bool settled = false;
    for (const pcstr extension : {SAVE_EXTENSION, SAVE_EXTENSION_LEGACY})
    {
        switch (SaveFiles::settle(SaveFiles::Names(SavedGroups::path_of(saved_game_name, extension))))
        {
        case SaveFiles::Settled::Nothing: break;
        case SaveFiles::Settled::Stuck: return false;
        default: settled = true;
        }
    }
    if (settled)
        SaveCatalog::relist();
    return true;
}

bool CSavedGameWrapper::saved_game_exist(LPCSTR saved_game_name)
{
    return settle(saved_game_name) && !SavedGroups::find(saved_game_name).empty();
}

bool CSavedGameWrapper::valid_saved_game(LPCSTR saved_game_name)
{
    if (!settle(saved_game_name))
        return false;
    const auto group = SavedGroups::get(saved_game_name);
    return group && group->world;
}

CSavedGameWrapper::CSavedGameWrapper(LPCSTR saved_game_name)
{
    const SaveCatalog::Line line = SaveCatalog::line(saved_game_name);
    m_game_time = line.time;
    m_level_id = line.level;
    m_level_name = line.level_name.c_str();
    m_actor_health = line.health;
}
