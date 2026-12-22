////////////////////////////////////////////////////////////////////////////
//	Module 		: item_manager.h
//	Created 	: 27.12.2003
//  Modified 	: 27.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Item manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "object_manager.h"
#include "GameObject.h"

class CCustomMonster;

class CItemManager : public CObjectManager<const CGameObject>
{
public:
    using inherited = CObjectManager<const CGameObject>;
    using ITEMS = OBJECTS;

private:
    CCustomMonster* m_object;
    CAI_Stalker* m_stalker;

public:
    CItemManager(CCustomMonster* object);
    virtual bool useful(const CGameObject* object) const;
    bool is_useful(const CGameObject* object) const override;
    virtual float evaluate(const CGameObject* object) const;
    float do_evaluate(const CGameObject* object) const override;
    void update() override;
    void remove_links(IGameObject* object);
    virtual void on_restrictions_change();
};
