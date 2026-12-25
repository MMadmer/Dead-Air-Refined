#pragma once
#include "base/alife_abstract_registry.h"

extern xr_token actor_stats_token[];

struct SStatDetailBData : public ISerializable
{
    shared_str key;
    s32 int_count;
    s32 int_points;
    shared_str str_value;

    void save(IWriter& stream) override;
    void load(IReader& stream) override;
};

using vStatDetailData = xr_vector<SStatDetailBData>;

struct SStatSectionData : public ISerializable
{
    shared_str key;
    vStatDetailData data;

    SStatDetailBData& GetData(const shared_str&);
    s32 GetTotalPoints() const;
    void save(IWriter& stream) override;
    void load(IReader& stream) override;
};

using vStatSectionData = xr_vector<SStatSectionData>;
using CActorStatisticRegistry = CALifeAbstractRegistry<u16, vStatSectionData>;
