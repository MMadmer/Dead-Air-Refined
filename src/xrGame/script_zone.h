////////////////////////////////////////////////////////////////////////////
//	Module 		: script_zone.h
//	Created 	: 10.10.2003
//  Modified 	: 10.10.2003
//	Author		: Dmitriy Iassenev
//	Description : Script zone object
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "space_restrictor.h"
#include "xrEngine/Feel_Touch.h"
#include "xrScriptEngine/script_space_forward.hpp"

class CScriptGameObject;

class CScriptZone : public CSpaceRestrictor, public Feel::Touch
{
public:
    using inherited = CSpaceRestrictor;

    CScriptZone();
    ~CScriptZone() override;
    void reinit() override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void net_Relcase(IGameObject* O) override;
    bool hears_farewells() override { return true; }
    void shedule_Update(u32 dt) override;
    void feel_touch_new(IGameObject* O) override;
    void feel_touch_delete(IGameObject* O) override;
    bool feel_touch_contact(IGameObject* O) override;
    bool active_contact(u16 id) const;
    bool IsVisibleForZones() override { return false; }
    bool register_schedule() const override { return true; }
#ifdef DEBUG
    void OnRender() override;
#endif

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
