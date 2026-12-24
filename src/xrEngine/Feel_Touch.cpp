#include "stdafx.h"
#include "IGame_Level.h"
#include "Feel_Touch.h"
#include "xr_object.h"
using namespace Feel;

void Touched::add(IGameObject* object, const ObjectHandle handle, const ObjectWatch::Reaction& gone)
{
    m_objects.push_back(object);
    m_watches.emplace_back().set(handle, gone);
}

bool Touched::remove(const IGameObject* object)
{
    const auto place = std::find(m_objects.begin(), m_objects.end(), object);
    if (place == m_objects.end())
        return false;
    erase(place - m_objects.begin());
    return true;
}

void Touched::clear()
{
    m_objects.clear();
    m_watches.clear();
}

bool Touch::feel_touch_contact(IGameObject* O) { return true; }
void Touch::feel_touch_deny(IGameObject* O, u32 T) { feel_touch_disable.push_back({O, Device.dwTimeGlobal + T}); }

void Touch::feel_touch_update(Fvector& C, float R)
{
    // Check if denied objects expire in time
    std::erase_if(feel_touch_disable, [now = Device.dwTimeGlobal](const DenyTouch& deny) { return deny.Expire < now; });

    // Find nearest objects
    q_nearest.clear();
    q_nearest.reserve(feel_touch.size());
    g_pGameLevel->ObjectSpace.GetNearest(q_nearest, C, R, nullptr);

    // Process results (NEW)
    for (IGameObject* O : q_nearest)
    {
        if (O->getDestroy())
            continue; // Don't touch candidates for destroy
        if (!feel_touch_contact(O))
            continue; // Actual contact
        if (std::find(feel_touch.begin(), feel_touch.end(), O) != feel_touch.end())
            continue;
        if (std::any_of(feel_touch_disable.begin(), feel_touch_disable.end(),
                [O](const DenyTouch& deny) { return deny.O == O; }))
            continue;

        feel_touch.add(O, handle_of(O), MakeDelegate<&Touch::feel_touch_gone>(this));
        feel_touch_new(O);
    }

    // Process results (DELETE)
    feel_touch.sweep(
        [this](IGameObject* O) {
            return !O->getDestroy() && feel_touch_contact(O) && // Don't touch candidates for destroy
                std::find(q_nearest.begin(), q_nearest.end(), O) != q_nearest.end();
        },
        [this](IGameObject* O) { feel_touch_delete(O); });
}

void Touch::feel_touch_gone(IGameObject* O)
{
    if (feel_touch.remove(O))
        feel_touch_delete(O);
}
