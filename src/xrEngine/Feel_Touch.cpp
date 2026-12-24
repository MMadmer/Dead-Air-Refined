#include "stdafx.h"
#include "IGame_Level.h"
#include "Feel_Touch.h"
#include "xr_object.h"
using namespace Feel;

void Touched::add(IGameObject* object, const ObjectWatch::Reaction& gone)
{
    m_objects.push_back(object);
    m_watches.emplace_back(object, gone);
}

void Touched::erase(const size_t place)
{
    m_objects.erase(m_objects.begin() + place);
    m_watches.erase(m_watches.begin() + place);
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

        feel_touch.add(O, MakeDelegate<&Touch::feel_touch_gone>(this));
        feel_touch_new(O);
    }

    // Process results (DELETE)
    for (size_t place = 0; place < feel_touch.size();)
    {
        IGameObject* O = feel_touch[place];
        if (O->getDestroy() || !feel_touch_contact(O) || // Don't touch candidates for destroy
            std::find(q_nearest.begin(), q_nearest.end(), O) == q_nearest.end())
        {
            feel_touch.erase(place);
            feel_touch_delete(O);
        }
        else
            ++place;
    }
}

void Touch::feel_touch_gone(IGameObject* O)
{
    const auto touched = std::find(feel_touch.begin(), feel_touch.end(), O);
    if (touched == feel_touch.end())
        return;
    feel_touch.erase(touched - feel_touch.begin());
    feel_touch_delete(O);
}
