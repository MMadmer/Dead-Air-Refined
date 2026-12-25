#include "pch_script.h"
#include "base/ai_space.h"
#include "base/object_factory.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/brain_plan.h"

#include "object/entity_alive.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "xrUICore/XML//UITextureMaster.h"

#include "alife/InfoPortion.h"
#include "object/dialog_definitions.h"
#include "level/encyclopedia_article.h"

#include "base/character_definitions.h"
#include "base/factions.h"

#include "creature/sound_collection_storage.h"
#include "base/relation_rules.h"
#include "base/story_ids.h"
#include "base/task_definitions.h"
#include "item/upgrade_rules.h"

extern void InitHudSoundSettings();

#include "xrEngine/IGame_Persistent.h"

void init_game_globals()
{
    InitHudSoundSettings();
    read_infos();
    read_articles();
    read_dialogs();
    read_tasks();
    read_factions();
    read_characters();
    read_relation_rules();
    read_upgrade_graph();
}

void clean_game_globals()
{
    // destroy ai space
    xr_delete(g_ai_space);
    // destroy object factory
    xr_delete(g_object_factory);
    // destroy monster squad global var
    xr_delete(g_monster_squad);

    story_ids.clear();
    spawn_story_ids.clear();

    forget_infos();
    forget_articles();
    forget_dialogs();
    forget_tasks();
    forget_characters();
    forget_factions();
    forget_brain_plans();

    // static shader for blood
    CEntityAlive::UnloadBloodyWallmarks();
    CEntityAlive::UnloadFireParticles();

    // Очищение таблицы идентификаторов рангов и отношений сталкеров
    InventoryUtilities::ClearCharacterInfoStrings();

    xr_delete(g_sound_collection_storage);
}
