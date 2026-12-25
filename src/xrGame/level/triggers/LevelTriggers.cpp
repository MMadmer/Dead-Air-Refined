// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "object/triggers/LevelTriggers.h"
#include "object/triggers/TriggerWorld.h"

#include "object/GameObject.h"

#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/xr_collide_form.h"
#include "xrEngine/ObjectRef.h"
#include "xrCDB/ICollisionForm.h"

namespace LevelTriggers
{
namespace
{
class LevelThings final : public TriggerWorld::Things
{
    mutable xr_vector<ISpatial*> m_found;

public:
    bool ball_of(IGameObject* thing, Fsphere& ball) const override
    {
        const CGameObject* object = smart_cast<CGameObject*>(thing);
        if (!object || !object->spatial_registered() || !(object->spatial.type & STYPE_COLLIDEABLE) || object->getDestroy())
            return false;
        if (object->Visual())
        {
            object->Center(ball.P);
            ball.R = object->Radius();
            return true;
        }
        const ICollisionForm* form = object->GetCForm();
        if (!form)
            return false;
        ball = form->getSphere();
        object->XFORM().transform_tiny(ball.P);
        return true;
    }

    void around(const Fsphere& ball, xr_vector<ObjectHandle>& found) const override
    {
        g_pGamePersistent->SpatialSpace.q_sphere(m_found, STYPE_COLLIDEABLE, ball.P, ball.R);
        for (ISpatial* thing : m_found)
            if (const IGameObject* object = thing->dcast_GameObject())
                found.push_back(handle_of(object));
    }
};

const LevelThings things{};
TriggerWorld world{things};
} // namespace

void look(CGameObject& owner)
{
    TriggerVolume* volume = owner.cast_trigger_volume();
    VERIFY(volume);
    world.look(*volume, owner.ID(), static_cast<const CCF_Shape*>(owner.GetCForm())->volume(), owner.XFORM());
}

void moved(CGameObject& object, const Fsphere& from)
{
    if (const TriggerVolume* volume = object.cast_trigger_volume(); volume && volume->watches())
        look(object);
    world.moved(handle_of(&object), from);
}

void update()
{
    if (g_pGameLevel && g_pGameLevel->bReady && !Device.Paused())
        world.settle();
}
} // namespace LevelTriggers
