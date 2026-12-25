// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "item/da_hud_lag.h"

const Fvector& hud_lag::follow(const Fvector& view, float speed, float seconds)
{
    if (!m_known)
    {
        m_known = true;
        m_view = view;
        m_behind = {};
        return m_behind;
    }

    const float way = _max(speed * seconds, 0.f);
    const float kept = std::exp(-way);
    const float opened = way > EPS_S ? (1.f - kept) / way : 1.f;
    Fvector turned;
    turned.sub(view, m_view);
    m_behind.mul(kept).mad(turned, opened);
    m_view = view;

    // The hands never look farther aside than at a right angle.
    Fvector look;
    look.sub(view, m_behind);
    const float ahead = look.dotproduct(view);
    if (ahead < EPS)
    {
        look.mad(view, -ahead);
        m_behind.sub(view, look);
    }
    return m_behind;
}
