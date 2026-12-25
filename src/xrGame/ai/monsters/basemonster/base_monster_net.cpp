#include "StdAfx.h"
#include "base_monster.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/game_graph.h"
#include "CharacterPhysicsSupport.h"
#include "CustomMonster.h"
#include "GameObject.h"
#include "PhysicsShellHolder.h"

void CBaseMonster::net_Save(NET_Packet& P)
{
    inherited::net_Save(P);
    m_pPhysics_support->in_NetSave(P);
}

bool CBaseMonster::net_SaveRelevant() { return (inherited::net_SaveRelevant() || BOOL(PPhysicsShell() != nullptr)); }
void CBaseMonster::net_Export(NET_Packet& P)
{
    export_state(P);
    export_game_vertex(P);
}
