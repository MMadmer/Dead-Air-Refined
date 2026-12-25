////////////////////////////////////////////////////////////////////////////
//	Module 		: vision_client.h
//	Created 	: 11.06.2007
//  Modified 	: 11.06.2007
//	Author		: Dmitriy Iassenev
//	Description : vision client
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "ai/perception/eye.h"
#include "xrEngine/Feel_Touch.h"

#ifndef VISION_CLIENT_H
#define VISION_CLIENT_H

#include "xrEngine/ISheduled.h"
#include "ai/perception/eye.h"

class IGameObject;
class CEntity;
class CVisualMemoryManager;

class vision_client : public ScheduledBase, public Perception::Watcher
{
private:
    using inherited = ScheduledBase;

private:
    CEntity* m_object;
    CVisualMemoryManager* m_visual;

    Perception::Eye m_eye;
    // The camera the eye looks through, as it was when it was last asked for.
    struct View
    {
        Fvector position, direction, normal;
        float field_of_view, aspect_ratio, near_plane, far_plane;
    } m_view{};

private:
    IC const CEntity& object() const;

public:
    vision_client(CEntity* object, const u32& update_interval);
    ~vision_client() override;

public:
    float shedule_Scale() const override;
    void shedule_Update(u32 dt) override;
    bool shedule_Needed() override;

public:
    bool eye_open() const override;
    Fvector eye_place() override;
    Fmatrix eye_view() override;
    Rays eye_rays() override;

    Perception::Eye& eye() { return m_eye; }

public:
    virtual void camera(Fvector& position, Fvector& direction, Fvector& normal, float& field_of_view,
        float& aspect_ratio, float& near_plane, float& far_plane) = 0;

public:
    virtual void reinit();
    virtual void reload(LPCSTR section);

public:
    IC CVisualMemoryManager& visual() const;
};

#include "vision_client_inline.h"

#endif // VISION_CLIENT_H
