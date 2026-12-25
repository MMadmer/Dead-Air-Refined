////////////////////////////////////////////////////////////////////////////
//	Module 		: material_manager.cpp
//	Created 	: 27.12.2003
//  Modified 	: 27.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Material manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "object/material_manager.h"
#include "object/PHMovementControl.h"
#include "object/entity_alive.h"
#include "object/CharacterPhysicsSupport.h"
#include "Include/xrRender/Kinematics.h"
#include "object/PhysicsShellHolder.h"
#include "xrMaterialSystem/GameMtlLib.h"

CMaterialManager::CMaterialManager(IGameObject* object, CPHMovementControl* movement_control)
{
    VERIFY(object);
    m_object = object;

    VERIFY(movement_control);
    m_movement_control = movement_control;

    m_my_material_idx = GAMEMTL_NONE_IDX;
}

CMaterialManager::~CMaterialManager() {}
#ifdef DEBUG
BOOL debug_character_material_load = FALSE;
#endif

void CMaterialManager::Load(LPCSTR section)
{
    R_ASSERT3(
        pSettings->line_exist(section, "material"), "Material not found in the section ", m_object->cNameSect().c_str());
    m_my_material_idx = GMLib.GetMaterialIdx(pSettings->r_string(section, "material"));

#ifdef DEBUG
    if (debug_character_material_load)
    {
        CEntityAlive* entity_alive = smart_cast<CEntityAlive*>(m_object);
        if (entity_alive)
        {
            VERIFY(GAMEMTL_NONE_IDX != m_my_material_idx);
            SGameMtl* m = GMLib.GetMaterialByIdx(m_my_material_idx);
            if (m)
            Msg("(CMaterialManager::Load(LPCSTR section)) material: %s loaded for %s, from section: %s ",
                m->m_Name.c_str(), entity_alive->cName().c_str(), section);
        }
    }
#endif
}

void CMaterialManager::reinit()
{
    m_last_material_idx = GMLib.GetMaterialIdx("default");

    CEntityAlive* entity_alive = smart_cast<CEntityAlive*>(m_object);
    if (entity_alive)
    {
        entity_alive->character_physics_support()->movement()->SetPLastMaterialIDX(&m_last_material_idx);
        entity_alive->character_physics_support()->movement()->SetMaterial(m_my_material_idx);
#ifdef DEBUG
        if (debug_character_material_load)
        {
            VERIFY(GAMEMTL_NONE_IDX != m_my_material_idx);
            SGameMtl* m = GMLib.GetMaterialByIdx(m_my_material_idx);
            if (m)
            Msg("(CMaterialManager::reinit) material: %s loaded for %s ", m->m_Name.c_str(),
                entity_alive->cName().c_str());
        }
#endif
    }
}

void CMaterialManager::reload(LPCSTR section) {}
