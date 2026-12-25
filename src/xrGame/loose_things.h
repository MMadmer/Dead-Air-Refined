// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrEngine/ObjectRef.h"

#include <optional>
#include "xrEngine/Feel_Touch.h"

// What the small things that lie about have in common - cartridge cases, debris: what one of them lies on, and which of
// them goes when there are too many. Who walks into them: walkers.h, what is under them: surface_trace.h.
namespace loose
{
// The object a thing lies on, by the place on it. Once that place has moved - with the object, with its turn - or the object
// is gone, the thing has nothing under it.
class Support
{
    ObjectRef<IGameObject> m_object;
    Fvector m_on_object{};
    Fvector m_place{};

public:
    Support() = default;
    // None for the level itself.
    Support(IGameObject* object, const Fvector& place);

    explicit operator bool() const { return bool(m_object.handle()); }
    bool gone() const;
};

struct Lying
{
    bool rests;
    float distance2; // from the eye
    float born;
};

// Which of `count` things is given up for others: the resting one farthest from the eye, else the oldest. `about(i)` tells
// of one of them, or nothing of one that cannot be asked for it. u32(-1) when there is none.
template <typename About>
u32 to_give_up(u32 count, const About& about)
{
    u32 best = u32(-1);
    Lying chosen{};
    for (u32 i = 0; i < count; ++i)
    {
        const std::optional<Lying> thing = about(i);
        if (!thing)
            continue;
        const bool goes_first = best == u32(-1) || (thing->rests != chosen.rests ? thing->rests :
            thing->rests ? thing->distance2 > chosen.distance2 : thing->born < chosen.born);
        if (goes_first)
        {
            best = i;
            chosen = *thing;
        }
    }
    return best;
}
} // namespace loose
