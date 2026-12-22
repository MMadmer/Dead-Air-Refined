//////////////////////////////////////////////////////////////////////////
// monster_community.h:	структура представления группировки для монстров
//
//////////////////////////////////////////////////////////////////////////

#pragma once

#include "ini_id_loader.h"
#include "ini_table_loader.h"

using MONSTER_COMMUNITY_INDEX = int;
using MONSTER_COMMUNITY_ID = shared_str;
#define NO_MONSTER_COMMUNITY_INDEX MONSTER_COMMUNITY_INDEX(-1)

struct MONSTER_COMMUNITY_DATA
{
    MONSTER_COMMUNITY_DATA(MONSTER_COMMUNITY_INDEX, MONSTER_COMMUNITY_ID, LPCSTR);

    MONSTER_COMMUNITY_ID id;
    MONSTER_COMMUNITY_INDEX index;
    u8 team;
};

class MONSTER_COMMUNITY;

class MONSTER_COMMUNITY
    : public CIni_IdToIndex<true, MONSTER_COMMUNITY_DATA, MONSTER_COMMUNITY_ID, MONSTER_COMMUNITY_INDEX, MONSTER_COMMUNITY>
{
private:
    using inherited = CIni_IdToIndex<true, MONSTER_COMMUNITY_DATA, MONSTER_COMMUNITY_ID, MONSTER_COMMUNITY_INDEX, MONSTER_COMMUNITY>;
    friend inherited;

public:
    MONSTER_COMMUNITY();
    ~MONSTER_COMMUNITY() override;

    void set(MONSTER_COMMUNITY_ID);
    void set(MONSTER_COMMUNITY_INDEX);

    MONSTER_COMMUNITY_ID id() const;
    MONSTER_COMMUNITY_INDEX index() const;
    u8 team() const;

private:
    MONSTER_COMMUNITY_INDEX m_current_index;

    static void InitIdToIndex();

public:
    //отношение между группами монстров
    static int relation(MONSTER_COMMUNITY_INDEX from, MONSTER_COMMUNITY_INDEX to);
    int relation(MONSTER_COMMUNITY_INDEX to);

    static void DeleteIdToIndexData();

private:
    using MONSTER_RELATION_TABLE = CIni_Table<int, MONSTER_COMMUNITY>;
    friend MONSTER_RELATION_TABLE;
    static MONSTER_RELATION_TABLE m_relation_table;
};
