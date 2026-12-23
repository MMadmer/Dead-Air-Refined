////////////////////////////////////////////////////////////////////////////
//	Module 		: game_level_cross_table_inline.h
//	Created 	: 20.02.2003
//  Modified 	: 13.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Cross table between game and level graphs inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

IC const CGameLevelCrossTable::CCell& CGameLevelCrossTable::vertex(u32 level_vertex_id) const
{
    // XMS ai-map overlays append nodes past the compiled table; clamping to
    // cell 0 beats reading out of bounds (also guards corrupt data)
    const CCell* cells = reinterpret_cast<const CCell*>(m_data.data() + sizeof(CHeader));
    if (level_vertex_id >= header().level_vertex_count())
        return cells[0];
    return cells[level_vertex_id];
}

IC u32 CGameLevelCrossTable::CHeader::version() const { return (dwVersion); }
IC u32 CGameLevelCrossTable::CHeader::level_vertex_count() const { return (dwNodeCount); }
IC u32 CGameLevelCrossTable::CHeader::game_vertex_count() const { return (dwGraphPointCount); }
IC const xrGUID& CGameLevelCrossTable::CHeader::level_guid() const { return (m_level_guid); }
IC const xrGUID& CGameLevelCrossTable::CHeader::game_guid() const { return (m_game_guid); }
IC GameGraph::_GRAPH_ID CGameLevelCrossTable::CCell::game_vertex_id() const { return (tGraphIndex); }
IC float CGameLevelCrossTable::CCell::distance() const { return (fDistance); }
IC const CGameLevelCrossTable::CHeader& CGameLevelCrossTable::header() const { return *reinterpret_cast<const CHeader*>(m_data.data()); }
