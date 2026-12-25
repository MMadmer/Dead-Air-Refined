////////////////////////////////////////////////////////////////////////////
//	Module 		: memory_space_impl.h
//	Created 	: 25.05.2004
//  Modified 	: 25.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Memory space implementation
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/memory_space.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/ai_object_location_impl.h"
#include "xrAICore/Navigation/level_graph.h"

template <typename T>
IC SRotation CObjectParams<T>::orientation(const T* object) const
{
    Fvector t;
    object->XFORM().getHPB(t.x, t.y, t.z);
    return (SRotation(t.x, t.y, 0.f));
}

template <typename T>
IC void CObjectParams<T>::fill(const T* game_object)
{

    m_level_vertex_id = game_object ? game_object->ai_location().level_vertex_id() : u32(-1);

    if (game_object)
    {
        game_object->Center(m_position);
        m_position.set(game_object->Position().x, m_position.y, game_object->Position().z);
    }
    else
        m_position = Fvector().set(0.f, 0.f, 0.f);
}

template <typename T>
IC void CMemoryObject<T>::fill(const T* game_object, const T* self, const squad_mask_type& mask)
{
    m_last_level_time = m_level_time;
    m_level_time = Device.dwTimeGlobal;
    m_object = game_object;
    m_object_params.fill(game_object);
    m_self_params.fill(self);
    m_squad_mask.assign(mask);
    SMemoryObject::fill();
}

IC void CVisibleObject::fill(const CGameObject* game_object, const CGameObject* self, const squad_mask_type& mask,
    const squad_mask_type& visibility_mask)
{
    inherited::fill(game_object, self, mask);
    m_visible.set(visibility_mask, TRUE);
}

IC void CSoundObject::fill(const CGameObject* game_object, const CGameObject* self, const ESoundTypes sound_type,
    const float sound_power, const squad_mask_type& mask)
{
    CMemoryObject<CGameObject>::fill(game_object, self, mask);
    m_sound_type = sound_type;
    m_power = sound_power;
}
