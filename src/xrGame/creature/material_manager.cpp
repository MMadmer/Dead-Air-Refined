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

void CMaterialManager::Load(LPCSTR section)
{
    R_ASSERT3(
        pSettings->line_exist(section, "material"), "Material not found in the section ", m_object->cNameSect().c_str());
    m_my_material_idx = GMLib.GetMaterialIdx(pSettings->r_string(section, "material"));
}

void CMaterialManager::reinit()
{
    m_last_material_idx = GMLib.GetMaterialIdx("default");

    CEntityAlive* entity_alive = smart_cast<CEntityAlive*>(m_object);
    if (entity_alive)
    {
        entity_alive->character_physics_support()->movement()->SetPLastMaterialIDX(&m_last_material_idx);
        entity_alive->character_physics_support()->movement()->SetMaterial(m_my_material_idx);
    }
}

void CMaterialManager::reload(LPCSTR section) {}
