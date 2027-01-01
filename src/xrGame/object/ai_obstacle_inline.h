////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_obstacle_inline.h
//	Created 	: 02.04.2007
//  Modified 	: 06.04.2007
//	Author		: Dmitriy Iassenev
//	Description : ai obstacle class inline functions
////////////////////////////////////////////////////////////////////////////

#include "object/GameObject.h"
#include "base/magic_box3.h"
#include "xrCore/Tuning.h"

#ifndef AI_OBSTACLE_INLINE_H
#define AI_OBSTACLE_INLINE_H

// configs\engine\passing.ltx
struct WalkedRound
{
    Fvector half_box;
    float middle;

    void Read(const Tuning::Section& in)
    {
        in(half_box, "half_box");
        in(middle, "middle");
    }
};
inline const Tuning::Table<WalkedRound> g_walked_round{"engine_giving_way_things"};

IC ai_obstacle::ai_obstacle(CGameObject* object) : m_crc(0)
{
    m_object = object;
    m_actual = false;

    m_min_box = MagicBox3(Fidentity, g_walked_round->half_box);
    m_min_box.Center().y += g_walked_round->middle;
}

IC void ai_obstacle::compute()
{
    if (m_actual.load(std::memory_order_acquire))
        return;

    compute_locked();
}

IC const ai_obstacle::AREA& ai_obstacle::area()
{
    compute();
    return (m_area);
}

IC const ai_obstacle::AREA& ai_obstacle::danger_area()
{
    //	compute_danger			();
    return (m_danger_area);
}

IC const u32& ai_obstacle::crc()
{
    compute();
    return (m_crc);
}

IC const MagicBox3 ai_obstacle::min_box()
{
    //	compute					();
    return (m_min_box);
}

#endif // AI_OBSTACLE_INLINE_H
