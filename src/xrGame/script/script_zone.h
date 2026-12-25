////////////////////////////////////////////////////////////////////////////
//	Module 		: script_zone.h
//	Created 	: 10.10.2003
//  Modified 	: 10.10.2003
//	Author		: Dmitriy Iassenev
//	Description : Script zone object
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "object/space_restrictor.h"
#include "object/triggers/TriggerWorld.h"
#include "xrScriptEngine/script_space_forward.hpp"
#include "object/GameObject.h"

class CScriptGameObject;

class CScriptZone : public CSpaceRestrictor, public TriggerVolume
{
public:
    using inherited = CSpaceRestrictor;

    void shedule_Update(u32 dt) override;
    bool active_contact(u16 id) const;
    bool IsVisibleForZones() override { return false; }
    bool register_schedule() const override { return true; }
    TriggerVolume* cast_trigger_volume() override { return this; }
#ifdef DEBUG
    void OnRender() override;
#endif

protected:
    bool takes(IGameObject*) override { return true; }
    void entered(IGameObject* thing) override;
    void left(IGameObject* thing) override;

private:
    void tell(GameObject::ECallbackType event, IGameObject* thing);

    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
