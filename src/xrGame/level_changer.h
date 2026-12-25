////////////////////////////////////////////////////////////////////////////
//	Module 		: level_changer.h
//	Created 	: 10.07.2003
//  Modified 	: 10.07.2003
//	Author		: Dmitriy Iassenev
//	Description : Level change object
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "GameObject.h"
#include "Screen.h"
#include "triggers/TriggerWorld.h"
#include "xrAICore/Navigation/game_graph_space.h"

#include <optional>
#include "xrEngine/Feel_Touch.h"

class CSE_Abstract;

class CLevelChanger : public CGameObject, public TriggerVolume
{
private:
    using inherited = CGameObject;

private:
    GameGraph::_GRAPH_ID m_game_vertex_id;
    u32 m_level_vertex_id;
    Fvector m_position;
    Fvector m_angles;
    float m_entrance_time;
    shared_str m_invite_str;
    bool m_b_enabled;

    void update_actor_invitation();
    bool m_bSilentMode;
    void AskCrossing();
    [[nodiscard]] std::optional<screen::Placement> RejectPlace() const;

protected:
    // The living player alone.
    bool takes(IGameObject* thing) override;
    void entered(IGameObject* thing) override;
    void left(IGameObject*) override {}

public:
    ~CLevelChanger() override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void Center(Fvector& C) const override;
    float Radius() const override;
    void shedule_Update(u32 dt) override;

    TriggerVolume* cast_trigger_volume() override { return this; }
    bool IsVisibleForZones() override { return false; }
    void EnableLevelChanger(bool b) { m_b_enabled = b; }
    bool IsLevelChangerEnabled() const { return m_b_enabled; }
    void EnableSilentMode(bool silent) { m_bSilentMode = silent; }
    bool IsSilentModeEnabled() const { return m_bSilentMode; }
    void SetLevelChangerInvitationStr(LPCSTR str) { m_invite_str = str; }
    const shared_str& LevelChangerInvitationStr() const { return m_invite_str; }
    // where the changer leads: the game vertex on the other level
    GameGraph::_GRAPH_ID DestinationVertex() const { return m_game_vertex_id; }
    // serialization
    bool net_SaveRelevant() override;
    void save(NET_Packet& output_packet) override;
    void load(IReader& input_packet) override;
};
