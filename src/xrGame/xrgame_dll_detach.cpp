#include "pch_script.h"
#include "ai_space.h"
#include "object_factory.h"
#include "ai/monsters/ai_monster_squad_manager.h"

#include "entity_alive.h"
#include "ui/UIInventoryUtilities.h"
#include "ui/UIXmlInit.h"
#include "xrUICore/XML//UITextureMaster.h"

#include "InfoPortion.h"
#include "dialog_definitions.h"
#include "encyclopedia_article.h"

#include "character_definitions.h"
#include "factions.h"


#include "sound_collection_storage.h"
#include "relation_rules.h"
#include "upgrade_rules.h"


using STORY_PAIRS = xr_vector<std::pair<shared_str, int>>;
extern STORY_PAIRS story_ids;
extern STORY_PAIRS spawn_story_ids;

extern void InitHudSoundSettings();

#include "xrEngine/IGame_Persistent.h"

void init_game_globals()
{
    InitHudSoundSettings();
    read_infos();
    read_articles();
    read_dialogs();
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
    forget_characters();
    forget_factions();

    // static shader for blood
    CEntityAlive::UnloadBloodyWallmarks();
    CEntityAlive::UnloadFireParticles();

    // Очищение таблицы идентификаторов рангов и отношений сталкеров
    InventoryUtilities::ClearCharacterInfoStrings();

    xr_delete(g_sound_collection_storage);
}
