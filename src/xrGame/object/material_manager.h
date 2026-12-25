////////////////////////////////////////////////////////////////////////////
//	Module 		: material_manager.h
//	Created 	: 27.12.2003
//  Modified 	: 27.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Material manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrMaterialSystem/GameMtlLib.h"
#include "object/PHMovementControl.h"
class CPHMovementControl;

class CMaterialManager
{
private:
    u16 m_my_material_idx;
    IGameObject* m_object;
    CPHMovementControl* m_movement_control;

protected:
    u16 m_last_material_idx;

public:
    CMaterialManager(IGameObject* object, CPHMovementControl* movement_control);
    virtual ~CMaterialManager();
    virtual void Load(LPCSTR section);
    virtual void reinit();
    virtual void reload(LPCSTR section);
    IC u16 last_material_idx() const;
    IC u16 self_material_idx() const;
    // The surface under the whole body, looked for anew.
    IC u16 ground_material_idx();
};

#include "object/material_manager_inline.h"
