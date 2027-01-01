////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_trader_abstract.cpp
//	Created 	: 27.10.2005
//  Modified 	: 27.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife trader abstract class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "alife/alife_simulator.h"
#include "base/character_definitions.h"
#include "base/ai_space.h"
#include "alife/alife_object_registry.h"
#include "alife/held_things.h"
#include "alife/alife_simulator_base.h"
#include "base/alife_space.h"
#include "base/character_info_defs.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\character_choice.ltx
struct NewPersonThings
{
    shared_str device;

    void Read(const Tuning::Section& in)
    {
        in(device, "device");
    }
};
const Tuning::Table<NewPersonThings> g_new_person_things{"engine_new_person_things"};
} // namespace

void CSE_ALifeTraderAbstract::spawn_supplies()
{
    CSE_ALifeDynamicObject* dynamic_object = smart_cast<CSE_ALifeDynamicObject*>(this);
    if (!dynamic_object)
        return;
    CSE_Abstract* abstract = dynamic_object->alife().spawn_item(
        g_new_person_things->device.c_str(), base()->o_Position, dynamic_object->m_tNodeID,
        dynamic_object->m_tGraphID, base()->ID);
    CSE_ALifeItemPDA* pda = smart_cast<CSE_ALifeItemPDA*>(abstract);
    // spawn_item answers null when the section is missing or of another class - a mod can do that
    // to the section, and every trader would then crash on spawn.
    if (!pda)
    {
        Msg("! Trader [%s]: could not spawn its PDA (section %s), supplies skipped",
            base() ? base()->name_replace() : "", g_new_person_things->device.c_str());
        return;
    }
    pda->m_original_owner = base()->ID;

    character_profile();
    m_SpecificCharacter = "";
    m_community_index = NO_COMMUNITY_INDEX;
    pda->m_specific_character = specific_character();

    if (m_SpecificCharacter.size())
    {
        //если в custom data объекта есть
        //секция [dont_spawn_character_supplies]
        //то не давать персонажу его вещей
        bool specific_character_supply = true;

        if (xr_strlen(dynamic_object->m_ini_string))
        {
            IReader reader((void*)dynamic_object->m_ini_string.c_str(), xr_strlen(dynamic_object->m_ini_string));
            CInifile ini(&reader, FS.get_path("$game_config$")->m_Path);

            if (ini.section_exist("dont_spawn_character_supplies"))
                specific_character_supply = false;
        }

        if (specific_character_supply)
            dynamic_object->spawn_supplies(character_of(m_SpecificCharacter).supplies.c_str());
    }
}

void CSE_ALifeDynamicObject::attach(CSE_ALifeInventoryItem* tpALifeInventoryItem, bool bALifeRequest, bool bAddChildren)
{
    if (!bALifeRequest)
        return;

    tpALifeInventoryItem->base()->ID_Parent = ID;

    if (!bAddChildren)
        return;

    R_ASSERT2(std::find(children.begin(), children.end(), tpALifeInventoryItem->base()->ID) == children.end(),
        "Item is already inside the inventory");
    children.push_back(tpALifeInventoryItem->base()->ID);
}

void CSE_ALifeDynamicObject::detach(
    CSE_ALifeInventoryItem* tpALifeInventoryItem, ALife::OBJECT_IT* I, bool bALifeRequest, bool bRemoveChildren)
{
    CSE_ALifeDynamicObject* l_tpALifeDynamicObject1 = smart_cast<CSE_ALifeDynamicObject*>(tpALifeInventoryItem);
    R_ASSERT2(l_tpALifeDynamicObject1, "Invalid children objects");
    const CSE_ALifeDynamicObject& place = outermost_holder(ai().alife().objects(), *this);
    l_tpALifeDynamicObject1->o_Position = place.o_Position;
    l_tpALifeDynamicObject1->m_tNodeID = place.m_tNodeID;
    l_tpALifeDynamicObject1->m_tGraphID = place.m_tGraphID;
    l_tpALifeDynamicObject1->m_fDistance = place.m_fDistance;

    if (!bALifeRequest)
        return;

    tpALifeInventoryItem->base()->ID_Parent = 0xffff;

    if (I)
    {
        children.erase(*I);
        return;
    }

    if (!bRemoveChildren)
        return;

    ALife::OBJECT_IT i = std::find(children.begin(), children.end(), tpALifeInventoryItem->base()->ID);
    R_ASSERT2(children.end() != i, "Can't detach an item which is not on my own");
    children.erase(i);
}
