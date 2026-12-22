//////////////////////////////////////////////////////////////////////////
// character_rank.h:	структура представления рангов и отношений между
//						ними
//////////////////////////////////////////////////////////////////////////

#pragma once

#include "ini_id_loader.h"
#include "ini_table_loader.h"

#include "character_info_defs.h"

struct RANK_DATA
{
    RANK_DATA(int, shared_str, LPCSTR);

    shared_str id;
    int index;
    CHARACTER_RANK_VALUE threshold;
};

class CHARACTER_RANK;

using CHARACTER_RANK_base = CIni_IdToIndex<true, RANK_DATA, shared_str, int, CHARACTER_RANK>;

class CHARACTER_RANK : public CHARACTER_RANK_base
{
private:
    using inherited = CHARACTER_RANK_base;
    friend inherited;

public:
    CHARACTER_RANK() : m_current_value(NO_RANK), m_current_index(0) {}
    ~CHARACTER_RANK(){};

    void set(CHARACTER_RANK_VALUE);

    shared_str id() const;
    int index() const { return m_current_index; };
    CHARACTER_RANK_VALUE value() const { return m_current_value; };
    static int ValueToIndex(CHARACTER_RANK_VALUE);

private:
    CHARACTER_RANK_VALUE m_current_value;
    int m_current_index;

    static void InitIdToIndex();

public:
    //отношение между рангами
    static CHARACTER_GOODWILL relation(int from, int to);
    CHARACTER_GOODWILL relation(int to);

    static CHARACTER_RANK_VALUE rank_kill_points(int);

    static void DeleteIdToIndexData();

private:
    using GOODWILL_TABLE = CIni_Table<CHARACTER_GOODWILL, CHARACTER_RANK>;
    friend GOODWILL_TABLE;
    static GOODWILL_TABLE m_relation_table;

    //очки рейтинга которые прибавляются за убийство персонажа с определенным рангом
    using RANK_KILL_TABLE = CIni_Table<CHARACTER_RANK_VALUE, CHARACTER_RANK>;
    friend RANK_KILL_TABLE;
    static RANK_KILL_TABLE m_rank_kill_table;
};
