// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "run/SceneMarks.h"

#include "object/Level.h"
#include "player/Acquaintance.h"
#include "player/Actor.h"
#include "xrEngine/Accessibility.h"
#include "xrEngine/xr_object_list.h"

#include "xrCore/Tuning.h"

namespace
{
// configs\engine\seen_marks.ltx
struct Looks
{
    u32 look_every;
    void Read(const Tuning::Section& in) { in(look_every, "look_every"); }
};
const Tuning::Table<Looks> g_looks{"engine_seen_marks"};
} // namespace

void SceneMarks::Update()
{
    const bool wanted = g_accessibility.marks != 0;
    if (!wanted && !m_marked)
        return;
    if (wanted && m_marked && Device.dwTimeContinual < m_next)
        return;
    m_next = Device.dwTimeContinual + g_looks->look_every;
    m_marked = wanted;

    const CActor* const player = Actor();
    const CObjectList& objects = Level().Objects;
    for (u32 i = 0; i < objects.o_count(); ++i)
    {
        IGameObject* const each = const_cast<CObjectList&>(objects).o_get_by_iterator(i);
        CGameObject* const object = each && !each->getDestroy() ? smart_cast<CGameObject*>(each) : nullptr;
        if (!object || (wanted && !object->getVisible()))
            continue;
        object->GetRenderData().mark = u8(wanted && player ? who_is(*object, *player) : SceneMark::None);
    }
}
